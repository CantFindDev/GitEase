#pragma once

#include <QList>
#include <QStringList>
#include <QHash>
#include <QWidget>

#include <functional>

class QMimeData;
class QTabWidget;
class QTimer;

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
// next time GitEase starts. A tab dragged out of the strip becomes a window of its own, and one
// dropped on another window's strip joins it, like a browser's tabs (docs/07).
class RepositoryTabs final : public QWidget {
    Q_OBJECT
public:
    // `makeBackend` builds a backend for one project; the tab owns what it returns.
    using BackendFactory = std::function<core::IGitBackend *(QObject *parent)>;

    /// A project taken out of its tab strip on its way to another window: its screen and its
    /// backend travel together, so nothing is reloaded and a sync still running carries on.
    struct Detached {
        core::IGitBackend *backend = nullptr;
        RepositoryPage *page = nullptr;
        QString root;

        bool isValid() const { return backend && page; }
    };

    RepositoryTabs(BackendFactory makeBackend, const platform::IPlatform &platform, GitHubSession &session,
                   app::AppSettings &settings, QWidget *parent = nullptr);
    ~RepositoryTabs() override;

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

    /// Takes a project out of this strip without closing it. Emits emptied() when none is left.
    Detached detachTab(int index);
    /// Puts a project taken out of another strip in at `index` (the end when out of range) and
    /// brings it to the front.
    void adoptTab(const Detached &tab, int index);

    /// Takes tab `index` out of the strip under the pointer: a preview follows it (the whole window
    /// when it is the only tab) until dropTab() or cancelTabDrag(). `grabInTab` is where the tab was
    /// held, from its top-left corner.
    void beginTabDrag(int index, const QPoint &grabInTab, const QPoint &globalPosition);
    /// Follows the pointer: over any GitEase strip that strip shows where the tab would go.
    void dragTabTo(const QPoint &globalPosition);
    /// Lets go: into the strip under the pointer, or as a window of its own at that spot.
    void dropTab(const QPoint &globalPosition);
    /// Puts the tab back where it was.
    void cancelTabDrag();

    /// The system drag used where windows cannot place themselves (Wayland): onto another window's
    /// strip it moves there, anywhere else it asks for a window of its own (tearOffRequested).
    void startTabDrag(int index);
    /// Takes a tab dropped on this strip from any window, at `index`. Returns whether it was one.
    bool acceptTabDrop(const QMimeData *payload, int index);
    /// Whether a drag carries a GitEase project tab.
    static bool carriesTab(const QMimeData *payload);

    void setAdvancedMode(bool advanced);
    // Builds every page again, which is how a change of wording reaches every sentence.
    void rebuildPages();

signals:
    // The tab in front changed, or its project finished opening: the window follows this for the
    // status bar, the title and the menus. `backend` is null when no project is open.
    void currentProjectChanged(gitease::core::IGitBackend *backend);
    void projectOpened(const QString &root);
    void lastTabClosed();
    /// The last tab was dragged into another window: this strip, and its window, have nothing left.
    void emptied();
    /// Tab `index` was dropped away from every GitEase window: it wants a window of its own whose
    /// top-left corner is at `globalPosition`.
    void tearOffRequested(int index, const QPoint &globalPosition);
    // A tab was opened, closed or dragged somewhere else, so what to restore next time has changed.
    void openProjectsChanged();
    // The "+" at the end of the tabs was used: the window opens or downloads a project.
    void openFolderRequested();
    void downloadRequested();

private:
    using Tab = Detached;

    /// Follows a project's state for its tab's dot and for telling the window it is open.
    void watchTab(core::IGitBackend *backend);

    // The tab showing `root`, or -1.
    int indexOfRoot(const QString &root) const;
    Tab *tabAt(int index);
    void closeTab(int index);
    // Builds a tab, opens the project in it, and puts it in front.
    void addTab(const QString &root);
    void updateTabText(int index);
    // Puts a dot in the colour of the project's current version on its tab, so each tab says which
    // version it is on without opening it (docs/ui/03 §2); a turning ring round it while the project
    // is busy, and a warning mark instead while decisions are waiting.
    void updateTabVersion(core::IGitBackend *backend);
    /// Follows whether a project is running something, for its tab's busy ring.
    void watchBusy(core::IGitBackend *backend);
    /// Whether `backend` has been busy long enough to show it (a quick status read never flickers).
    bool showsBusy(core::IGitBackend *backend) const;

    BackendFactory m_makeBackend;
    const platform::IPlatform &m_platform;
    GitHubSession &m_session;
    app::AppSettings &m_settings;
    QTabWidget *m_tabs;
    QList<Tab> m_open; // parallel to the tab widget's own order
    QHash<core::IGitBackend *, qint64> m_busySince; ///< busy projects, by when they started (ms since epoch)
    QTimer *m_spinner;  ///< turns the busy rings while any project is busy
    int m_spinPhase = 0; ///< the rings' angle, in degrees
};

} // namespace gitease::ui
