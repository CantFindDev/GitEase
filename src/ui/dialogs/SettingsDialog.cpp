#include "ui/dialogs/SettingsDialog.h"

#include "app/settings/AppSettings.h"
#include "core/i18n/Localization.h"

#include <QCheckBox>
#include <QGroupBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QVBoxLayout>

namespace gitease::ui {

SettingsDialog::SettingsDialog(app::AppSettings &settings, QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(core::L(QStringLiteral("settings.settings")));

    auto *theme = new QComboBox(this);
    theme->addItem(core::L(QStringLiteral("settings.dark")), int(app::ThemeMode::Dark));
    theme->addItem(core::L(QStringLiteral("settings.light")), int(app::ThemeMode::Light));
    theme->addItem(core::L(QStringLiteral("settings.sameMyComputer")), int(app::ThemeMode::System));
    theme->setCurrentIndex(theme->findData(int(settings.themeMode())));
    connect(theme, &QComboBox::currentIndexChanged, this, [this, theme] {
        emit themeModeChanged(app::ThemeMode(theme->currentData().toInt()));
    });

    auto *motion = new QComboBox(this);
    motion->addItem(core::L(QStringLiteral("settings.animationsSystem")), int(app::AnimationMode::System));
    motion->addItem(core::L(QStringLiteral("settings.animationsAlways")), int(app::AnimationMode::Always));
    motion->addItem(core::L(QStringLiteral("settings.animationsNever")), int(app::AnimationMode::Never));
    motion->setToolTip(core::L(QStringLiteral("settings.animationsHint")));
    motion->setAccessibleName(core::L(QStringLiteral("settings.animations")));
    motion->setCurrentIndex(motion->findData(int(settings.animationMode())));
    connect(motion, &QComboBox::currentIndexChanged, this, [this, motion] {
        emit animationModeChanged(app::AnimationMode(motion->currentData().toInt()));
    });

    auto *form = new QFormLayout;
    form->addRow(core::L(QStringLiteral("settings.appearance")), theme);
    form->addRow(core::L(QStringLiteral("settings.animations")), motion);

    // ---- Advanced (docs/01) ----
    // Two switches that do different things: one changes what you can see, the other what you can
    // do. They are deliberately separate, and the second is off until somebody asks for it.
    auto *advanced = new QCheckBox(core::L(QStringLiteral("settings.advancedMode")), this);
    advanced->setToolTip(core::L(QStringLiteral("settings.advancedModeHint")));
    advanced->setChecked(settings.advancedMode());

    auto *advancedBox = new QGroupBox(core::L(QStringLiteral("settings.advanced")), this);
    auto *destructive = new QCheckBox(core::L(QStringLiteral("settings.destructiveActions")), advancedBox);
    destructive->setToolTip(core::L(QStringLiteral("settings.destructiveActionsHint")));
    destructive->setChecked(settings.destructiveActionsEnabled());

    auto *wording = new QComboBox(advancedBox);
    wording->addItem(core::L(QStringLiteral("settings.giteaseWords")), false);
    wording->addItem(core::L(QStringLiteral("settings.gitWords")), true);
    wording->setCurrentIndex(settings.gitWording() ? 1 : 0);
    wording->setToolTip(core::L(QStringLiteral("settings.wordingHint")));

    auto *advancedForm = new QFormLayout(advancedBox);
    advancedForm->addRow(QString(), destructive);
    advancedForm->addRow(core::L(QStringLiteral("settings.wording")), wording);
    advancedBox->setVisible(settings.advancedMode());

    connect(advanced, &QCheckBox::toggled, this, [this, advancedBox, &settings](bool on) {
        settings.setAdvancedMode(on);
        advancedBox->setVisible(on);
        emit advancedModeChanged(on);
        // Turning Advanced mode off takes the Git wording with it, so the window re-reads either way.
        emit wordingChanged();
    });
    connect(destructive, &QCheckBox::toggled, this, [this, &settings](bool on) {
        settings.setDestructiveActionsEnabled(on);
        emit advancedModeChanged(settings.advancedMode());
    });
    connect(wording, &QComboBox::currentIndexChanged, this, [this, wording, &settings] {
        settings.setGitWording(wording->currentData().toBool());
        emit wordingChanged();
    });

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto *layout = new QVBoxLayout(this);
    layout->addLayout(form);
    layout->addWidget(advanced);
    layout->addWidget(advancedBox);
    layout->addStretch();
    layout->addWidget(buttons);
    setMinimumWidth(420);
}

} // namespace gitease::ui
