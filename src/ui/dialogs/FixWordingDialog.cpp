#include "ui/dialogs/FixWordingDialog.h"
#include "ui/TagLook.h"

#include "core/i18n/Localization.h"
#include "ui/theme/Theme.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QVBoxLayout>

namespace gitease::ui {
namespace {

/// `description` without a trailing "BREAKING CHANGE:" paragraph, which composing adds again.
QString withoutBreakingFooter(const QString &description)
{
    const qsizetype footer = description.lastIndexOf(QStringLiteral("BREAKING CHANGE:"));
    if (footer < 0 || (footer > 0 && description.at(footer - 1) != QLatin1Char('\n')))
        return description;
    return description.left(footer).trimmed();
}

} // namespace

FixWordingDialog::FixWordingDialog(const core::Snapshot &snapshot, QWidget *parent)
    : QDialog(parent)
    , m_original(core::SnapshotTags::parse(snapshot.subject))
    , m_tag(new QComboBox(this))
    , m_title(new QLineEdit(this))
    , m_description(new QPlainTextEdit(this))
{
    setWindowTitle(core::L(QStringLiteral("fixWording.windowTitle")));
    auto *intro = new QLabel(core::L(QStringLiteral("fixWording.intro")), this);
    intro->setWordWrap(true);

    m_tag->addItem(core::L(QStringLiteral("composer.noTag")), QString());
    for (const core::SnapshotTag &tag : core::SnapshotTags::all())
        m_tag->addItem(TagLook::name(tag), tag.id);
    m_tag->setCurrentIndex(std::max(0, m_tag->findData(m_original.tag)));

    m_title->setText(m_original.title);
    const QString body = snapshot.description.section(QLatin1Char('\n'), 1).trimmed();
    m_description->setPlainText(m_original.breaking ? withoutBreakingFooter(body) : body);
    m_description->setPlaceholderText(core::L(QStringLiteral("composer.descriptionPlaceholder")));
    m_description->setTabChangesFocus(true);

    auto *form = new QFormLayout;
    form->addRow(core::L(QStringLiteral("composer.tagName")), m_tag);
    form->addRow(core::L(QStringLiteral("fixWording.title")), m_title);
    form->addRow(core::L(QStringLiteral("fixWording.description")), m_description);

    auto *buttons = new QDialogButtonBox(this);
    m_confirm = buttons->addButton(core::L(QStringLiteral("fixWording.confirm")), QDialogButtonBox::AcceptRole);
    buttons->addButton(core::L(QStringLiteral("fixWording.cancel")), QDialogButtonBox::RejectRole);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(m_title, &QLineEdit::textChanged, this, [this] { m_confirm->setEnabled(!m_title->text().trimmed().isEmpty()); });

    auto *layout = new QVBoxLayout(this);
    layout->setSpacing(themeSpace(QStringLiteral("md")));
    layout->addWidget(intro);
    layout->addLayout(form);
    layout->addWidget(buttons);
    setMinimumWidth(520);
    m_title->setFocus();
    m_title->selectAll();
}

QString FixWordingDialog::message() const
{
    core::TaggedTitle tagged = m_original;
    tagged.tag = m_tag->currentData().toString();
    tagged.title = m_title->text();
    return core::SnapshotTags::compose(tagged, m_description->toPlainText());
}

} // namespace gitease::ui
