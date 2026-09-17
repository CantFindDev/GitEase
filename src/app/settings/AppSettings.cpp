#include "app/settings/AppSettings.h"

#include <QSettings>

namespace gitease::app {
namespace {

const QString kThemeKey = QStringLiteral("appearance/theme");

} // namespace

AppSettings::AppSettings(QSettings &settings)
    : m_settings(settings)
{
}

ThemeMode AppSettings::themeMode() const
{
    const QString value = m_settings.value(kThemeKey).toString();
    if (value == QLatin1StringView("system"))
        return ThemeMode::System;
    if (value == QLatin1StringView("light"))
        return ThemeMode::Light;
    return ThemeMode::Dark;
}

void AppSettings::setThemeMode(ThemeMode mode)
{
    switch (mode) {
    case ThemeMode::System:
        m_settings.setValue(kThemeKey, QStringLiteral("system"));
        break;
    case ThemeMode::Light:
        m_settings.setValue(kThemeKey, QStringLiteral("light"));
        break;
    case ThemeMode::Dark:
        m_settings.setValue(kThemeKey, QStringLiteral("dark"));
        break;
    }
}

} // namespace gitease::app
