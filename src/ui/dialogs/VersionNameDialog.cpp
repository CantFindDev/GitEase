#include "ui/dialogs/VersionNameDialog.h"
#include "core/i18n/Localization.h"

#include "core/model/VersionNames.h"
#include "ui/tutorial/TourAnchor.h"

#include <QDialogButtonBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

namespace gitease::ui {

VersionNameDialog::VersionNameDialog(const QString &title, const QString &message, const QString &suggestion,
                                     const QString &acceptText, QWidget *parent)
    : QDialog(parent)
    , m_name(new QLineEdit(suggestion, this))
    , m_preview(new QLabel(this))
    , m_buttons(new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this))
{
    setWindowTitle(title);
    auto *intro = new QLabel(message, this);
    intro->setWordWrap(true);
    m_preview->setForegroundRole(QPalette::PlaceholderText);
    m_name->selectAll();
    m_buttons->button(QDialogButtonBox::Ok)->setText(acceptText);

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(intro);
    layout->addWidget(m_name);
    layout->addWidget(m_preview);
    layout->addWidget(m_buttons);
    setMinimumWidth(420);

    // For the tutorial a name counts once it is the person's own, not the suggestion it starts with.
    markTourAnchor(m_name, QStringLiteral("dialog.name"));
    markTourAnchor(m_buttons->button(QDialogButtonBox::Ok), QStringLiteral("dialog.ok"));
    setTourValue(m_name, {});
    connect(m_name, &QLineEdit::textChanged, this, [this, suggestion](const QString &typed) {
        setTourValue(m_name, typed.trimmed() == suggestion ? QString() : typed.trimmed());
    });
    connect(m_name, &QLineEdit::textChanged, this, &VersionNameDialog::updatePreview);
    connect(m_buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(m_buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    updatePreview();
}

QString VersionNameDialog::name() const
{
    return m_name->text();
}

QString VersionNameDialog::ask(QWidget *parent, const QString &title, const QString &message,
                               const QString &suggestion, const QString &acceptText)
{
    VersionNameDialog dialog(title, message, suggestion, acceptText, parent);
    return dialog.exec() == QDialog::Accepted ? dialog.name() : QString();
}

void VersionNameDialog::updatePreview()
{
    const QString typed = m_name->text().trimmed();
    const QString clean = core::VersionNames::fromUserText(typed);
    m_buttons->button(QDialogButtonBox::Ok)->setEnabled(!clean.isEmpty());
    m_preview->setText(clean.isEmpty() || clean == typed ? QString() : core::L(QStringLiteral("versionName.calledName"), {{QStringLiteral("name"), clean}}));
}

} // namespace gitease::ui
