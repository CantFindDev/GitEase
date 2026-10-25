#pragma once

#include <QList>
#include <QStringList>
#include <QHash>
#include <QPointer>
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

class HostSession;
class IconButton;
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
        QWidget *host = nullptr; ///< what the tab strip holds: the page inside it
        QString root;

        bool isValid() const { return backend && page && host; }
    };

    RepositoryTabs(BackendFactory makeBackend, const platform::IPlatform &platform, HostSession &session,
                   app::AppSettings &settings, QWidget *parent = nullptr);
    ~RepositoryTabs() override;

    // Opens `root` in a tab, or brings its tab to the front when it is already open. Opened from
    // the Projects tab, the project takes that tab's place.
    void openProject(const QString &root);
    /// Shows `page` (the Projects screen) in a tab of its own after the project tabs, like a
    /// browser's new tab, or brings the one already there to the front and drops `page`.
    void showWelcomeTab(QWidget *page);
    /// Whether tab `index` holds a project, not the Projects screen.
    bool isProjectTab(int index) const { return index >= 0 && index < m_open.size(); }
    /// Closes the tab in front, asking first when it still shows an old snapshot.
    void closeCurrent();
    /// The open projects that still show an old snapshot, in tab order.
    QList<core::IGitBackend *> visitingProjects() const;

    int count() const;
    QString currentRoot() const;
    core::IGitBackend *currentBackend() const;
    /// The page of the project in front, or null when no project is open.
    RepositoryPage *currentPage() const;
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
    /// Hands the safety backup limits from Settings to every open project; lower ones tidy at once.
    void applyBackupLimits();
    // Builds every page again, which is how a change of wording reaches every sentence.
    void rebuildPages();

signals:
    // The tab in front changed, or its project finished opening: the window follows this for the
    // status bar, the title and the menus. `backend` is null when no project is open.
    void currentProjectChanged(gitease::core::IGitBackend *backend);
    void projectOpened(const QString &root);
    void lastTabClosed();
    /// The project at `root` was closed and its tab is gone.
    void projectClosed(const QString &root);
    /// The last tab was dragged into another window: this strip, and its window, have nothing left.
    void emptied();
    /// Tab `index` was dropped away from every GitEase window: it wants a window of its own whose
    /// top-left corner is at `globalPosition`.
    void tearOffRequested(int index, const QPoint &globalPosition);
    // A tab was opened, closed or dragged somewhere else, so what to restore next time has changed.
    void openProjectsChanged();
    /// The [+] after the last tab was pressed: the window builds a Projects screen for showWelcomeTab.
    void newTabRequested();
    /// "Show in folder" was chosen on the tab of the project at `root`.
    void showFolderRequested(const QString &root);

protected:
    /// Draws the tab strip as the window's darkest band, with a line where the project starts.
    void paintEvent(QPaintEvent *event) override;

private:
    using Tab = Detached;

    /// Follows a project's state for its tab's dot and for telling the window it is open.
    void watchTab(core::IGitBackend *backend);

    // The tab showing `root`, or -1.
    int indexOfRoot(const QString &root) const;
    Tab *tabAt(int index);
    void closeTab(int index);
    /// Closes tab `index`, asking first when its project still shows an old snapshot.
    void requestCloseTab(int index);
    // Builds a tab and opens the project in it. `front` puts it in front and builds its page now;
    // a tab behind builds its page the first time it is shown, so reopening many projects at start
    // costs one page, not all of them.
    void addTab(const QString &root, bool front = true);
    /// Removes the Projects tab, if there is one.
    void closeWelcomeTab();
    /// Puts the [+] right after the last tab.
    void placeNewTabButton();
    /// Builds `tab`'s page inside its host if it has none yet.
    void ensurePage(Tab &tab);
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
    HostSession &m_session;
    app::AppSettings &m_settings;
    QTabWidget *m_tabs;
    QList<Tab> m_open; // parallel to the tab widget's own order
    QHash<core::IGitBackend *, qint64> m_busySince; ///< busy projects, by when they started (ms since epoch)
    QTimer *m_spinner;  ///< turns the busy rings while any project is busy
    int m_spinPhase = 0; ///< the rings' angle, in degrees
    QPointer<QWidget> m_welcome; ///< the Projects tab, always after the project tabs
    IconButton *m_newTab = nullptr; ///< the [+] after the last tab
};

} // namespace gitease::ui
