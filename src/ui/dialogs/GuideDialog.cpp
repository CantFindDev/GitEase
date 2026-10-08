#include "ui/dialogs/GuideDialog.h"

#include "core/i18n/Localization.h"
#include "ui/theme/Theme.h"
#include "ui/views/ManualView.h"

#include <QDialogButtonBox>
#include <QVBoxLayout>

namespace gitease::ui {

GuideDialog::GuideDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(core::L(QStringLiteral("welcome.guide")));
    setMinimumSize(980, 680);

    // The same documentation as Help, before any project is open.
    auto *guide = new ManualView(this);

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
