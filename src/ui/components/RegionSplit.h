#pragma once

#include "core/layout/RegionArrangement.h"

#include <QObject>
#include <QWidget>

class QMimeData;
class QSplitter;
class QToolButton;

namespace gitease::app {
class AppSettings;
}

namespace gitease::ui {

/// Tells every screen's RegionSplit when an arrangement changed elsewhere, so every open project
/// shows the same screen the same way.
class RegionLayouts final : public QObject {
    Q_OBJECT
public:
    static RegionLayouts &instance();

signals:
    /// `screen` was rearranged by `source`; the others read it again.
    void changed(const QString &screen, const QObject *source);
    /// Every screen goes back to its default arrangement ("Reset the layout").
    void resetAll();
    /// Every screen puts its movable region in `slot` (View → Layout presets).
    void placeAll(gitease::core::RegionSlot slot);
};

/// A screen's two regions: a fixed one, and a movable one (the Content Viewer) that can sit on
/// any side of it and nowhere else. Regions are never added, floated, stacked or hidden; the only
/// change a person can make is which side and how big (docs/07, "strict layout").
class RegionSplit final : public QWidget {
    Q_OBJECT
public:
    /// `screen` names the arrangement in the settings ("changes", "history", ...).
    RegionSplit(const QString &screen, QWidget *fixedRegion, QWidget *movableRegion, const QString &movableName,
                app::AppSettings &settings, QWidget *parent = nullptr);

    core::RegionSlot slot() const { return m_arrangement.slot; }
    /// Moves the movable region to `slot` with the default split, remembers it and tells the
    /// other screens of the same kind.
    void moveTo(core::RegionSlot slot);

protected:
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dragMoveEvent(QDragMoveEvent *event) override;
    void dragLeaveEvent(QDragLeaveEvent *event) override;
    void dropEvent(QDropEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    /// Lays the two regions out as `arrangement` says.
    void apply(const core::RegionArrangement &arrangement);
    void save();
    /// The slot nearest to `position`: the edge of the screen the pointer is closest to.
    core::RegionSlot slotAt(const QPoint &position) const;
    /// Whether a drag carries this very screen's movable region (and not another screen's).
    bool carriesMine(const QMimeData *payload) const;
    /// Starts dragging the movable region by its grip.
    void startDrag();
    /// Opens the four sides as a menu under the grip, for the keyboard and for a plain click.
    void showSlotMenu();

    class DropOverlay;

    QString m_screen;
    app::AppSettings &m_settings;
    QWidget *m_fixed;
    QWidget *m_movable;        ///< the movable region with its grip strip above it
    QToolButton *m_grip;
    QSplitter *m_splitter;
    DropOverlay *m_overlay;
    core::RegionArrangement m_arrangement;
    QPoint m_pressAt;
    bool m_pressed = false;
};

} // namespace gitease::ui
