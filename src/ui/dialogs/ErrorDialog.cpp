#include "ui/dialogs/ErrorDialog.h"

#include <QApplication>
#include <QClipboard>
#include <QDialogButtonBox>
#include <QFontDatabase>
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
    setWindowTitle(error.title);

    auto *icon = new QLabel(this);
    const int iconSize = style()->pixelMetric(QStyle::PM_MessageBoxIconSize, nullptr, this);
    icon->setPixmap(style()->standardIcon(QStyle::SP_MessageBoxWarning).pixmap(iconSize));
    icon->setAlignment(Qt::AlignTop);

    auto *title = new QLabel(error.title, this);
    QFont titleFont = title->font();
    titleFont.setBold(true);
    titleFont.setPointSizeF(titleFont.pointSizeF() * 1.15);
    title->setFont(titleFont);

    auto *message = new QLabel(error.message, this);
    message->setWordWrap(true);
    auto *suggestion = new QLabel(error.suggestion, this);
    suggestion->setWordWrap(true);

    auto *text = new QVBoxLayout;
    text->addWidget(title);
    text->addWidget(message);
    text->addWidget(suggestion);

    auto *header = new QHBoxLayout;
    header->addWidget(icon);
    header->addLayout(text, 1);

    auto *details = new QPlainTextEdit(error.details, this);
    details->setReadOnly(true);
    details->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    details->setMinimumHeight(140);
    details->setVisible(false);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok, this);
    auto *toggleDetails = buttons->addButton(tr("Show details"), QDialogButtonBox::ActionRole);
    auto *copyDetails = buttons->addButton(tr("Copy details"), QDialogButtonBox::ActionRole);
    toggleDetails->setVisible(!error.details.isEmpty());
    copyDetails->setVisible(false);

    connect(toggleDetails, &QPushButton::clicked, this, [=, this] {
        const bool expand = !details->isVisible();
        details->setVisible(expand);
        copyDetails->setVisible(expand);
        toggleDetails->setText(expand ? tr("Hide details") : tr("Show details"));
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

void ErrorDialog::showError(const core::UserFacingError &error, QWidget *parent)
{
    ErrorDialog dialog(error, parent);
    dialog.exec();
}

} // namespace gitease::ui
