#pragma once

#include <QList>
#include <QStringList>
#include <QWidget>

#include <functional>

class QTabWidget;

namespace gitease::core {
class IGitBackend;
}
namespace gitease::platform {
class IPlatform;
}
namespace gitease::app {
class AppSettings;
}

namespace gitease::ui {

class GitHubSession;
class RepositoryPage;

// Several projects open at once, one tab each (docs/07). A tab owns its own backend, so two
// projects never share an operation queue and a slow sync in one leaves the other usable.
//
// Tabs can be dragged into another order and closed, and the ones that were open come back the
// next time GitEase starts.
class RepositoryTabs final : public QWidget {
    Q_OBJECT
public:
    // `makeBackend` builds a backend for one project; the tab owns what it returns.
    using BackendFactory = std::function<core::IGitBackend *(QObject *parent)>;

    RepositoryTabs(BackendFactory makeBackend, const platform::IPlatform &platform, GitHubSession &session,
                   app::AppSettings &settings, QWidget *parent = nullptr);

    // Opens `root` in a tab, or brings its tab to the front when it is already open.
    void openProject(const QString &root);
    void closeCurrent();

    int count() const;
    QString currentRoot() const;
    core::IGitBackend *currentBackend() const;
    // Every open project's folder, in the order the tabs are in.
    QStringList openRoots() const;

    // Opens the projects that were open last time. Folders that are gone are skipped quietly.
    void restore(const QStringList &roots, int activeIndex);
    // Which tab is in front, for remembering it.
    int activeIndex() const;

    // Moves `step` tabs along, wrapping round at either end.
    void stepThrough(int step);

    // The panel layout, applied to every open project so they look alike (docs/07).
    void applyLayout(int preset);
    void resetLayout();
    // The layout the project in front is using, for ticking the right menu item.
    int currentLayout() const;

    void setAdvancedMode(bool advanced);
    // Builds every page again, which is how a change of wording reaches every sentence.
    void rebuildPages();

signals:
    // The tab in front changed, or its project finished opening: the window follows this for the
    // status bar, the title and the menus. `backend` is null when no project is open.
    void currentProjectChanged(gitease::core::IGitBackend *backend);
    void projectOpened(const QString &root);
    void lastTabClosed();
    // A tab was opened, closed or dragged somewhere else, so what to restore next time has changed.
    void openProjectsChanged();
    // The "+" at the end of the tabs was used: the window opens or downloads a project.
    void openFolderRequested();
    void downloadRequested();

private:
    struct Tab {
        core::IGitBackend *backend = nullptr;
        RepositoryPage *page = nullptr;
        QString root;
    };

    // The tab showing `root`, or -1.
    int indexOfRoot(const QString &root) const;
    Tab *tabAt(int index);
    void closeTab(int index);
    // Builds a tab, opens the project in it, and puts it in front.
    void addTab(const QString &root);
    void updateTabText(int index);
    // Puts a dot in the colour of the project's current version on its tab, so each tab says which
    // version it is on without opening it (docs/ui/03 §2).
    void updateTabVersion(core::IGitBackend *backend);

    BackendFactory m_makeBackend;
    const platform::IPlatform &m_platform;
    GitHubSession &m_session;
    app::AppSettings &m_settings;
    QTabWidget *m_tabs;
    QList<Tab> m_open; // parallel to the tab widget's own order
};

} // namespace gitease::ui
