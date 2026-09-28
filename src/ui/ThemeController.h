#pragma once

#include "app/settings/AppSettings.h"

#include <QObject>
#include <QString>

namespace gitease::ui {

// Applies the Light/Dark/System choice. GitEase draws with Fusion on every platform, coloured by a
// palette built from the theme's tokens, so it looks the same on Windows, macOS and Linux.
class ThemeController final : public QObject {
    Q_OBJECT
public:
    ThemeController(const QString &preferredStyle, QObject *parent = nullptr);

    void apply(app::ThemeMode mode);
    app::ThemeMode mode() const { return m_mode; }

private:
    // Pushes the current theme into the application: palette, scrollbars and body font.
    void applyTokens();

    // Registers the fonts shipped in resources/fonts/ so the theme can name them, and remembers how
    // big the operating system's own UI font is, which is what makes "make text bigger" work.
    void installFonts();

    QString m_nativeStyleName;
    app::ThemeMode m_mode = app::ThemeMode::System;
};

} // namespace gitease::ui
