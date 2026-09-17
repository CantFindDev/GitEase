#include "ui/pages/RepositoryPage.h"

#include "core/fs/PathUtils.h"
#include "core/service/GitOperation.h"
#include "core/service/IGitBackend.h"
#include "core/service/RepositoryState.h"
#include "platform/IPlatform.h"
#include "ui/OperationFeedback.h"
#include "ui/dialogs/BringInDialog.h"
#include "ui/dialogs/VersionNameDialog.h"
#include "ui/views/ChangesView.h"
#include "ui/views/PutAsideView.h"
#include "ui/views/TimelineView.h"
#include "ui/widgets/NoticeBar.h"

#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QTabWidget>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>

namespace gitease::ui {

RepositoryPage::RepositoryPage(core::IGitBackend &backend, const platform::IPlatform &platform, QWidget *parent)
    : QWidget(parent)
    , m_backend(backend)
    , m_state(*backend.state())
    , m_projectName(new QLabel(this))
    , m_projectPath(new QLabel(this))
    , m_versionButton(new QToolButton(this))
    , m_versionMenu(new QMenu(this))
    , m_visitNotice(new NoticeBar(NoticeBar::Tone::Info, this))
    , m_decisionNotice(new NoticeBar(NoticeBar::Tone::Warning, this))
    , m_undoNotice(new NoticeBar(NoticeBar::Tone::Neutral, this))
    , m_undoTimer(new QTimer(this))
    , m_tabs(new QTabWidget(this))
    , m_changes(new ChangesView(backend, platform,
                                [this](const QString &message, std::function<void()> undo) { showUndo(message, std::move(undo)); },
                                m_tabs))
    , m_timeline(new TimelineView(backend, platform, m_tabs))
    , m_putAside(new PutAsideView(backend, m_tabs))
{
    // ---- Header ----
    QFont nameFont = m_projectName->font();
    nameFont.setBold(true);
    nameFont.setPointSizeF(nameFont.pointSizeF() * 1.5);
    m_projectName->setFont(nameFont);
    m_projectPath->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_projectPath->setForegroundRole(QPalette::PlaceholderText);

    m_versionButton->setPopupMode(QToolButton::InstantPopup);
    m_versionButton->setToolButtonStyle(Qt::ToolButtonTextOnly);
    m_versionButton->setMenu(m_versionMenu);
    m_versionButton->setToolTip(tr("Versions let you try ideas side by side (\"branches\" in Git)."));
    m_versionMenu->setToolTipsVisible(true);
    connect(m_versionMenu, &QMenu::aboutToShow, this, &RepositoryPage::rebuildVersionMenu);

    auto *showFolder = new QPushButton(tr("Show in folder"), this);
    connect(showFolder, &QPushButton::clicked, this, [this, &platform] { platform.revealInFileManager(m_state.root()); });

    auto *headerText = new QVBoxLayout;
    headerText->addWidget(m_projectName);
    headerText->addWidget(m_projectPath);
    auto *header = new QHBoxLayout;
    header->addLayout(headerText, 1);
    header->addWidget(m_versionButton, 0, Qt::AlignTop);
    header->addWidget(showFolder, 0, Qt::AlignTop);

    // ---- Notices ----
    m_visitNotice->setText(tr("You're looking at an old snapshot. Your files look exactly like they did back then; "
                              "nothing newer is lost."));
    connect(m_visitNotice->addButton(tr("Return to latest")), &QPushButton::clicked, this,
            [this] { whenSucceeded(this, m_backend.returnToLatest(), [] {}); });
    connect(m_visitNotice->addButton(tr("Keep working from here…")), &QPushButton::clicked, this, &RepositoryPage::startNewVersion);
    m_visitNotice->hide();
    m_decisionNotice->hide();
    m_undoNotice->hide();
    m_undoTimer->setSingleShot(true);
    m_undoTimer->setInterval(20000);
    connect(m_undoTimer, &QTimer::timeout, m_undoNotice, &QWidget::hide);

    // ---- Tabs ----
    m_tabs->setDocumentMode(true);
    m_tabs->addTab(m_changes, QString());
    m_tabs->addTab(m_timeline, tr("Timeline"));
    m_tabs->addTab(m_putAside, QString());
    connect(m_tabs, &QTabWidget::currentChanged, this, [this](int index) {
        m_timeline->setActive(m_tabs->widget(index) == m_timeline);
    });

    auto *layout = new QVBoxLayout(this);
    layout->addLayout(header);
    layout->addWidget(m_visitNotice);
    layout->addWidget(m_decisionNotice);
    layout->addWidget(m_undoNotice);
    layout->addWidget(m_tabs, 1);

    connect(&m_state, &core::RepositoryState::opened, this, &RepositoryPage::onOpened);
    connect(&m_state, &core::RepositoryState::statusChanged, this, &RepositoryPage::onStatusChanged);
    connect(&m_state, &core::RepositoryState::putAsideChanged, this, &RepositoryPage::updateTabTitles);
    onOpened();
}

void RepositoryPage::onOpened()
{
    const QString root = m_state.root();
    m_projectName->setText(QFileInfo(root).fileName());
    m_projectPath->setText(core::PathUtils::displayPath(root));
    m_tabs->setCurrentWidget(m_changes);
    m_undoNotice->hide();
    m_wasDeciding = false;
    onStatusChanged();
}

void RepositoryPage::onStatusChanged()
{
    const core::RepoStatus &status = m_state.status();
    m_versionButton->setText(status.isVisiting() ? tr("Visiting an old snapshot ▾")
                             : status.versionName.isEmpty() ? tr("Versions ▾")
                                                            : tr("Version: %1 ▾").arg(status.versionName));
    m_versionButton->setEnabled(status.hasFirstSnapshot());
    updateTabTitles();
    updateNotices();
}

void RepositoryPage::updateTabTitles()
{
    const qsizetype changed = m_state.status().files.size();
    m_tabs->setTabText(m_tabs->indexOf(m_changes), changed > 0 ? tr("Changes (%1)").arg(changed) : tr("Changes"));
    const qsizetype kept = m_state.putAside().size();
    m_tabs->setTabText(m_tabs->indexOf(m_putAside), kept > 0 ? tr("Put aside (%1)").arg(kept) : tr("Put aside"));
}

void RepositoryPage::updateNotices()
{
    const core::RepoStatus &status = m_state.status();
    m_visitNotice->setVisible(status.isVisiting());

    const bool deciding = status.needsDecisions();
    m_decisionNotice->setVisible(deciding);
    if (!deciding) {
        m_wasDeciding = false;
        return;
    }
    if (!m_wasDeciding)
        m_tabs->setCurrentWidget(m_changes); // the files to decide about are listed there
    m_wasDeciding = true;

    const auto open = std::count_if(status.files.cbegin(), status.files.cend(),
                                    [](const core::FileChange &file) { return file.kind == core::ChangeKind::Conflicted; });
    QString text;
    if (!status.pendingBringBack.isEmpty())
        text = tr("Bringing work back: some files were changed in both places.");
    else if (!status.bringInVersion.isEmpty())
        text = tr("Bringing in \"%1\": some files were changed in both versions.").arg(status.bringInVersion);
    else
        text = tr("Some files were changed in two places.");
    text += QLatin1Char(' ');
    text += open == 0 ? tr("Everything is decided. Choose \"Finish\" to complete it.")
          : open == 1 ? tr("Choose what to keep for the file marked \"Both changed\".")
                      : tr("Choose what to keep for the %1 files marked \"Both changed\".").arg(open);
    m_decisionNotice->setText(text);
    m_decisionNotice->clearButtons();
    QPushButton *finish = m_decisionNotice->addButton(tr("Finish"));
    finish->setEnabled(open == 0);
    connect(finish, &QPushButton::clicked, this, [this] { whenSucceeded(this, m_backend.finishDecisions(), [] {}); });
    QPushButton *cancel = m_decisionNotice->addButton(tr("Cancel and go back"));
    connect(cancel, &QPushButton::clicked, this, [this] {
        const auto answer = QMessageBox::question(this, tr("Cancel and go back?"),
                                                  tr("Everything goes back to how it was before this started. Your unsaved "
                                                     "work is kept safe."),
                                                  QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
        if (answer == QMessageBox::Yes)
            whenSucceeded(this, m_backend.cancelDecisions(), [] {});
    });
}

void RepositoryPage::rebuildVersionMenu()
{
    m_versionMenu->clear();
    const QAction *loading = m_versionMenu->addAction(tr("Loading versions…"));
    Q_UNUSED(loading)
    QPointer<RepositoryPage> self(this);
    whenSucceeded(this, m_backend.loadVersions([self](const QList<core::VersionInfo> &versions) {
        if (!self)
            return;
        QMenu *menu = self->m_versionMenu;
        menu->clear();
        const core::RepoStatus &status = self->m_state.status();
        const bool busyDeciding = status.needsDecisions();
        QString current;

        for (const core::VersionInfo &version : versions) {
            QAction *action = menu->addAction(version.name);
            action->setCheckable(true);
            action->setChecked(version.isCurrent);
            action->setEnabled(!busyDeciding);
            if (version.isCurrent)
                current = version.name;
            else
                connect(action, &QAction::triggered, self, [self, name = version.name] { self->switchVersion(name); });
        }
        menu->addSeparator();

        QAction *create = menu->addAction(tr("New version from here…"));
        create->setEnabled(!busyDeciding);
        connect(create, &QAction::triggered, self, &RepositoryPage::startNewVersion);

        QMenu *bringIn = menu->addMenu(tr("Bring changes from"));
        QMenu *remove = menu->addMenu(tr("Delete a version"));
        for (const core::VersionInfo &version : versions) {
            if (version.isCurrent)
                continue;
            QAction *bring = bringIn->addAction(version.name);
            bring->setEnabled(!current.isEmpty() && !busyDeciding);
            connect(bring, &QAction::triggered, self, [self, name = version.name, current] {
                BringInDialog dialog(self->m_backend, name, current, self);
                if (dialog.exec() == QDialog::Accepted)
                    whenSucceeded(self, self->m_backend.bringInVersion(name), [] {});
            });

            QAction *del = remove->addAction(version.name);
            del->setEnabled(version.isMergedIntoCurrent && !busyDeciding);
            if (!version.isMergedIntoCurrent)
                del->setToolTip(tr("It has snapshots that aren't in your current version yet. Bring it in first."));
            connect(del, &QAction::triggered, self, [self, name = version.name] {
                const auto answer = QMessageBox::question(self, tr("Delete version?"),
                    tr("Delete \"%1\"? Everything in it is already part of your current version.").arg(name),
                    QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
                if (answer == QMessageBox::Yes)
                    whenSucceeded(self, self->m_backend.deleteVersion(name), [] {});
            });
        }
        bringIn->setEnabled(!bringIn->isEmpty());
        remove->setEnabled(!remove->isEmpty());

        if (!current.isEmpty()) {
            QAction *rename = menu->addAction(tr("Rename \"%1\"…").arg(current));
            connect(rename, &QAction::triggered, self, &RepositoryPage::renameCurrentVersion);
        }
    }), [] {});
}

void RepositoryPage::switchVersion(const QString &name)
{
    const QString previous = m_state.status().isVisiting() ? QString() : m_state.status().versionName;
    whenSucceeded(this, m_backend.switchVersion(name), [this, name, previous] {
        if (previous.isEmpty())
            return;
        showUndo(tr("Switched to \"%1\". Your unsaved work from \"%2\" is kept for when you come back.").arg(name, previous),
                 [this, previous] { whenSucceeded(this, m_backend.switchVersion(previous), [] {}); });
    });
}

void RepositoryPage::startNewVersion()
{
    const bool visiting = m_state.status().isVisiting();
    const QString name = VersionNameDialog::ask(this, tr("Start a new version"),
        visiting ? tr("Keep working from this old snapshot as a new version. Nothing in your other versions changes.")
                 : tr("A new version starts from where you are now and keeps your unsaved work. Your current version stays as it is."),
        QStringLiteral("new-version"), tr("Start version"));
    if (!name.isEmpty())
        whenSucceeded(this, m_backend.createVersion(name), [] {});
}

void RepositoryPage::renameCurrentVersion()
{
    const QString current = m_state.status().versionName;
    const QString name = VersionNameDialog::ask(this, tr("Rename version"), tr("New name for \"%1\":").arg(current), current,
                                                tr("Rename"));
    if (!name.isEmpty())
        whenSucceeded(this, m_backend.renameVersion(current, name), [] {});
}

void RepositoryPage::showUndo(const QString &message, std::function<void()> undo)
{
    m_undoNotice->setText(message);
    m_undoNotice->clearButtons();
    QPushButton *button = m_undoNotice->addButton(tr("Undo"));
    connect(button, &QPushButton::clicked, this, [this, undo = std::move(undo)] {
        m_undoNotice->hide();
        undo();
    });
    QPushButton *dismiss = m_undoNotice->addButton(tr("OK"));
    connect(dismiss, &QPushButton::clicked, m_undoNotice, &QWidget::hide);
    m_undoNotice->show();
    m_undoTimer->start();
}

} // namespace gitease::ui
