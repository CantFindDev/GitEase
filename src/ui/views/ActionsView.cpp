#include "ui/views/ActionsView.h"

#include "core/i18n/Localization.h"
#include "core/service/GitOperation.h"
#include "core/service/IGitBackend.h"
#include "core/service/RepositoryState.h"
#include "ui/OperationFeedback.h"
#include "ui/components/Buttons.h"
#include "ui/components/Labels.h"
#include "ui/components/Paint.h"
#include "ui/dialogs/ActionEditorDialog.h"
#include "ui/dialogs/RunActionDialog.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Theme.h"

#include <QContextMenuEvent>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPointer>
#include <QSaveFile>
#include <QScrollArea>
#include <QStandardPaths>
#include <QVBoxLayout>

#include <functional>

namespace gitease::ui {
namespace {

/// One action as a card: its name, what it is for, how many steps and who made it, a warning when it
/// can throw work away, then Run, Edit and ⋯.
class ActionRow final : public QWidget {
public:
    ActionRow(const core::Action &action, std::function<void(const QPoint &)> menu, QWidget *parent)
        : QWidget(parent)
        , m_menu(std::move(menu))
    {
        auto *icon = new QLabel(this);
        const int side = Theme::instance().size(QStringLiteral("icon.md"), 20);
        icon->setPixmap(themeIconPixmap(QStringLiteral("action"), side, QStringLiteral("color.accent.base")));
        auto *title = new QLabel(action.name, this);
        QFont bold = title->font();
        bold.setBold(true);
        title->setFont(bold);
        QStringList facts{core::Ln(QStringLiteral("actions.view.steps"), int(action.steps.size()), {{QStringLiteral("count"), action.steps.size()}})};
        if (!action.author.isEmpty())
            facts.append(core::L(QStringLiteral("actions.view.by"), {{QStringLiteral("person"), action.author}}));
        auto *about = new QLabel(action.description.isEmpty() ? facts.join(QStringLiteral(" · "))
                                                              : action.description + QStringLiteral(" · ") + facts.join(QStringLiteral(" · ")),
                                 this);
        about->setFont(themeFont(QStringLiteral("sm")));
        about->setForegroundRole(QPalette::PlaceholderText);
        about->setWordWrap(true);
        auto *names = new QVBoxLayout;
        names->setSpacing(0);
        names->addWidget(title);
        names->addWidget(about);

        auto *row = new QHBoxLayout(this);
        const int pad = themeSpace(QStringLiteral("sm"));
        row->setContentsMargins(pad, pad, pad, pad);
        row->setSpacing(themeSpace(QStringLiteral("md")));
        row->addWidget(icon);
        row->addLayout(names, 1);
        const QList<core::CommandSafety::Assessment> risks = core::Actions::risks(action);
        if (std::any_of(risks.cbegin(), risks.cend(), [](const auto &one) { return one.risk == core::CommandSafety::Risk::Dangerous; })) {
            // Red like Discard…: it can throw work away (docs/09 colours).
            auto *mark = new QLabel(this);
            const int glyph = Theme::instance().size(QStringLiteral("icon.sm"), 16);
            mark->setPixmap(themeIconPixmap(QStringLiteral("warning"), glyph, QStringLiteral("color.state.deleted")));
            auto *danger = new QLabel(core::L(QStringLiteral("actions.view.dangerous")), this);
            danger->setFont(themeFont(QStringLiteral("sm")));
            danger->setStyleSheet(QStringLiteral("color: %1;").arg(themeColor(QStringLiteral("color.state.deleted")).name()));
            for (QWidget *part : {static_cast<QWidget *>(mark), static_cast<QWidget *>(danger)})
                part->setToolTip(core::L(QStringLiteral("actions.view.dangerousHint")));
            row->addWidget(mark);
            row->addWidget(danger);
        }
        m_run = new PillButton(core::L(QStringLiteral("actions.view.run")), PillButton::Variant::Primary, this);
        m_run->setIconName(QStringLiteral("action"));
        m_edit = new PillButton(core::L(QStringLiteral("actions.view.edit")), PillButton::Variant::Secondary, this);
        m_edit->setIconName(QStringLiteral("rename"));
        auto *more = new IconButton(QStringLiteral("more"), core::L(QStringLiteral("actions.view.more")), this);
        connect(more, &QToolButton::clicked, this, [this, more] { m_menu(more->mapToGlobal(QPoint(0, more->height()))); });
        row->addWidget(m_run);
        row->addWidget(m_edit);
        row->addWidget(more);
        setAccessibleName(action.name);
    }

    PillButton *runButton() const { return m_run; }
    PillButton *editButton() const { return m_edit; }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        CardStyle style;
        style.outlined = true;
        style.fillToken = QStringLiteral("color.bg.card");
        paintCard(painter, QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), style);
    }

    void contextMenuEvent(QContextMenuEvent *event) override { m_menu(event->globalPos()); }

private:
    std::function<void(const QPoint &)> m_menu;
    PillButton *m_run = nullptr;
    PillButton *m_edit = nullptr;
};

} // namespace

ActionsView::ActionsView(core::IGitBackend &backend, QWidget *parent)
    : QWidget(parent)
    , m_backend(backend)
    , m_scroll(new QScrollArea(this))
    , m_list(new QWidget(this))
    , m_rows(new QVBoxLayout(m_list))
    , m_empty(new EmptyState(MascotFace::Calm, core::L(QStringLiteral("actions.view.emptyTitle")),
                             core::L(QStringLiteral("actions.view.emptyBody")), this))
    , m_log(new QPlainTextEdit(this))
{
    auto *header = new PaneHeader(QStringLiteral("action"), core::L(QStringLiteral("actions.view.title")), this);
    header->setSubtitle(core::L(QStringLiteral("actions.view.intro")));
    auto *create = new PillButton(core::L(QStringLiteral("actions.view.new")), PillButton::Variant::Secondary, header);
    create->setIconName(QStringLiteral("add"));
    connect(create, &QPushButton::clicked, this, &ActionsView::newAction);
    auto *fromFile = new PillButton(core::L(QStringLiteral("actions.view.addFromFile")), PillButton::Variant::Ghost, header);
    fromFile->setIconName(QStringLiteral("open-folder"));
    fromFile->setToolTip(core::L(QStringLiteral("actions.view.addFromFileHint")));
    connect(fromFile, &QPushButton::clicked, this, &ActionsView::addFromFile);
    header->addAction(fromFile);
    header->addAction(create);
    connect(m_empty->setButton(core::L(QStringLiteral("actions.view.new")), QStringLiteral("add")), &QPushButton::clicked, this,
            &ActionsView::newAction);

    m_rows->setContentsMargins(0, 0, 0, 0);
    m_rows->setSpacing(themeSpace(QStringLiteral("xs")));
    auto *scroll = static_cast<QScrollArea *>(m_scroll);
    scroll->setWidget(m_list);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->viewport()->setAutoFillBackground(false);
    m_list->setAutoFillBackground(false);

    m_log->setReadOnly(true);
    m_log->setFont(themeMonoFont(QStringLiteral("sm")));
    m_log->setPlaceholderText(core::L(QStringLiteral("actions.view.logEmpty")));
    m_log->setMaximumBlockCount(5000);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(themeSpace(QStringLiteral("md")));
    layout->addWidget(header);
    layout->addWidget(scroll, 3);
    layout->addWidget(m_empty, 3);
    layout->addWidget(new SectionLabel(core::L(QStringLiteral("actions.view.logTitle")), this));
    layout->addWidget(m_log, 2);

    if (core::RepositoryState *state = m_backend.state()) {
        connect(state, &core::RepositoryState::opened, this, [this] { reload(true); });
        connect(state, &core::RepositoryState::statusChanged, this, [this] { reload(); });
    }
    reload(true);
}

void ActionsView::reload(bool always)
{
    const core::RepositoryState *state = m_backend.state();
    const QString key = state && state->isOpen() ? state->root() + QLatin1Char('|') + state->status().sharedCommit : QString();
    if (!always && key == m_loadedFor)
        return;
    m_loadedFor = key;
    m_actions = state && state->isOpen() ? core::Actions::readAll(state->root()) : QList<core::Action>();
    rebuild();
}

void ActionsView::rebuild()
{
    while (QLayoutItem *item = m_rows->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    for (const core::Action &action : std::as_const(m_actions)) {
        auto *row = new ActionRow(action, [this, action](const QPoint &at) { showMenu(action, at); }, m_list);
        const QString id = action.id;
        connect(row->runButton(), &QPushButton::clicked, this, [this, id] { run(id); });
        connect(row->editButton(), &QPushButton::clicked, this, [this, action] { edit(action); });
        m_rows->addWidget(row);
    }
    m_rows->addStretch();
    m_scroll->setVisible(!m_actions.isEmpty());
    m_empty->setVisible(m_actions.isEmpty());
}

void ActionsView::newAction()
{
    edit({});
}

void ActionsView::edit(const core::Action &action)
{
    ActionEditorDialog dialog(action, this);
    if (dialog.exec() != QDialog::Accepted)
        return;
    QPointer<ActionsView> self(this);
    whenSucceeded(this, m_backend.saveAction(dialog.action()), [self] {
        if (self)
            self->reload(true);
    });
}

void ActionsView::remove(const core::Action &action)
{
    const auto answer = QMessageBox::question(this, core::L(QStringLiteral("actions.view.deleteWindow")),
                                              core::L(QStringLiteral("actions.view.deleteQuestion"), {{QStringLiteral("name"), action.name}}),
                                              QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel);
    if (answer != QMessageBox::Yes)
        return;
    QPointer<ActionsView> self(this);
    whenSucceeded(this, m_backend.deleteAction(action.id), [self] {
        if (self)
            self->reload(true);
    });
}

void ActionsView::showMenu(const core::Action &action, const QPoint &globalPosition)
{
    QMenu menu(this);
    QAction *runIt = menu.addAction(themeIcon(QStringLiteral("action")), core::L(QStringLiteral("actions.view.runMore")));
    QAction *editIt = menu.addAction(themeIcon(QStringLiteral("rename")), core::L(QStringLiteral("actions.view.editMore")));
    QAction *copyIt = menu.addAction(themeIcon(QStringLiteral("copy")), core::L(QStringLiteral("actions.view.duplicateMore")));
    QAction *saveIt = menu.addAction(themeIcon(QStringLiteral("save")), core::L(QStringLiteral("actions.view.saveAsFileMore")));
    menu.addSeparator();
    QAction *deleteIt = menu.addAction(themeIcon(QStringLiteral("discard")), core::L(QStringLiteral("actions.view.deleteMore")));
    const QAction *chosen = menu.exec(globalPosition);
    if (chosen == runIt) {
        run(action.id);
    } else if (chosen == editIt) {
        edit(action);
    } else if (chosen == copyIt) {
        core::Action copy = action;
        copy.id.clear();
        copy.name = core::L(QStringLiteral("actions.view.copyName"), {{QStringLiteral("name"), action.name}});
        edit(copy);
    } else if (chosen == saveIt) {
        saveAsFile(action);
    } else if (chosen == deleteIt) {
        remove(action);
    }
}

void ActionsView::saveAsFile(const core::Action &action)
{
    const QString filter = core::L(QStringLiteral("actions.view.fileFilter"), {{QStringLiteral("suffix"), core::Actions::fileSuffix()}});
    const QString start = QDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation)).filePath(core::Actions::fileName(action));
    const QString path = QFileDialog::getSaveFileName(this, core::L(QStringLiteral("actions.view.saveAsFileTitle")), start, filter);
    if (path.isEmpty())
        return;
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(core::Actions::toJson(action)) < 0 || !file.commit()) {
        QMessageBox::warning(this, core::L(QStringLiteral("actions.view.saveAsFileTitle")),
                             core::L(QStringLiteral("actions.view.fileNotSaved"), {{QStringLiteral("file"), QFileInfo(path).fileName()}}));
    }
}

void ActionsView::addFromFile()
{
    const QString filter = core::L(QStringLiteral("actions.view.fileFilter"), {{QStringLiteral("suffix"), core::Actions::fileSuffix()}});
    const QStringList paths = QFileDialog::getOpenFileNames(this, core::L(QStringLiteral("actions.view.addFromFileTitle")),
                                                            QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation), filter);
    for (const QString &path : paths) {
        QFile file(path);
        const std::optional<core::Action> action = file.open(QIODevice::ReadOnly) ? core::Actions::fromFile(file.readAll()) : std::nullopt;
        if (!action) {
            QMessageBox::warning(this, core::L(QStringLiteral("actions.view.addFromFileTitle")),
                                 core::L(QStringLiteral("actions.view.fileNotAnAction"), {{QStringLiteral("file"), QFileInfo(path).fileName()}}));
            continue;
        }
        // Somebody else's commands: they are shown to be read, and changed, before they join the project.
        edit(*action);
    }
}

void ActionsView::run(const QString &id)
{
    const auto found = std::find_if(m_actions.cbegin(), m_actions.cend(), [&id](const core::Action &one) { return one.id == id; });
    if (found == m_actions.cend())
        return;
    const core::Action action = *found;
    RunActionDialog dialog(action, this);
    if (dialog.exec() != QDialog::Accepted)
        return;
    m_log->appendPlainText(core::L(QStringLiteral("actions.view.logStart"), {{QStringLiteral("name"), action.name}}));
    QPointer<ActionsView> self(this);
    onFinished(this, m_backend.runAction(action, dialog.answers(), [self, action](const core::ActionOutput &output) {
                   if (self)
                       self->appendOutput(action, output);
               }),
               [self] {
                   if (self)
                       self->m_log->appendPlainText(core::L(QStringLiteral("actions.view.logDone")) + QLatin1Char('\n'));
               },
               [self](const core::UserFacingError &error) {
                   if (self)
                       self->m_log->appendPlainText(core::L(QStringLiteral("actions.view.logStopped"), {{QStringLiteral("why"), error.title()}})
                                                    + QLatin1Char('\n'));
               });
}

void ActionsView::appendOutput(const core::Action &action, const core::ActionOutput &output)
{
    if (output.skipped) {
        m_log->appendPlainText(core::L(QStringLiteral("actions.view.logSkipped"), {{QStringLiteral("step"), output.step + 1}}));
        return;
    }
    QString line = QStringLiteral("$ git ") + core::CommandSafety::joinCommandLine(output.arguments);
    if (output.failed)
        line += QStringLiteral("   ") + core::L(QStringLiteral("actions.view.logFailed"));
    m_log->appendPlainText(line);
    const QString text = QString::fromUtf8(output.output).trimmed();
    if (!text.isEmpty())
        m_log->appendPlainText(text);
    Q_UNUSED(action)
}

} // namespace gitease::ui
