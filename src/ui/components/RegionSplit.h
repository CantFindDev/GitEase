#pragma once

#include "core/layout/RegionArrangement.h"

#include <QObject>
#include <QWidget>

class QAbstractItemView;
class QMimeData;
class QModelIndex;
class QSplitter;
class QToolButton;

namespace gitease::app {
class AppSettings;
}

namespace gitease::ui {

/// Tells every screen's RegionSplit when an arrangement changed elsewhere, so every open project
/// shows the same screen the same way, and holds whether the rail is hidden and the Content Viewer pinned.
class RegionLayouts final : public QObject {
    Q_OBJECT
public:
    static RegionLayouts &instance();

    bool railHidden() const { return m_railHidden; }
    bool railOnRight() const { return m_railOnRight; }
    bool viewerPinned() const { return m_viewerPinned; }
    bool railSectionsFolded() const { return m_railSectionsFolded; }
    /// Hides or shows the rail in every project; signals only on a change.
    void setRailHidden(bool hidden);
    /// Puts the rail on the right of every window, or back on the left; signals only on a change.
    void setRailOnRight(bool onRight);
    /// Pins every screen's Content Viewer beside its region, or lets it float; signals only on a change.
    void setViewerPinned(bool pinned);
    /// Folds the sections at the foot of every rail away, or opens them; signals only on a change.
    void setRailSectionsFolded(bool folded);

signals:
    void railHiddenChanged(bool hidden);
    void railSideChanged(bool onRight);
    void viewerPinnedChanged(bool pinned);
    void railSectionsFoldedChanged(bool folded);
    /// `screen` was rearranged by `source`; the others read it again.
    void changed(const QString &screen, const QObject *source);
    /// Every screen goes back to its default arrangement ("Reset the layout").
    void resetAll();
    /// Every screen puts its movable region in `slot` (View → Layout presets).
    void placeAll(gitease::core::RegionSlot slot);

private:
    bool m_railHidden = false;
    bool m_railOnRight = false;
    bool m_viewerPinned = false;
    bool m_railSectionsFolded = false;
};

/// A screen's two regions: a fixed one, and a movable one (the Content Viewer) that sits on any side
/// of it and nowhere else. Pinned, the two share the screen; unpinned, or pinned side by side in a
/// screen too narrow for both, the viewer floats over the right side while a file is open and goes
/// away on a click elsewhere (docs/07, "strict layout").
class RegionSplit final : public QWidget {
    Q_OBJECT
public:
    /// `screen` names the arrangement in the settings ("changes", "history", ...).
    RegionSplit(const QString &screen, QWidget *fixedRegion, QWidget *movableRegion, const QString &movableName,
                app::AppSettings &settings, QWidget *parent = nullptr);
    /// Lets go of the watched lists first: they are its children and outlive its members while it is torn down.
    ~RegionSplit() override;

    core::RegionSlot slot() const { return m_arrangement.slot; }
    /// Moves the movable region to `slot` with the default split, remembers it and tells the
    /// other screens of the same kind.
    void moveTo(core::RegionSlot slot);
    /// Opens the floating viewer when a file in `list` is clicked or reached with the keyboard.
    void watchList(QAbstractItemView *list);
    /// Shows the floating viewer; does nothing while pinned.
    void reveal();
    /// Hides the floating viewer; does nothing while pinned.
    void dismiss();

protected:
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dragMoveEvent(QDragMoveEvent *event) override;
    void dragLeaveEvent(QDragLeaveEvent *event) override;
    void dropEvent(QDropEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    /// Lays the two regions out as `arrangement` says.
    void apply(const core::RegionArrangement &arrangement);
    void save();
    /// Takes the person's choice of pinned or floating and docks the viewer when there is room for it.
    void setPinned(bool pinned);
    /// Docks the movable region in the splitter, or moves it into the floating frame.
    void dock(bool docked);
    /// Whether both regions fit side by side at their smallest widths; always true for top and
    /// bottom, and while hidden, when the width is not yet the one the screen will have.
    bool hasRoomToDock() const;
    /// Docks or floats the viewer for the room there is now, without opening the floating viewer.
    void fitDocking();
    /// Puts the floating frame against the right edge at the remembered share of the width.
    void placeFloat();
    /// Whether `index` in a watched list is a file rather than a folder.
    static bool isFile(const QModelIndex &index);
    /// The slot nearest to `position`: the edge of the screen the pointer is closest to.
    core::RegionSlot slotAt(const QPoint &position) const;
    /// Whether a drag carries this very screen's movable region (and not another screen's).
    bool carriesMine(const QMimeData *payload) const;
    /// Starts dragging the movable region by its grip.
    void startDrag();
    /// Opens the four sides as a menu under the grip, for the keyboard and for a plain click.
    void showSlotMenu();

    class DropOverlay;
    class FloatFrame;

    QString m_screen;
    app::AppSettings &m_settings;
    QWidget *m_fixed;
    QWidget *m_movable;        ///< the movable region with its grip strip above it
    QToolButton *m_grip;
    QToolButton *m_pin;
    QSplitter *m_splitter;
    DropOverlay *m_overlay;
    FloatFrame *m_float;      ///< holds the movable region while unpinned
    QList<QAbstractItemView *> m_lists;
    /// The watched list a key was just pressed in, so moving through it with the keys opens the
    /// viewer and a refresh that moves its current row does not.
    QAbstractItemView *m_keyList = nullptr;
    core::RegionArrangement m_arrangement;
    QPoint m_pressAt;
    bool m_pressed = false;
    bool m_wantsPinned = true; ///< the person's choice; m_pinned is whether the viewer is docked now
    bool m_pinned = true;
    double m_floatShare = 0.5; ///< the share of the width the floating viewer takes
};

} // namespace gitease::ui
