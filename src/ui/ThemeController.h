#pragma once

#include "app/settings/AppSettings.h"

#include <QObject>
#include <QString>

namespace gitease::ui {

// Applies the Light/Dark/System choice. Uses the native style's own dark mode where the OS
// supports it (Qt 6.8 color scheme override) and falls back to Fusion with a matching palette.
class ThemeController final : public QObject {
    Q_OBJECT
public:
    ThemeController(const QString &preferredStyle, QObject *parent = nullptr);

    void apply(app::ThemeMode mode);
    app::ThemeMode mode() const { return m_mode; }

private:
    void useNativeStyle();
    void useFusionFallback(bool dark);

    QString m_nativeStyleName;
    app::ThemeMode m_mode = app::ThemeMode::System;
    bool m_usingFallback = false;
};

} // namespace gitease::ui
