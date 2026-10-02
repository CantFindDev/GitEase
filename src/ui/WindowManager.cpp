#include "ui/WindowManager.h"

#include "app/settings/AppSettings.h"
#include "core/service/IGitBackend.h"
#include "ui/MainWindow.h"
#include "ui/dialogs/LeaveVisitDialog.h"
#include "ui/pages/RepositoryTabs.h"

#include <QApplication>

namespace gitease::ui {

WindowManager::WindowManager(const platform::IPlatform &platform, app::AppSettings &settings,
                             app::RecentReposStore &recentRepos, ThemeController &theme, GitHubSession &session,
                             QObject *parent)
    : QObject(parent)
    , m_platform(platform)
    , m_settings(settings)
    , m_recentRepos(recentRepos)
    , m_theme(theme)
    , m_session(session)
{
    connect(qApp, &QCoreApplication::aboutToQuit, this, &WindowManager::save);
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
    window->show();
}

MainWindow *WindowManager::createWindow()
{
    auto *window = new MainWindow(m_platform, m_settings, m_recentRepos, m_theme, m_session);
    m_windows.append(window);
    connect(window, &MainWindow::checkForGitRequested, this, &WindowManager::checkForGitRequested);
    connect(window, &MainWindow::openProjectsChanged, this, &WindowManager::save);
    connect(window, &MainWindow::tearOffRequested, this, &WindowManager::tearOff);
    connect(window, &MainWindow::emptied, this, &WindowManager::release);
    connect(window, &MainWindow::quitRequested, this, &WindowManager::quit);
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
    m_restoring = true;
    const QList<app::WindowState> remembered = m_settings.openWindows();
    for (int i = 0; i < std::max<qsizetype>(1, remembered.size()); ++i) {
        MainWindow *window = i < m_windows.size() ? m_windows.at(i) : createWindow();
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
