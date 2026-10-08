#include "ui/dialogs/ActionEditorDialog.h"

#include "core/i18n/Localization.h"
#include "ui/components/Buttons.h"
#include "ui/components/Inputs.h"
#include "ui/components/Labels.h"
#include "ui/components/SettingsParts.h"
#include "ui/theme/Theme.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>

namespace gitease::ui {
namespace {

constexpr const char *kRole = "actionField"; ///< which field of its row a control is

/// The items typed as "a, b, c", trimmed, empty ones left out.
QStringList itemsOf(const QString &text)
{
    QStringList items;
    for (const QString &part : text.split(QLatin1Char(','))) {
        if (!part.trimmed().isEmpty())
            items.append(part.trimmed());
    }
    return items;
}

/// The control of `row` marked as `field`.
template <typename T>
T *field(QWidget *row, const char *field)
{
    for (T *child : row->findChildren<T *>()) {
        if (child->property(kRole).toString() == QLatin1StringView(field))
            return child;
    }
    return nullptr;
}

template <typename T>
T *marked(T *widget, const char *field)
{
    widget->setProperty(kRole, QString::fromLatin1(field));
    return widget;
}

} // namespace

ActionEditorDialog::ActionEditorDialog(const core::Action &action, QWidget *parent)
    : QDialog(parent)
    , m_action(action)
    , m_name(new QLineEdit(action.name, this))
    , m_description(new QLineEdit(action.description, this))
    , m_valuesCard(new SettingsCard)
    , m_values(new QVBoxLayout(m_valuesCard))
    , m_stepsCard(new SettingsCard)
    , m_steps(new QVBoxLayout(m_stepsCard))
    , m_problems(new QLabel(this))
    , m_save(new PillButton(core::L(QStringLiteral("actions.edit.save")), PillButton::Variant::Primary, this))
{
    setWindowTitle(action.id.isEmpty() ? core::L(QStringLiteral("actions.edit.newWindow"))
                                       : core::L(QStringLiteral("actions.edit.window"), {{QStringLiteral("name"), action.name}}));
    m_name->setPlaceholderText(core::L(QStringLiteral("actions.edit.namePlaceholder")));
    m_description->setPlaceholderText(core::L(QStringLiteral("actions.edit.descriptionPlaceholder")));
    connect(m_name, &QLineEdit::textChanged, this, &ActionEditorDialog::updateProblems);

    auto *page = new QWidget;
    auto *content = new QVBoxLayout(page);
    content->setContentsMargins(0, 0, themeSpace(QStringLiteral("sm")), 0);
    content->setSpacing(themeSpace(QStringLiteral("md")));
    content->addWidget(new SectionLabel(core::L(QStringLiteral("actions.edit.nameLabel")), page));
    content->addWidget(m_name);
    content->addWidget(m_description);

    // Values.
    auto *valuesHead = new QHBoxLayout;
    valuesHead->addWidget(new SectionLabel(core::L(QStringLiteral("actions.edit.valuesLabel")), page), 1);
    auto *addValue = new PillButton(core::L(QStringLiteral("actions.edit.addValue")), PillButton::Variant::Ghost, page);
    addValue->setIconName(QStringLiteral("add"));
    valuesHead->addWidget(addValue);
    content->addLayout(valuesHead);
    content->addWidget(mutedLabel(core::L(QStringLiteral("actions.edit.valuesHint")), QStringLiteral("sm"), page));
    m_values->setContentsMargins(themeSpace(QStringLiteral("sm")), themeSpace(QStringLiteral("xs")),
                                 themeSpace(QStringLiteral("sm")), themeSpace(QStringLiteral("xs")));
    content->addWidget(m_valuesCard);
    connect(addValue, &QPushButton::clicked, this, [this] {
        readRows();
        core::ActionVariable variable;
        variable.name = QStringLiteral("value%1").arg(m_action.variables.size() + 1);
        m_action.variables.append(variable);
        rebuild();
    });

    // Steps.
    auto *stepsHead = new QHBoxLayout;
    stepsHead->addWidget(new SectionLabel(core::L(QStringLiteral("actions.edit.stepsLabel")), page), 1);
    auto *addStep = new PillButton(core::L(QStringLiteral("actions.edit.addStep")), PillButton::Variant::Ghost, page);
    addStep->setIconName(QStringLiteral("add"));
    stepsHead->addWidget(addStep);
    content->addLayout(stepsHead);
    content->addWidget(mutedLabel(core::L(QStringLiteral("actions.edit.builtIns")), QStringLiteral("sm"), page));
    m_steps->setContentsMargins(themeSpace(QStringLiteral("sm")), themeSpace(QStringLiteral("xs")),
                                themeSpace(QStringLiteral("sm")), themeSpace(QStringLiteral("xs")));
    content->addWidget(m_stepsCard);
    content->addStretch(1);
    connect(addStep, &QPushButton::clicked, this, [this] {
        readRows();
        m_action.steps.append(core::ActionStep());
        rebuild();
    });

    auto *scroll = new QScrollArea(this);
    scroll->setWidget(page);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

    m_problems->setWordWrap(true);
    m_problems->setStyleSheet(QStringLiteral("color: %1;").arg(themeColor(QStringLiteral("color.state.deleted")).name()));
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, this);
    buttons->addButton(m_save, QDialogButtonBox::AcceptRole);
    connect(buttons, &QDialogButtonBox::accepted, this, [this] {
        readRows();
        accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto *layout = new QVBoxLayout(this);
    layout->setSpacing(themeSpace(QStringLiteral("md")));
    layout->addWidget(scroll, 1);
    layout->addWidget(m_problems);
    layout->addWidget(buttons);
    resize(820, 680);
    if (m_action.steps.isEmpty())
        m_action.steps.append(core::ActionStep());
    rebuild();
}

void ActionEditorDialog::rebuild()
{
    m_rebuilding = true;
    for (QVBoxLayout *rows : {m_values, m_steps}) {
        while (QLayoutItem *item = rows->takeAt(0)) {
            delete item->widget();
            delete item;
        }
    }

    // Names a step can repeat over: the lists, GitEase's own lists, and results kept before it.
    QStringList lists{QString(), QStringLiteral("versions"), QStringLiteral("branches"), QStringLiteral("changedFiles")};
    for (const core::ActionVariable &variable : std::as_const(m_action.variables)) {
        if (variable.kind == core::ActionVariable::Kind::List && !variable.name.isEmpty())
            lists.append(variable.name);
    }

    for (int i = 0; i < m_action.variables.size(); ++i) {
        const core::ActionVariable &variable = m_action.variables.at(i);
        auto *row = new QWidget(m_valuesCard);
        auto *line = new QHBoxLayout(row);
        line->setContentsMargins(0, themeSpace(QStringLiteral("xs")), 0, themeSpace(QStringLiteral("xs")));
        auto *name = marked(new QLineEdit(variable.name, row), "name");
        name->setPlaceholderText(core::L(QStringLiteral("actions.edit.valueName")));
        name->setFixedWidth(130);
        auto *kind = marked(new QComboBox(row), "kind");
        kind->addItem(core::L(QStringLiteral("actions.edit.kindAsk")), int(core::ActionVariable::Kind::Ask));
        kind->addItem(core::L(QStringLiteral("actions.edit.kindChoice")), int(core::ActionVariable::Kind::Choice));
        kind->addItem(core::L(QStringLiteral("actions.edit.kindList")), int(core::ActionVariable::Kind::List));
        kind->setCurrentIndex(kind->findData(int(variable.kind)));
        auto *question = marked(new QLineEdit(variable.question, row), "question");
        question->setPlaceholderText(core::L(QStringLiteral("actions.edit.questionPlaceholder")));
        auto *items = marked(new QLineEdit(variable.values.join(QStringLiteral(", ")), row), "items");
        items->setPlaceholderText(core::L(QStringLiteral("actions.edit.itemsPlaceholder")));
        auto *fallback = marked(new QLineEdit(variable.defaultValue, row), "default");
        fallback->setPlaceholderText(core::L(QStringLiteral("actions.edit.defaultPlaceholder")));
        const bool asks = variable.kind == core::ActionVariable::Kind::Ask;
        question->setVisible(variable.kind != core::ActionVariable::Kind::List);
        items->setVisible(!asks);
        fallback->setVisible(asks);
        auto *remove = new IconButton(QStringLiteral("close"), core::L(QStringLiteral("actions.edit.removeValue")), row);
        line->addWidget(name);
        line->addWidget(kind);
        line->addWidget(question, 1);
        line->addWidget(items, 1);
        line->addWidget(fallback, 1);
        line->addWidget(remove);
        m_values->addWidget(row);
        for (QLineEdit *edit : {name, question, items, fallback})
            connect(edit, &QLineEdit::textChanged, this, [this] {
                if (!m_rebuilding) {
                    readRows();
                    updateProblems();
                }
            });
        connect(kind, &QComboBox::currentIndexChanged, this, [this] {
            if (m_rebuilding)
                return;
            readRows();
            rebuild(); // the fields that matter change with the kind
        });
        connect(remove, &QToolButton::clicked, this, [this, i] {
            readRows();
            m_action.variables.removeAt(i);
            rebuild();
        });
    }
    if (m_action.variables.isEmpty())
        m_values->addWidget(mutedLabel(core::L(QStringLiteral("actions.edit.noValues")), QStringLiteral("sm"), m_valuesCard));

    for (int i = 0; i < m_action.steps.size(); ++i) {
        const core::ActionStep &step = m_action.steps.at(i);
        auto *row = new QWidget(m_stepsCard);
        auto *rowLayout = new QVBoxLayout(row);
        rowLayout->setContentsMargins(0, themeSpace(QStringLiteral("sm")), 0, themeSpace(QStringLiteral("sm")));
        rowLayout->setSpacing(themeSpace(QStringLiteral("xs")));
        auto *top = new QHBoxLayout;
        auto *number = new QLabel(QString::number(i + 1), row);
        number->setFixedWidth(themeSpace(QStringLiteral("lg")));
        auto *git = new QLabel(QStringLiteral("git"), row);
        git->setFont(themeMonoFont(QStringLiteral("md")));
        auto *command = marked(new QLineEdit(step.command, row), "command");
        command->setFont(themeMonoFont(QStringLiteral("md")));
        command->setPlaceholderText(core::L(QStringLiteral("actions.edit.commandPlaceholder")));
        auto *up = new IconButton(QStringLiteral("chevron-up"), core::L(QStringLiteral("actions.edit.moveUp")), row);
        auto *down = new IconButton(QStringLiteral("chevron-down"), core::L(QStringLiteral("actions.edit.moveDown")), row);
        auto *remove = new IconButton(QStringLiteral("close"), core::L(QStringLiteral("actions.edit.removeStep")), row);
        up->setEnabled(i > 0);
        down->setEnabled(i + 1 < m_action.steps.size());
        top->addWidget(number);
        top->addWidget(git);
        top->addWidget(command, 1);
        top->addWidget(up);
        top->addWidget(down);
        top->addWidget(remove);
        rowLayout->addLayout(top);

        auto *how = new QHBoxLayout;
        how->addSpacing(themeSpace(QStringLiteral("lg")));
        how->addWidget(mutedLabel(core::L(QStringLiteral("actions.edit.forEach")), QStringLiteral("sm"), row));
        auto *forEach = marked(new QComboBox(row), "forEach");
        forEach->setEditable(true);
        QStringList choices = lists;
        for (int earlier = 0; earlier < i; ++earlier) {
            if (!m_action.steps.at(earlier).keepAs.isEmpty())
                choices.append(m_action.steps.at(earlier).keepAs);
        }
        choices.removeDuplicates();
        forEach->addItems(choices);
        forEach->setCurrentText(step.forEach);
        forEach->setMinimumWidth(130);
        how->addWidget(forEach);
        how->addWidget(mutedLabel(core::L(QStringLiteral("actions.edit.keepAs")), QStringLiteral("sm"), row));
        auto *keepAs = marked(new QLineEdit(step.keepAs, row), "keepAs");
        keepAs->setPlaceholderText(core::L(QStringLiteral("actions.edit.keepAsPlaceholder")));
        keepAs->setFixedWidth(120);
        how->addWidget(keepAs);
        auto *when = marked(new QComboBox(row), "when");
        when->addItem(core::L(QStringLiteral("actions.edit.whenAlways")), int(core::ActionStep::When::Always));
        when->addItem(core::L(QStringLiteral("actions.edit.whenWorked")), int(core::ActionStep::When::IfPreviousWorked));
        when->addItem(core::L(QStringLiteral("actions.edit.whenFailed")), int(core::ActionStep::When::IfPreviousFailed));
        when->setCurrentIndex(when->findData(int(step.when)));
        when->setEnabled(i > 0 || step.when != core::ActionStep::When::Always);
        how->addWidget(when);
        auto *keepGoing = marked(new Switch(core::L(QStringLiteral("actions.edit.keepGoing")), row), "keepGoing");
        keepGoing->setChecked(step.keepGoing);
        keepGoing->setToolTip(core::L(QStringLiteral("actions.edit.keepGoingHint")));
        how->addWidget(keepGoing);
        how->addStretch(1);
        rowLayout->addLayout(how);
        m_steps->addWidget(row);

        const auto changed = [this] {
            if (!m_rebuilding) {
                readRows();
                updateProblems();
            }
        };
        connect(command, &QLineEdit::textChanged, this, changed);
        connect(keepAs, &QLineEdit::textChanged, this, changed);
        connect(forEach, &QComboBox::currentTextChanged, this, changed);
        connect(when, &QComboBox::currentIndexChanged, this, changed);
        connect(keepGoing, &QAbstractButton::toggled, this, changed);
        connect(up, &QToolButton::clicked, this, [this, i] {
            readRows();
            m_action.steps.swapItemsAt(i, i - 1);
            rebuild();
        });
        connect(down, &QToolButton::clicked, this, [this, i] {
            readRows();
            m_action.steps.swapItemsAt(i, i + 1);
            rebuild();
        });
        connect(remove, &QToolButton::clicked, this, [this, i] {
            readRows();
            m_action.steps.removeAt(i);
            rebuild();
        });
    }
    m_rebuilding = false;
    updateProblems();
}

void ActionEditorDialog::readRows()
{
    m_action.name = m_name->text().trimmed();
    m_action.description = m_description->text().trimmed();
    QList<core::ActionVariable> variables;
    for (int i = 0; i < m_values->count(); ++i) {
        QWidget *row = m_values->itemAt(i)->widget();
        auto *name = row ? field<QLineEdit>(row, "name") : nullptr;
        if (!name)
            continue;
        core::ActionVariable variable;
        variable.name = name->text().trimmed();
        variable.kind = core::ActionVariable::Kind(field<QComboBox>(row, "kind")->currentData().toInt());
        variable.question = field<QLineEdit>(row, "question")->text().trimmed();
        variable.values = itemsOf(field<QLineEdit>(row, "items")->text());
        variable.defaultValue = field<QLineEdit>(row, "default")->text();
        variables.append(variable);
    }
    m_action.variables = variables;

    QList<core::ActionStep> steps;
    for (int i = 0; i < m_steps->count(); ++i) {
        QWidget *row = m_steps->itemAt(i)->widget();
        auto *command = row ? field<QLineEdit>(row, "command") : nullptr;
        if (!command)
            continue;
        core::ActionStep step;
        step.command = command->text().trimmed();
        if (step.command.startsWith(QLatin1StringView("git ")))
            step.command = step.command.mid(4).trimmed();
        step.forEach = field<QComboBox>(row, "forEach")->currentText().trimmed();
        step.keepAs = field<QLineEdit>(row, "keepAs")->text().trimmed();
        step.when = core::ActionStep::When(field<QComboBox>(row, "when")->currentData().toInt());
        step.keepGoing = field<Switch>(row, "keepGoing")->isChecked();
        steps.append(step);
    }
    m_action.steps = steps;
}

void ActionEditorDialog::updateProblems()
{
    if (m_rebuilding)
        return;
    core::Action checked = m_action;
    checked.name = m_name->text().trimmed();
    QStringList lines;
    for (const core::ActionProblem &problem : core::Actions::check(checked))
        lines.append(QStringLiteral("• ") + core::L(QStringLiteral("actions.problem.") + problem.key, problem.params));
    m_problems->setText(lines.join(QLatin1Char('\n')));
    m_problems->setVisible(!lines.isEmpty());
    m_save->setEnabled(lines.isEmpty());
}

} // namespace gitease::ui
