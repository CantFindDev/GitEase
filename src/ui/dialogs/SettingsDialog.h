#pragma once

#include "app/settings/AppSettings.h"

#include <QDialog>

namespace gitease::ui {

// Preferences. Changes apply immediately (the platform convention on macOS, harmless elsewhere).
class SettingsDialog final : public QDialog {
    Q_OBJECT
public:
    SettingsDialog(app::ThemeMode currentTheme, bool reduceAnimations, QWidget *parent = nullptr);

signals:
    void themeModeChanged(gitease::app::ThemeMode mode);
    void reduceAnimationsChanged(bool reduce);
};

} // namespace gitease::ui
