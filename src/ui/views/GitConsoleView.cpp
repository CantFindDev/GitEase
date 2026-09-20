#include "ui/views/GitConsoleView.h"
#include "core/i18n/Localization.h"
#include "ui/theme/Theme.h"

#include "core/console/CommandSafety.h"
#include "core/errors/GitErrorTranslator.h"
#include "core/service/GitOperation.h"
#include "core/service/IGitBackend.h"
#include "core/service/RepositoryState.h"
#include "ui/OperationFeedback.h"
#include "ui/dialogs/ErrorDialog.h"

#include <QFontDatabase>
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

const QColor kCommandColor(0x3d, 0x7a, 0xd6);
// Asked for each time rather than held in a constant, so a hot reload takes effect.
QColor problemColor()
{
    return themeColor(QStringLiteral("color.state.deleted"));
}
const QColor kNoteColor(0xc9, 0xa2, 0x27);

} // namespace

GitConsoleView::GitConsoleView(core::IGitBackend &backend, QWidget *parent)
    : QWidget(parent)
    , m_backend(backend)
    , m_output(new QPlainTextEdit(this))
    , m_input(new QLineEdit(this))
    , m_run(new QPushButton(core::L(QStringLiteral("consoleView.run")), this))
    , m_stop(new QPushButton(core::L(QStringLiteral("consoleView.stop")), this))
    , m_hint(new QLabel(this))
{
    auto *warning = new QLabel(core::L(QStringLiteral("consoleView.bPeopleWhoAlreadyKnowGit")), this);
    warning->setWordWrap(true);
    warning->setStyleSheet(QStringLiteral("QLabel { %1 padding: %2px; }")
        .arg(Theme::instance().tintedBoxCss(QStringLiteral("color.notice.warning"),
                                            QStringLiteral("alpha.noticeFill"),
                                            QStringLiteral("alpha.noticeBorder")))
        .arg(themeSpace(QStringLiteral("sm"))));

    const QFont mono = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    m_output->setFont(mono);
    m_output->setReadOnly(true);
    m_output->setLineWrapMode(QPlainTextEdit::NoWrap);
    m_output->setPlaceholderText(core::L(QStringLiteral("consoleView.answersGitAppearHere")));

    m_input->setFont(mono);
    m_input->setPlaceholderText(core::L(QStringLiteral("consoleView.logOneline")));
    m_input->setClearButtonEnabled(true);
    m_input->installEventFilter(this);
    connect(m_input, &QLineEdit::returnPressed, this, &GitConsoleView::run);
    connect(m_run, &QPushButton::clicked, this, &GitConsoleView::run);
    m_stop->setEnabled(false);
    connect(m_stop, &QPushButton::clicked, this, [this] {
        if (m_running)
            m_running->cancel();
    });
    auto *clear = new QPushButton(core::L(QStringLiteral("consoleView.clear")), this);
    connect(clear, &QPushButton::clicked, m_output, &QPlainTextEdit::clear);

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

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(warning);
    layout->addWidget(m_output, 1);
    layout->addLayout(inputRow);
    layout->addWidget(m_hint);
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
        append(QStringLiteral("$ git ") + line, kCommandColor);
        append(arguments ? core::L(QStringLiteral("consoleView.typeGitCommandExampleStatus")) : problem, problemColor());
        return;
    }
    const core::CommandSafety::Assessment assessment = core::CommandSafety::assess(*arguments);
    if (assessment.risk == core::CommandSafety::Risk::Blocked) {
        append(QStringLiteral("$ git ") + line, kCommandColor);
        append(assessment.explanation, problemColor());
        return;
    }
    if (assessment.risk == core::CommandSafety::Risk::Dangerous) {
        bool confirmed = false;
        const QString typed = QInputDialog::getText(this, core::L(QStringLiteral("consoleView.commandLoseWork")),
            core::L(QStringLiteral("consoleView.explanationGiteaseKeepsSafetyBackupFiles"), {{QStringLiteral("explanation"), assessment.explanation}, {QStringLiteral("word"), assessment.confirmWord}}),
            QLineEdit::Normal, QString(), &confirmed);
        if (!confirmed || typed.trimmed().compare(assessment.confirmWord, Qt::CaseInsensitive) != 0) {
            append(QStringLiteral("$ git ") + line, kCommandColor);
            append(core::L(QStringLiteral("consoleView.notRun")), kNoteColor);
            return;
        }
    }

    m_history.removeAll(line);
    m_history.append(line);
    m_historyPosition = int(m_history.size());
    m_input->clear();
    append(QStringLiteral("$ git ") + arguments->join(QLatin1Char(' ')), kCommandColor);

    const bool lookOnly = assessment.risk == core::CommandSafety::Risk::ReadOnly;
    auto answer = std::make_shared<core::GitResult>();
    m_running = m_backend.runConsoleCommand(*arguments, lookOnly, [answer](const core::GitResult &result) { *answer = result; },
                                            [this](const QString &ref) {
                                                if (!ref.isEmpty())
                                                    append(core::L(QStringLiteral("consoleView.safetyBackupKeptSeePutAside")), kNoteColor);
                                            });
    setRunning(true);
    onFinished(this, m_running,
        [this, answer, arguments] {
            m_running = nullptr;
            setRunning(false);
            const QString out = QString::fromUtf8(answer->standardOutput);
            if (!out.trimmed().isEmpty())
                append(out.trimmed());
            if (!answer->standardError.trimmed().isEmpty())
                append(answer->standardError.trimmed(), answer->succeeded() ? QColor() : problemColor());
            if (answer->succeeded()) {
                if (out.trimmed().isEmpty() && answer->standardError.trimmed().isEmpty())
                    append(core::L(QStringLiteral("consoleView.done")), kNoteColor);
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
                append(core::L(QStringLiteral("consoleView.stopped")), kNoteColor);
        });
}

void GitConsoleView::append(const QString &text, const QColor &color)
{
    const QString html = QStringLiteral("<pre style=\"margin:0;white-space:pre-wrap;%1\">%2</pre>")
                             .arg(color.isValid() ? QStringLiteral("color:%1;").arg(color.name()) : QString(), text.toHtmlEscaped());
    m_output->appendHtml(html);
    m_output->verticalScrollBar()->setValue(m_output->verticalScrollBar()->maximum());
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
