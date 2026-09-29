#pragma once

#include "app/settings/AppSettings.h"

#include <QDialog>

namespace gitease::ui {

// Preferences. Changes apply immediately (the platform convention on macOS, harmless elsewhere).
class SettingsDialog final : public QDialog {
    Q_OBJECT
public:
    explicit SettingsDialog(app::AppSettings &settings, QWidget *parent = nullptr);

signals:
    void themeModeChanged(gitease::app::ThemeMode mode);
    void animationModeChanged(app::AnimationMode mode);
    // Advanced mode changed what is on screen, so the window rebuilds the parts that differ.
    void advancedModeChanged(bool advanced);
    // The wording set changed; every sentence has to be read again.
    void wordingChanged();
};

} // namespace gitease::ui
