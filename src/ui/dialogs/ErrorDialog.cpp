#include "ui/dialogs/ErrorDialog.h"
#include "core/i18n/Localization.h"

#include "ui/views/ErrorLibraryView.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Theme.h"

#include <QApplication>
#include <QClipboard>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QStyle>
#include <QVBoxLayout>

namespace gitease::ui {

ErrorDialog::ErrorDialog(const core::UserFacingError &error, QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(error.title());

    // How loud this is decides both the picture and its colour, so severity is never carried by
    // colour alone (docs/07).
    QString iconName = QStringLiteral("error");
    QString iconColor = QStringLiteral("color.problem");
    switch (error.severity) {
    case core::UserFacingError::Severity::Info:
        iconName = QStringLiteral("info");
        iconColor = QStringLiteral("color.notice.info");
        break;
    case core::UserFacingError::Severity::Warning:
        iconName = QStringLiteral("warning");
        iconColor = QStringLiteral("color.notice.warning");
        break;
    case core::UserFacingError::Severity::Error:
        break;
    case core::UserFacingError::Severity::Blocking:
        iconName = QStringLiteral("blocked");
        iconColor = QStringLiteral("color.notice.warning");
        break;
    }
    auto *icon = new QLabel(this);
    const int iconSize = style()->pixelMetric(QStyle::PM_MessageBoxIconSize, nullptr, this);
    icon->setPixmap(themeIconPixmap(iconName, iconSize, iconColor));
    icon->setAlignment(Qt::AlignTop);

    auto *title = new QLabel(error.title(), this);
    QFont titleFont = themeFont(QStringLiteral("title"));
    titleFont.setBold(true);
    title->setFont(titleFont);

    auto *message = new QLabel(error.message(), this);
    message->setWordWrap(true);
    auto *suggestion = new QLabel(error.suggestion(), this);
    suggestion->setWordWrap(true);

    auto *text = new QVBoxLayout;
    text->addWidget(title);
    text->addWidget(message);
    text->addWidget(suggestion);
    if (!error.code.isEmpty()) {
        auto *code = new QLabel(core::L(QStringLiteral("errorDialog.errorCodeCode"), {{QStringLiteral("code"), error.code}}), this);
        code->setTextInteractionFlags(Qt::TextSelectableByMouse);
        code->setForegroundRole(QPalette::PlaceholderText);
        text->addWidget(code);
    }

    auto *header = new QHBoxLayout;
    header->addWidget(icon);
    header->addLayout(text, 1);

    auto *details = new QPlainTextEdit(error.details, this);
    details->setReadOnly(true);
    details->setFont(themeMonoFont(QStringLiteral("sm")));
    details->setMinimumHeight(140);
    details->setVisible(false);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok, this);
    auto *toggleDetails = buttons->addButton(core::L(QStringLiteral("errorDialog.showDetails")), QDialogButtonBox::ActionRole);
    auto *copyDetails = buttons->addButton(core::L(QStringLiteral("errorDialog.copyDetails")), QDialogButtonBox::ActionRole);
    toggleDetails->setVisible(!error.details.isEmpty());
    copyDetails->setVisible(false);
    if (!error.code.isEmpty()) {
        auto *explain = buttons->addButton(core::L(QStringLiteral("errorDialog.whatDoesMeanQuestion")), QDialogButtonBox::HelpRole);
        connect(explain, &QPushButton::clicked, this, [this, code = error.code] { showErrorLibrary(code, this); });
    }

    connect(toggleDetails, &QPushButton::clicked, this, [=, this] {
        const bool expand = !details->isVisible();
        details->setVisible(expand);
        copyDetails->setVisible(expand);
        toggleDetails->setText(expand ? core::L(QStringLiteral("errorDialog.hideDetails")) : core::L(QStringLiteral("errorDialog.showDetails")));
        adjustSize();
    });
    connect(copyDetails, &QPushButton::clicked, this,
            [details] { QApplication::clipboard()->setText(details->toPlainText()); });
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);

    auto *layout = new QVBoxLayout(this);
    layout->addLayout(header);
    layout->addWidget(details, 1);
    layout->addWidget(buttons);
    setMinimumWidth(460);
}

void ErrorDialog::showErrorLibrary(const QString &query, QWidget *parent)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(core::L(QStringLiteral("errorDialog.errorExplanations")));
    auto *library = new ErrorLibraryView(&dialog);
    library->search(query);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    auto *layout = new QVBoxLayout(&dialog);
    layout->addWidget(library, 1);
    layout->addWidget(buttons);
    dialog.resize(900, 560);
    dialog.exec();
}

void ErrorDialog::showError(const core::UserFacingError &error, QWidget *parent)
{
    ErrorDialog dialog(error, parent);
    dialog.exec();
}

} // namespace gitease::ui
