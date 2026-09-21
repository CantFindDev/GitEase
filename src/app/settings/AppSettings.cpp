#include "app/settings/AppSettings.h"

#include <QSettings>

namespace gitease::app {
namespace {

const QString kThemeKey = QStringLiteral("appearance/theme");
const QString kGitHubLoginKey = QStringLiteral("github/login");
const QString kProjectsFolderKey = QStringLiteral("projects/folder");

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

QString AppSettings::gitHubLogin() const
{
    return m_settings.value(kGitHubLoginKey).toString();
}

void AppSettings::setGitHubLogin(const QString &login)
{
    if (login.isEmpty())
        m_settings.remove(kGitHubLoginKey);
    else
        m_settings.setValue(kGitHubLoginKey, login);
}

QString AppSettings::projectsFolder() const
{
    return m_settings.value(kProjectsFolderKey).toString();
}

void AppSettings::setProjectsFolder(const QString &folder)
{
    m_settings.setValue(kProjectsFolderKey, folder);
}

bool AppSettings::reduceAnimations() const
{
    return m_settings.value(QStringLiteral("appearance/reduceAnimations"), false).toBool();
}

void AppSettings::setReduceAnimations(bool reduce)
{
    m_settings.setValue(QStringLiteral("appearance/reduceAnimations"), reduce);
}

bool AppSettings::showsRendered(const QString &fileType, bool byDefault) const
{
    return m_settings.value(QStringLiteral("preview/rendered/") + fileType, byDefault).toBool();
}

void AppSettings::setShowsRendered(const QString &fileType, bool rendered)
{
    m_settings.setValue(QStringLiteral("preview/rendered/") + fileType, rendered);
}

} // namespace gitease::app
