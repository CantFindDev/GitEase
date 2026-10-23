#include "app/Application.h"

#include "core/errors/ErrorCatalog.h"
#include "core/github/HttpClient.h"
#include "core/i18n/Localization.h"
#include "core/process/CredentialChannel.h"
#include "core/process/GitCredentials.h"
#include "core/process/GitLocator.h"
#include "core/service/GitService.h"
#include "platform/IPlatform.h"
#include "ui/preview/ThumbnailService.h"
#include "ui/WindowManager.h"
#include "ui/ThemeController.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Motion.h"
#include "ui/theme/Theme.h"
#include "ui/online/Connections.h"
#include "ui/online/HostSession.h"
#include "ui/shell/Profile.h"

#include "core/tutorial/PracticeProject.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QStandardPaths>
#include <QTimer>

#include <utility>

namespace gitease::app {

Application::Application()
    : m_platform(platform::createPlatform())
    , m_settings(m_qsettings)
    , m_recentRepos(m_qsettings)
    , m_profiles(m_qsettings)
    , m_http(std::make_unique<core::QtHttpClient>(QStringLiteral("GitEase/%1").arg(QCoreApplication::applicationVersion())))
    , m_connections(new ui::Connections(*m_platform, m_settings, *m_http, this))
    , m_theme(new ui::ThemeController(m_platform->preferredWidgetStyle(), this))
    , m_locator(new core::GitLocator(*m_platform, this))
{
    connect(m_locator, &core::GitLocator::finished, this, &Application::onGitLocated);
}

Application::~Application()
{
    m_windows.reset(); // before the session and web client they use
}

void Application::start(const QString &folderToOpen)
{
    m_folderToOpen = folderToOpen;
    m_platform->prepareApplication();
    ui::ThumbnailService::instance().setPlatform(m_platform.get());

    // Wording comes from resources/i18n before any window is built, so nothing is shown untranslated.
    const QString language = m_settings.language();
    core::Localization::instance().load(language, m_settings.gitWording());
    // Which git or host output means which problem, and how loud to be about it.
    core::ErrorCatalog::load();
#ifndef NDEBUG
    // Debug builds watch the source files: edit a sentence, save, and the window updates itself.
    core::Localization::instance().setHotReload(true);
#endif

    m_theme->apply(m_settings.themeMode(), m_settings.customTheme());
    // Which picture each logical icon name draws (docs/09). A registry that can't be read leaves
    // magenta squares on screen rather than stopping the program.
    ui::Icons::instance().load();
    // How much GitEase is allowed to move: the person's own choice, or their computer's.
    const AnimationMode animations = m_settings.animationMode();
    ui::Motion::installSmoothScrolling();
    ui::Motion::setEnabled(animations == AnimationMode::Always
                           || (animations == AnimationMode::System && !m_platform->prefersReducedMotion()));
#ifndef NDEBUG
    // Debug builds watch the theme and icon files: edit a colour or drop in a new SVG, save, and the
    // window repaints.
    ui::Theme::instance().setHotReload(true);
    ui::Icons::instance().setHotReload(true);
#endif

    // git asks this executable for the hosts' sign-ins (see GitCredentials and AskPass).
    core::GitCredentials::setAskPassProgram(QCoreApplication::applicationFilePath());
    core::CredentialChannel::instance().listen();
    // The active profile decides which projects, git name and accounts are used (docs/08);
    // the first time, everything saved before profiles existed becomes the first profile.
    ui::Profile::install(m_settings, *m_connections, this);
    ui::Profile::instance().useProfiles(m_profiles, m_recentRepos);
    m_connections->restore();

    // Panels could once be floated and stacked; what that saved means nothing now (docs/07).
    m_settings.forgetOldPanelLayout();
    m_windows = std::make_unique<ui::WindowManager>(*m_platform, m_settings, m_recentRepos, *m_theme, *m_connections);
    connect(m_windows.get(), &ui::WindowManager::checkForGitRequested, this, [this] {
        m_windows->showSearchingForGit();
        m_locator->locate();
    });
    // Once the window that asked has finished with its Settings dialog.
    connect(m_windows.get(), &ui::WindowManager::resetProgramRequested, this,
            [this] { QTimer::singleShot(0, this, &Application::resetProgram); });
    m_windows->start();

    m_locator->locate();
}

void Application::onGitLocated(const core::GitInstallation &installation)
{
    if (installation.status != core::GitInstallation::Status::Found) {
        m_windows->showGitMissing(installation);
        return;
    }
    if (m_gitService)
        return; // already running; "Check again" can't downgrade a working setup

    const core::GitExecutable executable{installation.gitPath, m_platform.get()};
    // One backend does the work that happens with no project open -- looking at a folder,
    // downloading one -- and the window builds another for each project tab.
    m_gitService = new core::GitService(executable, this);
    m_windows->setBackend(m_gitService, [executable](QObject *parent) -> core::IGitBackend * {
        return new core::GitService(executable, parent);
    });
    if (!m_folderToOpen.isEmpty())
        m_windows->openFolder(std::exchange(m_folderToOpen, QString()));
}

void Application::resetProgram()
{
    // The sign-ins' tokens leave the keychain first: their logins are in the settings about to go.
    QStringList logins;
    for (const QString &key : m_qsettings.allKeys()) {
        if (key.endsWith(QLatin1String("/login")) || key.endsWith(QLatin1String("/lastLogin")))
            logins.append(m_qsettings.value(key).toString());
    }
    logins.removeDuplicates();
    for (ui::HostSession *session : m_connections->sessions()) {
        for (const QString &login : std::as_const(logins))
            session->forgetToken(login);
    }
    // The windows go without saving what they had open: that is forgotten too.
    m_windows.reset();
    m_qsettings.clear();
    m_qsettings.sync();
    for (const QStandardPaths::StandardLocation location :
         {QStandardPaths::AppDataLocation, QStandardPaths::AppLocalDataLocation, QStandardPaths::CacheLocation}) {
        const QString folder = QStandardPaths::writableLocation(location);
        // Only GitEase's own folder, never one a broken location might name instead.
        if (folder.isEmpty() || QFileInfo(folder).fileName() != QCoreApplication::applicationName())
            continue;
        QDir(folder).removeRecursively();
        QDir().rmdir(QFileInfo(folder).absolutePath()); // the organisation's folder, once nothing else is in it
    }
    // The practice projects GitEase made ("GitEase practice", "GitEase practice 2", ...); only ones it marked.
    const QString first = QDir::cleanPath(core::PracticeProject::defaultFolder());
    QString folder = first;
    for (int number = 2; QFileInfo::exists(folder); ++number) {
        if (core::PracticeProject::isPractice(folder))
            QDir(folder).removeRecursively();
        folder = first + QLatin1Char(' ') + QString::number(number);
    }
    QProcess::startDetached(QCoreApplication::applicationFilePath(), {});
    QCoreApplication::quit();
}

} // namespace gitease::app
