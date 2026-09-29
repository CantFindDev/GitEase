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

int AppSettings::panelLayoutPreset() const
{
    return m_settings.value(QStringLiteral("layout/preset"), 0).toInt();
}

QByteArray AppSettings::panelLayoutState() const
{
    return m_settings.value(QStringLiteral("layout/state")).toByteArray();
}

QByteArray AppSettings::studioSplitter() const
{
    return m_settings.value(QStringLiteral("studio/splitter")).toByteArray();
}

bool AppSettings::saveAndSync() const
{
    return m_settings.value(QStringLiteral("composer/saveAndSync"), false).toBool();
}

void AppSettings::setSaveAndSync(bool on)
{
    m_settings.setValue(QStringLiteral("composer/saveAndSync"), on);
}

bool AppSettings::railShowsPutAside() const
{
    return m_settings.value(QStringLiteral("rail/showPutAside"), true).toBool();
}

void AppSettings::setRailShowsPutAside(bool show)
{
    m_settings.setValue(QStringLiteral("rail/showPutAside"), show);
}

void AppSettings::setStudioSplitter(const QByteArray &state)
{
    m_settings.setValue(QStringLiteral("studio/splitter"), state);
}

void AppSettings::setPanelLayout(int preset, const QByteArray &state)
{
    m_settings.setValue(QStringLiteral("layout/preset"), preset);
    m_settings.setValue(QStringLiteral("layout/state"), state);
}

QStringList AppSettings::openProjects() const
{
    return m_settings.value(QStringLiteral("tabs/open")).toStringList();
}

void AppSettings::setOpenProjects(const QStringList &roots)
{
    m_settings.setValue(QStringLiteral("tabs/open"), roots);
}

int AppSettings::activeProject() const
{
    return m_settings.value(QStringLiteral("tabs/active"), 0).toInt();
}

void AppSettings::setActiveProject(int index)
{
    m_settings.setValue(QStringLiteral("tabs/active"), index);
}

bool AppSettings::advancedMode() const
{
    return m_settings.value(QStringLiteral("advanced/mode"), false).toBool();
}

void AppSettings::setAdvancedMode(bool advanced)
{
    m_settings.setValue(QStringLiteral("advanced/mode"), advanced);
}

bool AppSettings::destructiveActionsEnabled() const
{
    // Two conditions, not one: turning Advanced mode off has to take the dangerous actions with it.
    return advancedMode() && m_settings.value(QStringLiteral("advanced/destructive"), false).toBool();
}

void AppSettings::setDestructiveActionsEnabled(bool enabled)
{
    m_settings.setValue(QStringLiteral("advanced/destructive"), enabled);
}

bool AppSettings::gitWording() const
{
    return advancedMode() && m_settings.value(QStringLiteral("advanced/gitWording"), false).toBool();
}

void AppSettings::setGitWording(bool gitWords)
{
    m_settings.setValue(QStringLiteral("advanced/gitWording"), gitWords);
}

AnimationMode AppSettings::animationMode() const
{
    const QString mode = m_settings.value(QStringLiteral("appearance/animations")).toString();
    if (mode == QLatin1StringView("always"))
        return AnimationMode::Always;
    if (mode == QLatin1StringView("never"))
        return AnimationMode::Never;
    // The older switch only ever asked for less.
    if (mode.isEmpty() && m_settings.value(QStringLiteral("appearance/reduceAnimations"), false).toBool())
        return AnimationMode::Never;
    return AnimationMode::System;
}

void AppSettings::setAnimationMode(AnimationMode mode)
{
    m_settings.setValue(QStringLiteral("appearance/animations"),
                        mode == AnimationMode::Always  ? QStringLiteral("always")
                        : mode == AnimationMode::Never ? QStringLiteral("never")
                                                       : QStringLiteral("system"));
    m_settings.remove(QStringLiteral("appearance/reduceAnimations"));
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
