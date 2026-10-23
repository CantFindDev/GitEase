#include "ui/WindowManager.h"

#include "app/settings/AppSettings.h"
#include "core/service/IGitBackend.h"
#include "ui/MainWindow.h"
#include "ui/dialogs/LeaveVisitDialog.h"
#include "ui/pages/RepositoryTabs.h"
#include "core/model/Identity.h"
#include "ui/OperationFeedback.h"
#include "ui/shell/Profile.h"

#include <QApplication>

#include <memory>
#include <utility>

namespace gitease::ui {

WindowManager::WindowManager(const platform::IPlatform &platform, app::AppSettings &settings,
                             app::RecentReposStore &recentRepos, ThemeController &theme, Connections &connections,
                             QObject *parent)
    : QObject(parent)
    , m_platform(platform)
    , m_settings(settings)
    , m_recentRepos(recentRepos)
    , m_theme(theme)
    , m_connections(connections)
{
    connect(qApp, &QCoreApplication::aboutToQuit, this, &WindowManager::save);
    connect(&Profile::instance(), &Profile::pickerRequested, this, [this] {
        auto *window = qobject_cast<MainWindow *>(QApplication::activeWindow());
        if (!window || !m_windows.contains(window))
            window = m_windows.isEmpty() ? nullptr : m_windows.first();
        if (window)
            window->showProfilePicker(true);
    });
}

WindowManager::~WindowManager()
{
    for (MainWindow *window : std::as_const(m_windows))
        delete window;
}

void WindowManager::start()
{
    MainWindow *window = createWindow();
    const QList<app::WindowState> remembered = m_settings.openWindows();
    if (!remembered.isEmpty() && !remembered.first().geometry.isEmpty())
        window->restoreGeometry(remembered.first().geometry);
    // "Who's working?" every start once there is someone to choose between, until Settings turns the question off.
    if (Profile::instance().hasProfiles() && Profile::instance().profiles().size() > 1 && Profile::instance().askAtStart()) {
        m_pickingAtStart = true;
        window->showProfilePicker(false);
    }
    window->show();
}

MainWindow *WindowManager::createWindow()
{
    auto *window = new MainWindow(m_platform, m_settings, m_recentRepos, m_theme, m_connections);
    m_windows.append(window);
    connect(window, &MainWindow::checkForGitRequested, this, &WindowManager::checkForGitRequested);
    connect(window, &MainWindow::resetProgramRequested, this, &WindowManager::resetProgramRequested);
    connect(window, &MainWindow::openProjectsChanged, this, &WindowManager::save);
    connect(window, &MainWindow::tearOffRequested, this, &WindowManager::tearOff);
    connect(window, &MainWindow::emptied, this, &WindowManager::release);
    connect(window, &MainWindow::quitRequested, this, &WindowManager::quit);
    connect(window, &MainWindow::profileChosen, this, [this, window](const QString &id) { onProfileChosen(window, id); });
    connect(window, &MainWindow::closing, this, [this](MainWindow *closing) {
        if (m_windows.size() > 1)
            release(closing);
        else
            save();
    });
    return window;
}

void WindowManager::showSearchingForGit()
{
    for (MainWindow *window : std::as_const(m_windows))
        window->showSearchingForGit();
}

void WindowManager::showGitMissing(const core::GitInstallation &installation)
{
    for (MainWindow *window : std::as_const(m_windows))
        window->showGitMissing(installation);
}

void WindowManager::setBackend(core::IGitBackend *scratch, BackendFactory makeBackend)
{
    m_scratch = scratch;
    m_makeBackend = std::move(makeBackend);
    // The first profile takes its name and email from git the first time, so the picker can show them.
    const app::ProfileRecord active = Profile::instance().active();
    if (Profile::instance().hasProfiles() && (active.name.isEmpty() || active.email.isEmpty())) {
        auto identity = std::make_shared<core::Identity>();
        onFinished(this, m_scratch->readIdentity([identity](const core::Identity &read) { *identity = read; }),
                   [identity] { Profile::instance().fillEmptyIdentity(identity->name, identity->email); },
                   [](const core::UserFacingError &) {});
    }
    if (m_pickingAtStart) {
        for (MainWindow *window : std::as_const(m_windows))
            window->setBackend(m_scratch, m_makeBackend);
        return;
    }
    restoreWindows();
}

void WindowManager::restoreWindows()
{
    m_restoring = true;
    const QList<app::WindowState> remembered = m_settings.openWindows();
    for (int i = 0; i < std::max<qsizetype>(1, remembered.size()); ++i) {
        MainWindow *window = i < m_windows.size() ? m_windows.at(i) : createWindow();
        if (!window->projects())
            window->setBackend(m_scratch, m_makeBackend);
        if (i < remembered.size()) {
            if (!remembered.at(i).geometry.isEmpty())
                window->restoreGeometry(remembered.at(i).geometry);
            window->restoreProjects(remembered.at(i).roots, remembered.at(i).active);
        }
        window->show();
    }
    m_restoring = false;
    // A remembered window whose projects are all gone has nothing to show; the first one stays.
    for (int i = int(m_windows.size()) - 1; i > 0; --i) {
        if (m_windows.at(i)->projects() && m_windows.at(i)->projects()->count() == 0)
            release(m_windows.at(i));
    }
    save();
}

void WindowManager::onProfileChosen(MainWindow *window, const QString &id)
{
    Profile &profile = Profile::instance();
    if (m_pickingAtStart) {
        // Nothing of the old profile is open yet: switch quietly and open the chosen one's projects.
        m_pickingAtStart = false;
        profile.activate(id);
        window->leaveProfilePicker();
        if (m_makeBackend)
            restoreWindows();
        return;
    }
    if (id == profile.activeId()) {
        window->leaveProfilePicker();
        return;
    }
    switchProfile(id);
}

void WindowManager::switchProfile(const QString &id)
{
    QList<core::IGitBackend *> visiting;
    for (MainWindow *window : std::as_const(m_windows)) {
        if (window->projects())
            visiting.append(window->projects()->visitingProjects());
    }
    QWidget *parent = QApplication::activeWindow();
    if (!parent && !m_windows.isEmpty())
        parent = m_windows.first();
    confirmLeavingVisits(parent, visiting, Leaving::Close, [this, id] {
        save();
        const QByteArray geometry = m_windows.isEmpty() ? QByteArray() : m_windows.first()->saveGeometry();
        // The old profile's windows go without a word to the list: what they had is saved above.
        const QList<MainWindow *> old = std::exchange(m_windows, {});
        for (MainWindow *window : old) {
            disconnect(window, nullptr, this, nullptr);
            window->allowLeaving();
            window->hide();
            window->deleteLater();
        }
        Profile::instance().activate(id);
        MainWindow *window = createWindow();
        if (!geometry.isEmpty())
            window->restoreGeometry(geometry);
        window->show();
        if (m_makeBackend)
            restoreWindows();
        window->activateWindow();
    });
}

void WindowManager::openFolder(const QString &folder)
{
    if (!m_windows.isEmpty())
        m_windows.first()->openFolder(folder);
}

void WindowManager::tearOff(MainWindow *source, int index, const QPoint &where)
{
    if (!source->projects() || !m_makeBackend)
        return;
    MainWindow *window = createWindow();
    window->setBackend(m_scratch, m_makeBackend);
    window->keepSize(); // a torn-off tab stays the size it was dragged out at
    window->resize(source->size());
    window->move(where);
    window->show();
    window->projects()->adoptTab(source->projects()->detachTab(index), 0);
    window->activateWindow();
    save();
}

void WindowManager::release(MainWindow *window)
{
    if (m_windows.size() <= 1 || !m_windows.contains(window))
        return;
    m_windows.removeAll(window);
    window->hide();
    window->deleteLater();
    save();
}

void WindowManager::save()
{
    if (m_restoring || !m_makeBackend)
        return;
    QList<app::WindowState> windows;
    for (MainWindow *window : std::as_const(m_windows)) {
        const app::WindowState state = window->windowState();
        if (!state.roots.isEmpty())
            windows.append(state);
    }
    m_settings.setOpenWindows(windows);
}

void WindowManager::quit()
{
    QList<core::IGitBackend *> visiting;
    for (MainWindow *window : std::as_const(m_windows)) {
        if (window->projects())
            visiting.append(window->projects()->visitingProjects());
    }
    QWidget *parent = QApplication::activeWindow();
    if (!parent && !m_windows.isEmpty())
        parent = m_windows.first();
    confirmLeavingVisits(parent, visiting, Leaving::Quit, [this] {
        for (MainWindow *window : std::as_const(m_windows))
            window->allowLeaving();
        QApplication::quit();
    });
}

} // namespace gitease::ui
