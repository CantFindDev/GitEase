#include "ui/dialogs/SettingsDialog.h"
#include "core/i18n/Localization.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QVBoxLayout>

namespace gitease::ui {

SettingsDialog::SettingsDialog(app::ThemeMode currentTheme, bool reduceAnimations, QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(core::L(QStringLiteral("settings.settings")));

    auto *theme = new QComboBox(this);
    theme->addItem(core::L(QStringLiteral("settings.dark")), int(app::ThemeMode::Dark));
    theme->addItem(core::L(QStringLiteral("settings.light")), int(app::ThemeMode::Light));
    theme->addItem(core::L(QStringLiteral("settings.sameMyComputer")), int(app::ThemeMode::System));
    theme->setCurrentIndex(theme->findData(int(currentTheme)));
    connect(theme, &QComboBox::currentIndexChanged, this, [this, theme] {
        emit themeModeChanged(app::ThemeMode(theme->currentData().toInt()));
    });

    auto *motion = new QCheckBox(core::L(QStringLiteral("settings.reduceAnimations")), this);
    motion->setToolTip(core::L(QStringLiteral("settings.reduceAnimationsHint")));
    motion->setChecked(reduceAnimations);
    connect(motion, &QCheckBox::toggled, this, &SettingsDialog::reduceAnimationsChanged);

    auto *form = new QFormLayout;
    form->addRow(core::L(QStringLiteral("settings.appearance")), theme);
    form->addRow(QString(), motion);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto *layout = new QVBoxLayout(this);
    layout->addLayout(form);
    layout->addStretch();
    layout->addWidget(buttons);
    setMinimumWidth(360);
}

} // namespace gitease::ui
