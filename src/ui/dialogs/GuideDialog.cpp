#include "ui/dialogs/GuideDialog.h"

#include "core/i18n/Localization.h"
#include "ui/theme/Theme.h"

#include <QDialogButtonBox>
#include <QTextBrowser>
#include <QVBoxLayout>

namespace gitease::ui {

GuideDialog::GuideDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(core::L(QStringLiteral("welcome.guide")));
    setMinimumSize(720, 620);

    auto *guide = new QTextBrowser(this);
    guide->setOpenExternalLinks(true);
    guide->setHtml(core::L(QStringLiteral("help.guide")));
    guide->setFrameShape(QFrame::NoFrame);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto *layout = new QVBoxLayout(this);
    const int pad = themeSpace(QStringLiteral("lg"));
    layout->setContentsMargins(pad, pad, pad, pad);
    layout->setSpacing(themeSpace(QStringLiteral("sm")));
    layout->addWidget(guide, 1);
    layout->addWidget(buttons);
}

} // namespace gitease::ui
