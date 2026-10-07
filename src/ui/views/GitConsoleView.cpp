#include "ui/views/GitConsoleView.h"
#include "core/i18n/Localization.h"
#include "ui/components/Inputs.h"
#include "ui/theme/Theme.h"

#include "core/console/AnsiText.h"
#include "core/console/CommandSafety.h"
#include "core/local/ConsoleHistory.h"
#include "core/errors/GitErrorTranslator.h"
#include "core/service/GitOperation.h"
#include "core/service/IGitBackend.h"
#include "core/service/RepositoryState.h"
#include "ui/OperationFeedback.h"
#include "ui/components/Buttons.h"
#include "ui/components/Labels.h"
#include "ui/dialogs/ErrorDialog.h"

#include "app/settings/AppSettings.h"

#include <QCheckBox>
#include <QCompleter>
#include <QStringListModel>
#include <QAbstractItemView>
#include <QPointer>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QVBoxLayout>

#include <memory>

namespace gitease::ui {
namespace {

/// The colour of a command as it was run; asked for each time, so a hot reload takes effect.
QColor commandColor()
{
    return themeColor(QStringLiteral("color.accent.text"));
}

/// The colour of something that went wrong.
QColor problemColor()
{
    return themeColor(QStringLiteral("color.state.deleted"));
}

/// The colour of commands GitEase's own actions ran, quieter than the person's own.
QColor mutedColor()
{
    return themeColor(QStringLiteral("color.text.muted"));
}

/// The colour of GitEase's own notes between answers.
QColor noteColor()
{
    return themeColor(QStringLiteral("color.notice.warning"));
}

} // namespace

GitConsoleView::GitConsoleView(core::IGitBackend &backend, app::AppSettings &settings, QWidget *parent)
    : QWidget(parent)
    , m_backend(backend)
    , m_settings(settings)
    , m_output(new QPlainTextEdit(this))
    , m_input(new QLineEdit(this))
    , m_run(new PillButton(core::L(QStringLiteral("consoleView.run")), PillButton::Variant::Primary, this))
    , m_stop(new PillButton(core::L(QStringLiteral("consoleView.stop")), PillButton::Variant::Secondary, this))
    , m_hint(new QLabel(this))
{
    auto *warning = new QLabel(core::L(QStringLiteral("consoleView.bPeopleWhoAlreadyKnowGit")), this);
    warning->setWordWrap(true);
    warning->setStyleSheet(QStringLiteral("QLabel { %1 padding: %2px; }")
        .arg(Theme::instance().tintedBoxCss(QStringLiteral("color.notice.warning"),
                                            QStringLiteral("alpha.noticeFill"),
                                            QStringLiteral("alpha.noticeBorder")))
        .arg(themeSpace(QStringLiteral("sm"))));

    const QFont mono = themeMonoFont(QStringLiteral("md"));
    m_output->setFont(mono);
    m_output->setFrameShape(QFrame::NoFrame);
    QPalette canvas = m_output->palette();
    canvas.setColor(QPalette::Base, themeColor(QStringLiteral("color.bg.canvas")));
    m_output->setPalette(canvas);
    m_output->setReadOnly(true);
    m_output->setLineWrapMode(QPlainTextEdit::NoWrap);
    m_output->setPlaceholderText(core::L(QStringLiteral("consoleView.answersGitAppearHere")));

    m_input->setFont(mono);
    QPalette field = m_input->palette();
    field.setColor(QPalette::Base, themeColor(QStringLiteral("color.bg.input")));
    m_input->setPalette(field);
    m_input->setPlaceholderText(core::L(QStringLiteral("consoleView.logOneline")));
    m_input->setClearButtonEnabled(true);
    m_input->installEventFilter(this);
    m_completer = new QCompleter(this);
    m_completer->setCaseSensitivity(Qt::CaseInsensitive);
    m_completer->setCompletionMode(QCompleter::PopupCompletion);
    m_completer->setWidget(m_input);
    connect(m_completer, QOverload<const QString &>::of(&QCompleter::activated), this, &GitConsoleView::insertCompletion);
    connect(m_input, &QLineEdit::textEdited, this, &GitConsoleView::suggest);
    connect(m_backend.state(), &core::RepositoryState::opened, this, &GitConsoleView::loadHistory);
    loadHistory();
    connect(m_input, &QLineEdit::returnPressed, this, &GitConsoleView::run);
    connect(m_run, &QPushButton::clicked, this, &GitConsoleView::run);
    m_stop->setEnabled(false);
    connect(m_stop, &QPushButton::clicked, this, [this] {
        if (m_running)
            m_running->cancel();
    });
    auto *clear = new PillButton(core::L(QStringLiteral("consoleView.clear")), PillButton::Variant::Ghost, this);
    connect(clear, &QPushButton::clicked, m_output, &QPlainTextEdit::clear);

    auto *echoToggle = new Switch(core::L(QStringLiteral("consoleView.echoCommands")), this);
    echoToggle->setToolTip(core::L(QStringLiteral("consoleView.echoCommandsHint")));
    echoToggle->setChecked(m_settings.echoCommands());
    connect(echoToggle, &Switch::toggled, this, [this](bool on) {
        m_settings.setEchoCommands(on);
        m_lastEchoedAction.clear();
    });
    connect(&m_backend, &core::IGitBackend::commandRunning, this, &GitConsoleView::echo);
    m_output->setMaximumBlockCount(5000);

    m_hint->setWordWrap(true);
    m_hint->setForegroundRole(QPalette::PlaceholderText);
    m_hint->setText(core::L(QStringLiteral("consoleView.tipUpDownArrowKeysBring")));

    auto *inputRow = new QHBoxLayout;
    auto *prompt = new QLabel(QStringLiteral("git"), this);
    prompt->setFont(mono);
    inputRow->addWidget(prompt);
    inputRow->addWidget(m_input, 1);
    inputRow->addWidget(m_run);
    inputRow->addWidget(m_stop);
    inputRow->addWidget(clear);

    auto *header = new PaneHeader(QStringLiteral("console"), core::L(QStringLiteral("project.console")), this);
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(header);
    layout->addWidget(warning);
    layout->addWidget(m_output, 1);
    layout->addLayout(inputRow);
    layout->addWidget(echoToggle);
    layout->addWidget(m_hint);
}

void GitConsoleView::echo(const QString &action, const core::GitCommand &command)
{
    if (m_running || !m_settings.echoCommands())
        return;
    if (action != m_lastEchoedAction) {
        append(core::L(QStringLiteral("consoleView.echoAction"), {{QStringLiteral("action"), action}}), noteColor());
        m_lastEchoedAction = action;
    }
    append(QStringLiteral("$ git ") + core::CommandSafety::joinCommandLine(command.arguments), mutedColor());
    if (command.standardInput.isEmpty() || !command.standardInput.contains('\0'))
        return;
    QStringList files;
    for (const QByteArray &part : command.standardInput.split('\0')) {
        if (!part.isEmpty())
            files.append(QString::fromUtf8(part));
    }
    constexpr int kShown = 5;
    const QString shown = files.mid(0, kShown).join(core::L(QStringLiteral("common.listSeparator")));
    append(files.size() > kShown
               ? core::L(QStringLiteral("consoleView.echoFilesMore"), {{QStringLiteral("files"), shown},
                                                                       {QStringLiteral("count"), int(files.size() - kShown)}})
               : core::L(QStringLiteral("consoleView.echoFiles"), {{QStringLiteral("files"), shown}}),
           mutedColor());
}

bool GitConsoleView::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_input && event->type() == QEvent::KeyPress && !m_history.isEmpty()) {
        const int key = static_cast<QKeyEvent *>(event)->key();
        if (key == Qt::Key_Up || key == Qt::Key_Down) {
            m_historyPosition = qBound(0, m_historyPosition + (key == Qt::Key_Up ? -1 : 1), int(m_history.size()));
            m_input->setText(m_historyPosition < m_history.size() ? m_history[m_historyPosition] : QString());
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void GitConsoleView::run()
{
    if (m_running)
        return;
    const QString line = m_input->text().trimmed();
    if (line.isEmpty())
        return;
    QString problem;
    const std::optional<QStringList> arguments = core::CommandSafety::splitCommandLine(line, &problem);
    if (!arguments || arguments->isEmpty()) {
        append(QStringLiteral("$ git ") + line, commandColor());
        append(arguments ? core::L(QStringLiteral("consoleView.typeGitCommandExampleStatus")) : problem, problemColor());
        return;
    }
    const core::CommandSafety::Assessment assessment = core::CommandSafety::assess(*arguments);
    if (assessment.risk == core::CommandSafety::Risk::Blocked) {
        append(QStringLiteral("$ git ") + line, commandColor());
        append(assessment.explanation, problemColor());
        return;
    }
    if (assessment.risk == core::CommandSafety::Risk::Dangerous) {
        bool confirmed = false;
        const QString typed = QInputDialog::getText(this, core::L(QStringLiteral("consoleView.commandLoseWork")),
            core::L(QStringLiteral("consoleView.explanationGiteaseKeepsSafetyBackupFiles"), {{QStringLiteral("explanation"), assessment.explanation}, {QStringLiteral("word"), assessment.confirmWord}}),
            QLineEdit::Normal, QString(), &confirmed);
        if (!confirmed || typed.trimmed().compare(assessment.confirmWord, Qt::CaseInsensitive) != 0) {
            append(QStringLiteral("$ git ") + line, commandColor());
            append(core::L(QStringLiteral("consoleView.notRun")), noteColor());
            return;
        }
    }

    m_history.removeAll(line);
    m_history.append(line);
    m_historyPosition = int(m_history.size());
    core::ConsoleHistory::write(m_backend.state()->localFolder(), m_history);
    m_input->clear();
    append(QStringLiteral("$ git ") + arguments->join(QLatin1Char(' ')), commandColor());

    const bool lookOnly = assessment.risk == core::CommandSafety::Risk::ReadOnly;
    auto answer = std::make_shared<core::GitResult>();
    m_running = m_backend.runConsoleCommand(*arguments, lookOnly, [answer](const core::GitResult &result) { *answer = result; },
                                            [this](const QString &ref) {
                                                if (!ref.isEmpty())
                                                    append(core::L(QStringLiteral("consoleView.safetyBackupKeptSeePutAside")), noteColor());
                                            });
    setRunning(true);
    onFinished(this, m_running,
        [this, answer, arguments] {
            m_running = nullptr;
            setRunning(false);
            const QString out = QString::fromUtf8(answer->standardOutput);
            if (!out.trimmed().isEmpty())
                appendColoured(out.trimmed());
            if (!answer->standardError.trimmed().isEmpty())
                append(answer->standardError.trimmed(), answer->succeeded() ? QColor() : problemColor());
            if (answer->succeeded()) {
                if (out.trimmed().isEmpty() && answer->standardError.trimmed().isEmpty())
                    append(core::L(QStringLiteral("consoleView.done")), noteColor());
                return;
            }
            const core::UserFacingError error = core::GitErrorTranslator::translate(core::GitCommand{*arguments}, *answer);
            append(core::L(QStringLiteral("consoleView.titleSuggestionCode"), {{QStringLiteral("title"), error.title()}, {QStringLiteral("suggestion"), error.suggestion()}, {QStringLiteral("code"), error.code}}), problemColor());
        },
        [this](const core::UserFacingError &error) {
            m_running = nullptr;
            setRunning(false);
            if (error.isError())
                append(error.title() + QLatin1Char(' ') + error.message(), problemColor());
            else
                append(core::L(QStringLiteral("consoleView.stopped")), noteColor());
        });
}

void GitConsoleView::append(const QString &text, const QColor &color)
{
    const QString html = QStringLiteral("<pre style=\"margin:0;white-space:pre-wrap;%1\">%2</pre>")
                             .arg(color.isValid() ? QStringLiteral("color:%1;").arg(color.name()) : QString(), text.toHtmlEscaped());
    m_output->appendHtml(html);
    m_output->verticalScrollBar()->setValue(m_output->verticalScrollBar()->maximum());
}

void GitConsoleView::appendColoured(const QString &text)
{
    static const char *const kTokens[] = {"color.text.muted", "color.state.deleted", "color.state.added", "color.state.modified",
                                          "color.state.renamed", "color.state.note", "color.accent.text", "color.text.primary"};
    QString html = QStringLiteral("<pre style=\"margin:0;white-space:pre-wrap;\">");
    for (const core::AnsiSpan &span : core::parseAnsi(text)) {
        QString style;
        if (span.color >= 0 && span.color < 8)
            style += QStringLiteral("color:%1;").arg(themeColor(QString::fromLatin1(kTokens[span.color])).name());
        if (span.bold)
            style += QStringLiteral("font-weight:bold;");
        html += style.isEmpty() ? span.text.toHtmlEscaped()
                                : QStringLiteral("<span style=\"%1\">%2</span>").arg(style, span.text.toHtmlEscaped());
    }
    html += QStringLiteral("</pre>");
    m_output->appendHtml(html);
    m_output->verticalScrollBar()->setValue(m_output->verticalScrollBar()->maximum());
}

void GitConsoleView::loadHistory()
{
    m_history = core::ConsoleHistory::read(m_backend.state()->localFolder());
    m_historyPosition = int(m_history.size());
}

void GitConsoleView::suggest()
{
    const QString text = m_input->text();
    const qsizetype tokenStart = text.lastIndexOf(QLatin1Char(' ')) + 1;
    const QString token = text.mid(tokenStart);
    if (token.isEmpty()) {
        m_completer->popup()->hide();
        return;
    }
    QStringList words;
    if (tokenStart == 0 || text.left(tokenStart).trimmed().compare(QLatin1StringView("git"), Qt::CaseInsensitive) == 0) {
        words = {QStringLiteral("add"), QStringLiteral("blame"), QStringLiteral("branch"), QStringLiteral("checkout"),
                 QStringLiteral("cherry-pick"), QStringLiteral("commit"), QStringLiteral("config"), QStringLiteral("diff"),
                 QStringLiteral("fetch"), QStringLiteral("grep"), QStringLiteral("lfs"), QStringLiteral("log"), QStringLiteral("ls-files"),
                 QStringLiteral("merge"), QStringLiteral("mv"), QStringLiteral("pull"), QStringLiteral("push"), QStringLiteral("rebase"),
                 QStringLiteral("reflog"), QStringLiteral("remote"), QStringLiteral("reset"), QStringLiteral("restore"),
                 QStringLiteral("rev-parse"), QStringLiteral("rm"), QStringLiteral("show"), QStringLiteral("shortlog"),
                 QStringLiteral("stash"), QStringLiteral("status"), QStringLiteral("switch"), QStringLiteral("tag")};
    } else {
        words = m_versionNames;
        for (const core::FileChange &file : m_backend.state()->status().files)
            words.append(file.path);
    }
    words.removeDuplicates();
    m_completer->setModel(new QStringListModel(words, m_completer));
    m_completer->setCompletionPrefix(token);
    if (m_completer->completionCount() == 0
        || (m_completer->completionCount() == 1 && m_completer->currentCompletion() == token)) {
        m_completer->popup()->hide();
        return;
    }
    QRect where = m_input->rect();
    where.setWidth(m_completer->popup()->sizeHintForColumn(0) + m_completer->popup()->verticalScrollBar()->sizeHint().width());
    m_completer->complete(where);
}

void GitConsoleView::insertCompletion(const QString &completion)
{
    const QString text = m_input->text();
    const qsizetype tokenStart = text.lastIndexOf(QLatin1Char(' ')) + 1;
    const bool quote = completion.contains(QLatin1Char(' '));
    m_input->setText(text.left(tokenStart) + (quote ? QLatin1Char('"') + completion + QLatin1Char('"') : completion) + QLatin1Char(' '));
}

void GitConsoleView::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    QPointer<GitConsoleView> self(this);
    m_backend.loadVersions([self](const QList<core::VersionInfo> &versions) {
        if (!self)
            return;
        self->m_versionNames.clear();
        for (const core::VersionInfo &version : versions)
            self->m_versionNames.append(version.name);
    });
}

void GitConsoleView::setRunning(bool running)
{
    m_run->setEnabled(!running);
    m_stop->setEnabled(running);
    m_input->setEnabled(!running);
    if (!running)
        m_input->setFocus();
}

} // namespace gitease::ui
