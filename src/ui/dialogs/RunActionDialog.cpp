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
    const QList<core::CommandSafety::Assessment> risks = core::Actions::risks(action);
    QStringList dangers;
    bool changes = false;
    for (int i = 0; i < action.steps.size(); ++i) {
        auto *line = new QLabel(QStringLiteral("%1.  %2").arg(i + 1).arg(describeStep(action.steps.at(i))), steps);
        line->setFont(themeMonoFont(QStringLiteral("sm")));
        line->setWordWrap(true);
        line->setTextInteractionFlags(Qt::TextSelectableByMouse);
        const core::CommandSafety::Risk risk = risks.value(i).risk;
        if (risk == core::CommandSafety::Risk::Dangerous) {
            line->setStyleSheet(QStringLiteral("color: %1;").arg(themeColor(QStringLiteral("color.state.deleted")).name()));
            dangers.append(core::L(QStringLiteral("actions.run.dangerLine"),
                                   {{QStringLiteral("step"), i + 1}, {QStringLiteral("why"), risks.value(i).explanation}}));
        }
        changes = changes || risk != core::CommandSafety::Risk::ReadOnly;
        stepRows->addWidget(line);
    }
    auto *scroll = new QScrollArea(this);
    scroll->setWidget(steps);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    layout->addWidget(scroll, 1);

    // Anything that can lose work is said out loud; the person may still go ahead.
    if (!dangers.isEmpty()) {
        auto *warning = new NoticeBar(NoticeBar::Tone::Warning, this);
        warning->setText(core::L(QStringLiteral("actions.run.dangerous")) + QLatin1Char('\n') + dangers.join(QLatin1Char('\n')));
        layout->addWidget(warning);
    } else if (changes) {
        layout->addWidget(mutedLabel(core::L(QStringLiteral("actions.run.changes")), QStringLiteral("sm"), this));
    }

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
                m_picked.insert(variable.name, pick);
                field = pick;
            } else {
                auto *edit = new QLineEdit;
                edit->setText(variable.defaultValue);
                edit->setMinimumWidth(220);
                m_asked.insert(variable.name, edit);
                field = edit;
            }
            rows->addWidget(makeSettingsRow(card, question, QStringLiteral("{%1}").arg(variable.name), field));
        }
        layout->addWidget(card);
    }

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, this);
    auto *run = new PillButton(core::L(QStringLiteral("actions.run.button")),
                               dangers.isEmpty() ? PillButton::Variant::Primary : PillButton::Variant::Danger, this);
    run->setIconName(QStringLiteral("action"));
    buttons->addButton(run, QDialogButtonBox::AcceptRole);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);
    if (dangers.isEmpty())
        run->setDefault(true);
    resize(620, 460);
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
