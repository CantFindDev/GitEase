#include "app/settings/AppSettings.h"

#include <QLocale>
#include <QSettings>

#include <algorithm>

namespace gitease::app {
namespace {

const QString kThemeKey = QStringLiteral("appearance/theme");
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

QString AppSettings::customTheme() const
{
    return m_settings.value(QStringLiteral("appearance/customTheme")).toString();
}

void AppSettings::setCustomTheme(const QString &id)
{
    if (id.isEmpty())
        m_settings.remove(QStringLiteral("appearance/customTheme"));
    else
        m_settings.setValue(QStringLiteral("appearance/customTheme"), id);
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
    return accountLogin(QStringLiteral("github"));
}

void AppSettings::setGitHubLogin(const QString &login)
{
    setAccountLogin(QStringLiteral("github"), login);
}

QString AppSettings::gitHubLastLogin() const
{
    return accountLastLogin(QStringLiteral("github"));
}

void AppSettings::setGitHubLastLogin(const QString &login)
{
    setAccountLastLogin(QStringLiteral("github"), login);
}

QString AppSettings::accountLogin(const QString &prefix) const
{
    return m_settings.value(scoped(prefix + QStringLiteral("/login"))).toString();
}

void AppSettings::setAccountLogin(const QString &prefix, const QString &login)
{
    if (login.isEmpty())
        m_settings.remove(scoped(prefix + QStringLiteral("/login")));
    else
        m_settings.setValue(scoped(prefix + QStringLiteral("/login")), login);
}

QString AppSettings::accountLastLogin(const QString &prefix) const
{
    return m_settings.value(scoped(prefix + QStringLiteral("/lastLogin"))).toString();
}

void AppSettings::setAccountLastLogin(const QString &prefix, const QString &login)
{
    if (login.isEmpty())
        m_settings.remove(scoped(prefix + QStringLiteral("/lastLogin")));
    else
        m_settings.setValue(scoped(prefix + QStringLiteral("/lastLogin")), login);
}

QStringList AppSettings::serverEntries() const
{
    return m_settings.value(scoped(QStringLiteral("gitlab/servers"))).toStringList();
}

void AppSettings::setServerEntries(const QStringList &entries)
{
    if (entries.isEmpty())
        m_settings.remove(scoped(QStringLiteral("gitlab/servers")));
    else
        m_settings.setValue(scoped(QStringLiteral("gitlab/servers")), entries);
}

void AppSettings::setProfileScope(const QString &scope)
{
    m_scope = scope;
}

QString AppSettings::scoped(const QString &key) const
{
    return m_scope + key;
}

QString AppSettings::projectsFolder() const
{
    return m_settings.value(kProjectsFolderKey).toString();
}

void AppSettings::setProjectsFolder(const QString &folder)
{
    m_settings.setValue(kProjectsFolderKey, folder);
}

QByteArray AppSettings::inspectorSplit() const
{
    return m_settings.value(QStringLiteral("studio/inspectorSplit")).toByteArray();
}

void AppSettings::setInspectorSplit(const QByteArray &state)
{
    m_settings.setValue(QStringLiteral("studio/inspectorSplit"), state);
}

QString AppSettings::regionArrangement(const QString &screen) const
{
    return m_settings.value(QStringLiteral("layout/v2/") + screen).toString();
}

void AppSettings::setRegionArrangement(const QString &screen, const QString &arrangement)
{
    m_settings.setValue(QStringLiteral("layout/v2/") + screen, arrangement);
}

void AppSettings::forgetRegionArrangements()
{
    m_settings.remove(QStringLiteral("layout/v2"));
}

void AppSettings::forgetOldPanelLayout()
{
    m_settings.remove(QStringLiteral("layout/preset"));
    m_settings.remove(QStringLiteral("layout/state"));
}

QByteArray AppSettings::studioSplitter() const
{
    return m_settings.value(QStringLiteral("studio/splitter")).toByteArray();
}

bool AppSettings::railHidden() const
{
    return m_settings.value(QStringLiteral("studio/railHidden"), false).toBool();
}

void AppSettings::setRailHidden(bool hidden)
{
    m_settings.setValue(QStringLiteral("studio/railHidden"), hidden);
}

bool AppSettings::railSectionsFolded() const
{
    return m_settings.value(QStringLiteral("studio/railSectionsFolded"), false).toBool();
}

void AppSettings::setRailSectionsFolded(bool folded)
{
    m_settings.setValue(QStringLiteral("studio/railSectionsFolded"), folded);
}

bool AppSettings::railOnRight() const
{
    return m_settings.value(QStringLiteral("studio/railRight"), false).toBool();
}

void AppSettings::setRailOnRight(bool onRight)
{
    m_settings.setValue(QStringLiteral("studio/railRight"), onRight);
}

bool AppSettings::viewerPinned() const
{
    return m_settings.value(QStringLiteral("studio/viewerPinned"), false).toBool();
}

void AppSettings::setViewerPinned(bool pinned)
{
    m_settings.setValue(QStringLiteral("studio/viewerPinned"), pinned);
}

QString AppSettings::imageBackdrop() const
{
    return m_settings.value(QStringLiteral("studio/imageBackdrop")).toString();
}

void AppSettings::setImageBackdrop(const QString &name)
{
    m_settings.setValue(QStringLiteral("studio/imageBackdrop"), name);
}

QByteArray AppSettings::centralTagLists() const
{
    return m_settings.value(QStringLiteral("tags/central")).toByteArray();
}

void AppSettings::setCentralTagLists(const QByteArray &json)
{
    m_settings.setValue(QStringLiteral("tags/central"), json);
}

int AppSettings::detailsPanelWidth() const
{
    return m_settings.value(QStringLiteral("studio/detailsPanelWidth"), 0).toInt();
}

void AppSettings::setDetailsPanelWidth(int width)
{
    m_settings.setValue(QStringLiteral("studio/detailsPanelWidth"), width);
}

double AppSettings::viewerFloatShare() const
{
    return m_settings.value(QStringLiteral("studio/viewerFloatShare"), 0.5).toDouble();
}

void AppSettings::setViewerFloatShare(double share)
{
    m_settings.setValue(QStringLiteral("studio/viewerFloatShare"), share);
}

QString AppSettings::pictureSource() const
{
    const QString source = m_settings.value(scoped(QStringLiteral("profile/picture")), QStringLiteral("github")).toString();
    // "custom", "none" or a connection: "github", "gitlab/<host>".
    return source.isEmpty() ? QStringLiteral("github") : source;
}

void AppSettings::setPictureSource(const QString &source)
{
    m_settings.setValue(scoped(QStringLiteral("profile/picture")), source);
}

int AppSettings::backupKeepCount() const
{
    return std::clamp(m_settings.value(QStringLiteral("backups/keep"), 5).toInt(), 1, 50);
}

void AppSettings::setBackupKeepCount(int count)
{
    m_settings.setValue(QStringLiteral("backups/keep"), std::clamp(count, 1, 50));
}

qint64 AppSettings::backupMaxBytes() const
{
    return std::max<qint64>(0, m_settings.value(QStringLiteral("backups/maxBytes"), qint64(2) * 1024 * 1024 * 1024).toLongLong());
}

void AppSettings::setBackupMaxBytes(qint64 bytes)
{
    m_settings.setValue(QStringLiteral("backups/maxBytes"), std::max<qint64>(0, bytes));
}

bool AppSettings::downloadAhead() const
{
    return m_settings.value(QStringLiteral("bigFiles/downloadAhead"), true).toBool();
}

void AppSettings::setDownloadAhead(bool on)
{
    m_settings.setValue(QStringLiteral("bigFiles/downloadAhead"), on);
}

bool AppSettings::downloadAheadOnMetered() const
{
    return m_settings.value(QStringLiteral("bigFiles/downloadAheadOnMetered"), false).toBool();
}

void AppSettings::setDownloadAheadOnMetered(bool on)
{
    m_settings.setValue(QStringLiteral("bigFiles/downloadAheadOnMetered"), on);
}

qint64 AppSettings::downloadAheadMaxFileBytes() const
{
    return std::max<qint64>(0, m_settings.value(QStringLiteral("bigFiles/downloadAheadMaxFileBytes"),
                                                qint64(2) * 1024 * 1024 * 1024).toLongLong());
}

void AppSettings::setDownloadAheadMaxFileBytes(qint64 bytes)
{
    m_settings.setValue(QStringLiteral("bigFiles/downloadAheadMaxFileBytes"), std::max<qint64>(0, bytes));
}

bool AppSettings::clearOldBigFiles() const
{
    return m_settings.value(QStringLiteral("bigFiles/clearOld"), true).toBool();
}

void AppSettings::setClearOldBigFiles(bool on)
{
    m_settings.setValue(QStringLiteral("bigFiles/clearOld"), on);
}

int AppSettings::bigFileKeepDays() const
{
    return std::clamp(m_settings.value(QStringLiteral("bigFiles/keepDays"), 14).toInt(), 1, 365);
}

void AppSettings::setBigFileKeepDays(int days)
{
    m_settings.setValue(QStringLiteral("bigFiles/keepDays"), std::clamp(days, 1, 365));
}

bool AppSettings::saveAndSync() const
{
    return m_settings.value(QStringLiteral("composer/saveAndSync"), false).toBool();
}

void AppSettings::setSaveAndSync(bool on)
{
    m_settings.setValue(QStringLiteral("composer/saveAndSync"), on);
}

bool AppSettings::askBeforeLineUpUpload() const
{
    return m_settings.value(QStringLiteral("backups/askBeforeLineUpUpload"), true).toBool();
}

void AppSettings::setAskBeforeLineUpUpload(bool ask)
{
    m_settings.setValue(QStringLiteral("backups/askBeforeLineUpUpload"), ask);
}

int AppSettings::composerDescriptionHeight() const
{
    return std::max(0, m_settings.value(QStringLiteral("composer/descriptionHeight"), 0).toInt());
}

void AppSettings::setComposerDescriptionHeight(int height)
{
    m_settings.setValue(QStringLiteral("composer/descriptionHeight"), std::max(0, height));
}

bool AppSettings::showLeftOut() const
{
    return m_settings.value(QStringLiteral("changes/showLeftOut"), false).toBool();
}

bool AppSettings::filesAsPictures() const
{
    return m_settings.value(QStringLiteral("studio/filesAsPictures"), false).toBool();
}

void AppSettings::setFilesAsPictures(bool pictures)
{
    m_settings.setValue(QStringLiteral("studio/filesAsPictures"), pictures);
}

int AppSettings::fileTileSide() const
{
    return m_settings.value(QStringLiteral("studio/fileTileSide"), 128).toInt();
}

void AppSettings::setFileTileSide(int side)
{
    m_settings.setValue(QStringLiteral("studio/fileTileSide"), side);
}

int AppSettings::fileGrouping() const
{
    return m_settings.value(QStringLiteral("studio/fileGrouping"), 0).toInt();
}

void AppSettings::setFileGrouping(int grouping)
{
    m_settings.setValue(QStringLiteral("studio/fileGrouping"), grouping);
}

void AppSettings::setShowLeftOut(bool shown)
{
    m_settings.setValue(QStringLiteral("changes/showLeftOut"), shown);
}

void AppSettings::setStudioSplitter(const QByteArray &state)
{
    m_settings.setValue(QStringLiteral("studio/splitter"), state);
}

QList<WindowState> AppSettings::openWindows() const
{
    QList<WindowState> windows;
    const int count = m_settings.beginReadArray(scoped(QStringLiteral("windows")));
    for (int i = 0; i < count; ++i) {
        m_settings.setArrayIndex(i);
        WindowState window;
        window.roots = m_settings.value(QStringLiteral("roots")).toStringList();
        window.active = m_settings.value(QStringLiteral("active"), 0).toInt();
        window.geometry = m_settings.value(QStringLiteral("geometry")).toByteArray();
        if (!window.roots.isEmpty())
            windows.append(window);
    }
    m_settings.endArray();
    if (count == 0) {
        const QStringList roots = m_settings.value(scoped(QStringLiteral("tabs/open"))).toStringList();
        if (!roots.isEmpty())
            windows.append({roots, m_settings.value(scoped(QStringLiteral("tabs/active")), 0).toInt(), {}});
    }
    return windows;
}

void AppSettings::setOpenWindows(const QList<WindowState> &windows)
{
    m_settings.remove(scoped(QStringLiteral("windows")));
    m_settings.remove(scoped(QStringLiteral("tabs")));
    m_settings.beginWriteArray(scoped(QStringLiteral("windows")), int(windows.size()));
    for (int i = 0; i < windows.size(); ++i) {
        m_settings.setArrayIndex(i);
        m_settings.setValue(QStringLiteral("roots"), windows.at(i).roots);
        m_settings.setValue(QStringLiteral("active"), windows.at(i).active);
        m_settings.setValue(QStringLiteral("geometry"), windows.at(i).geometry);
    }
    m_settings.endArray();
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
    return true;
}

bool AppSettings::echoCommands() const
{
    return advancedMode() && m_settings.value(QStringLiteral("advanced/echoCommands"), false).toBool();
}

void AppSettings::setEchoCommands(bool echo)
{
    m_settings.setValue(QStringLiteral("advanced/echoCommands"), echo);
}

QString AppSettings::language() const
{
    const QString forced = qEnvironmentVariable("GITEASE_LANGUAGE");
    if (!forced.isEmpty())
        return forced;
    const QString system = QLocale::system().name().section(QLatin1Char('_'), 0, 0);
    return m_settings.value(QStringLiteral("appearance/language"), system == QLatin1StringView("tr") ? system : QStringLiteral("en")).toString();
}

void AppSettings::setLanguage(const QString &language)
{
    m_settings.setValue(QStringLiteral("appearance/language"), language);
}

QString AppSettings::presenceStatus() const
{
    return m_settings.value(QStringLiteral("presence/status"), QStringLiteral("online")).toString();
}

void AppSettings::setPresenceStatus(const QString &status)
{
    m_settings.setValue(QStringLiteral("presence/status"), status);
}

bool AppSettings::notifyMentions() const
{
    return m_settings.value(QStringLiteral("sounds/notifyMentions"), true).toBool();
}

void AppSettings::setNotifyMentions(bool on)
{
    m_settings.setValue(QStringLiteral("sounds/notifyMentions"), on);
}

bool AppSettings::notifyArrivals() const
{
    return m_settings.value(QStringLiteral("sounds/notifyArrivals"), false).toBool();
}

void AppSettings::setNotifyArrivals(bool on)
{
    m_settings.setValue(QStringLiteral("sounds/notifyArrivals"), on);
}

QStringList AppSettings::mutedPeople() const
{
    return m_settings.value(QStringLiteral("sounds/muted")).toStringList();
}

void AppSettings::setMutedPeople(const QStringList &userIds)
{
    m_settings.setValue(QStringLiteral("sounds/muted"), userIds);
}

bool AppSettings::producerTagsEnabled() const
{
    return m_settings.value(QStringLiteral("sounds/producerTags"), false).toBool();
}

void AppSettings::setProducerTagsEnabled(bool enabled)
{
    m_settings.setValue(QStringLiteral("sounds/producerTags"), enabled);
}

int AppSettings::producerTagVolume() const
{
    return std::clamp(m_settings.value(QStringLiteral("sounds/volume"), 70).toInt(), 0, 100);
}

void AppSettings::setProducerTagVolume(int volume)
{
    m_settings.setValue(QStringLiteral("sounds/volume"), std::clamp(volume, 0, 100));
}

bool AppSettings::onboardingDone() const
{
    return m_settings.value(QStringLiteral("onboarding/done"), false).toBool();
}

void AppSettings::setOnboardingDone(bool done)
{
    m_settings.setValue(QStringLiteral("onboarding/done"), done);
}

void AppSettings::resetPreferences()
{
    for (const char *group : {"appearance", "backups", "bigFiles", "advanced", "sounds"})
        m_settings.remove(QString::fromLatin1(group));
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
