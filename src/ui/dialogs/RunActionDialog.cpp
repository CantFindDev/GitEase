#include "ui/dialogs/RunActionDialog.h"

#include "core/i18n/Localization.h"
#include "ui/components/Buttons.h"
#include "ui/components/SettingsParts.h"
#include "ui/theme/Theme.h"
#include "ui/widgets/NoticeBar.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>

namespace gitease::ui {

QString RunActionDialog::describeStep(const core::ActionStep &step)
{
    QString command = step.command.trimmed();
    if (!command.startsWith(QLatin1StringView("git ")))
        command.prepend(QStringLiteral("git "));
    QStringList how;
    if (!step.forEach.isEmpty())
        how.append(core::L(QStringLiteral("actions.run.forEach"), {{QStringLiteral("name"), step.forEach}}));
    if (step.when == core::ActionStep::When::IfPreviousWorked)
        how.append(core::L(QStringLiteral("actions.run.ifWorked")));
    else if (step.when == core::ActionStep::When::IfPreviousFailed)
        how.append(core::L(QStringLiteral("actions.run.ifFailed")));
    if (!step.keepAs.isEmpty())
        how.append(core::L(QStringLiteral("actions.run.keepAs"), {{QStringLiteral("name"), step.keepAs}}));
    if (step.keepGoing)
        how.append(core::L(QStringLiteral("actions.run.keepGoing")));
    return how.isEmpty() ? command : command + QStringLiteral("  ·  ") + how.join(QStringLiteral(" · "));
}

RunActionDialog::RunActionDialog(const core::Action &action, QWidget *parent)
    : QDialog(parent)
    , m_action(action)
{
    setWindowTitle(core::L(QStringLiteral("actions.run.window"), {{QStringLiteral("name"), action.name}}));
    auto *layout = new QVBoxLayout(this);
    layout->setSpacing(themeSpace(QStringLiteral("md")));

    auto *intro = new QLabel(core::L(QStringLiteral("actions.run.intro"), {{QStringLiteral("name"), action.name}}), this);
    intro->setWordWrap(true);
    layout->addWidget(intro);
    if (!action.description.isEmpty())
        layout->addWidget(mutedLabel(action.description, QStringLiteral("sm"), this));

    // The commands, exactly as they will run, in order.
    auto *steps = new SettingsCard;
    auto *stepRows = new QVBoxLayout(steps);
    stepRows->setContentsMargins(themeSpace(QStringLiteral("md")), themeSpace(QStringLiteral("sm")),
                                 themeSpace(QStringLiteral("md")), themeSpace(QStringLiteral("sm")));
    for (int i = 0; i < action.steps.size(); ++i) {
        auto *line = new QLabel(QStringLiteral("%1.  %2").arg(i + 1).arg(describeStep(action.steps.at(i))), steps);
        line->setFont(themeMonoFont(QStringLiteral("sm")));
        line->setWordWrap(true);
        line->setTextInteractionFlags(Qt::TextSelectableByMouse);
        m_stepLines.append(line);
        stepRows->addWidget(line);
    }
    auto *scroll = new QScrollArea(this);
    scroll->setWidget(steps);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    layout->addWidget(scroll, 1);

    // Anything that can lose work is said out loud; the person may still go ahead (showRisks).
    m_warning = new NoticeBar(NoticeBar::Tone::Warning, this);
    layout->addWidget(m_warning);
    m_changes = mutedLabel(core::L(QStringLiteral("actions.run.changes")), QStringLiteral("sm"), this);
    layout->addWidget(m_changes);

    // The values it asks for.
    QList<core::ActionVariable> asked;
    for (const core::ActionVariable &variable : action.variables) {
        if (variable.kind != core::ActionVariable::Kind::List)
            asked.append(variable);
    }
    if (!asked.isEmpty()) {
        auto *card = new SettingsCard(this);
        auto *rows = new QVBoxLayout(card);
        rows->setContentsMargins(0, 0, 0, 0);
        rows->setSpacing(0);
        for (const core::ActionVariable &variable : std::as_const(asked)) {
            const QString question = variable.question.isEmpty() ? variable.name : variable.question;
            QWidget *field = nullptr;
            if (variable.kind == core::ActionVariable::Kind::Choice) {
                auto *pick = new QComboBox;
                pick->addItems(variable.values);
                connect(pick, &QComboBox::currentIndexChanged, this, &RunActionDialog::showRisks);
                m_picked.insert(variable.name, pick);
                field = pick;
            } else {
                auto *edit = new QLineEdit;
                edit->setText(variable.defaultValue);
                edit->setMinimumWidth(220);
                connect(edit, &QLineEdit::textChanged, this, &RunActionDialog::showRisks);
                m_asked.insert(variable.name, edit);
                field = edit;
            }
            rows->addWidget(makeSettingsRow(card, question, QStringLiteral("{%1}").arg(variable.name), field));
        }
        layout->addWidget(card);
    }

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, this);
    m_run = new PillButton(core::L(QStringLiteral("actions.run.button")), PillButton::Variant::Primary, this);
    m_run->setIconName(QStringLiteral("action"));
    buttons->addButton(m_run, QDialogButtonBox::AcceptRole);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);
    showRisks();
    resize(620, 460);
}

void RunActionDialog::showRisks()
{
    const QList<core::CommandSafety::Assessment> risks = core::Actions::risks(m_action, core::Actions::knownValues(m_action, answers()));
    QStringList dangers;
    bool changes = false;
    for (int i = 0; i < m_stepLines.size(); ++i) {
        const core::CommandSafety::Assessment &risk = risks.value(i);
        const bool risky = risk.risk == core::CommandSafety::Risk::Dangerous || risk.risk == core::CommandSafety::Risk::Blocked;
        m_stepLines.at(i)->setStyleSheet(
            risky ? QStringLiteral("color: %1;").arg(themeColor(QStringLiteral("color.state.deleted")).name()) : QString());
        if (risky)
            dangers.append(core::L(QStringLiteral("actions.run.dangerLine"), {{QStringLiteral("step"), i + 1}, {QStringLiteral("why"), risk.explanation}}));
        changes = changes || risk.risk != core::CommandSafety::Risk::ReadOnly;
    }
    m_warning->setText(core::L(QStringLiteral("actions.run.dangerous")) + QLatin1Char('\n') + dangers.join(QLatin1Char('\n')));
    m_warning->setVisible(!dangers.isEmpty());
    m_changes->setVisible(dangers.isEmpty() && changes);
    m_run->setVariant(dangers.isEmpty() ? PillButton::Variant::Primary : PillButton::Variant::Danger);
    m_run->setDefault(dangers.isEmpty());
}

QHash<QString, QString> RunActionDialog::answers() const
{
    QHash<QString, QString> values;
    for (auto it = m_asked.cbegin(); it != m_asked.cend(); ++it)
        values.insert(it.key(), it.value()->text());
    for (auto it = m_picked.cbegin(); it != m_picked.cend(); ++it)
        values.insert(it.key(), it.value()->currentText());
    return values;
}

} // namespace gitease::ui
