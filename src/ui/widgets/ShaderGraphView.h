#pragma once

#include "core/preview/ShaderGraph.h"
#include "ui/widgets/GraphView.h"

#include <QHash>
#include <QWidget>

#include <optional>

class QLabel;
class QHBoxLayout;
class QListWidget;
class QTimer;

namespace gitease::ui {

class SegmentedToggle;

/// A Shader Graph drawn on a canvas that pans and zooms, read only: nodes where Unity put them,
/// their ports in Unity's colours, wires, groups, sticky notes and the master stack. In the
/// changes view each node, wire and note says how it changed, in words as well as colour.
class ShaderGraphCanvas final : public QWidget {
    Q_OBJECT
public:
    explicit ShaderGraphCanvas(QWidget *parent = nullptr);

    /// Shows `graph`; `changes` marks it (null: no marks), and `before` lets a moved node show
    /// where it was. Keeps the view where it is when `keepView`, else fits the graph.
    void setGraph(const core::ShaderGraph &graph, const core::ShaderGraphChanges *changes,
                  const core::ShaderGraph *before, bool keepView);
    /// Texture and sub graph files by their asset id, for naming a texture input.
    void setAssets(const QHash<QString, QString> &assets);
    /// Chooses the node `id` (empty: none) and, when `reveal`, glides it into view.
    void choose(const QString &id, bool reveal);

    /// The zoom, 1 = Unity's own size.
    qreal zoom() const { return m_zoom; }
    /// Zooms to `zoom` around the middle of the view; 0 fits the graph.
    void setZoom(qreal zoom);

    /// The colour token and the word for a change, for the canvas and the list beside it.
    static QString changeToken(core::ShaderGraphChange change);
    static QString changeWord(core::ShaderGraphChange change);

signals:
    /// The zoom moved.
    void zoomChanged();
    /// A node was clicked, or empty space (an empty id).
    void chosen(const QString &id);

protected:
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    bool event(QEvent *event) override;

private:
    /// The sizes a graph is laid out with, from the theme's fonts.
    core::ShaderGraphMetrics metrics() const;
    /// Lays the graph (and the one before) out again, for a new graph or new fonts.
    void layOut();
    /// The canvas point under `viewPos`, and back.
    QPointF canvasAt(const QPointF &viewPos) const;
    QPointF viewAt(const QPointF &canvasPos) const;
    /// The node under `viewPos`, or empty.
    QString nodeAt(const QPointF &viewPos) const;
    /// Makes `viewPos` the still point of the next zoom.
    void anchorAt(const QPointF &viewPos);
    /// Zooms by `factor` keeping the canvas point under `viewPos` still, eased.
    void zoomAt(qreal factor, const QPointF &viewPos);
    /// Glides so `canvasPoint` lands in the middle at `zoom`.
    void glideTo(const QPointF &canvasPoint, qreal zoom);
    /// Moves the view by `delta` view pixels at once.
    void panBy(const QPointF &delta);
    /// Fits the whole graph in view, never past 100 %.
    void fit(bool animate);
    /// Reads the glides into m_zoom and m_held, and keeps the clock running while they move.
    void step();
    /// The least and most the view zooms.
    qreal minZoom() const;

    /// How `id` changed, or Same.
    core::ShaderGraphChange changeOf(const QString &id) const;
    /// The colour token of a port of `type`.
    static QString portToken(core::ShaderValueType type);
    /// What an unconnected input shows beside its node: its value, its texture or what Unity
    /// fills in. Empty when nothing.
    QString inlineValue(const core::ShaderGraphPort &port) const;

    /// Drawing, back to front.
    void paintGrid(QPainter &painter, const QRectF &visible);
    void paintGroups(QPainter &painter, const QRectF &visible);
    void paintNotes(QPainter &painter, const QRectF &visible);
    void paintStacks(QPainter &painter, const QRectF &visible);
    void paintEdges(QPainter &painter, const QRectF &visible);
    void paintNodes(QPainter &painter, const QRectF &visible);
    /// A small word in a rounded square at the top right of `box`, or `beside` it on the right,
    /// in the change's colour.
    void paintBadge(QPainter &painter, const QRectF &box, core::ShaderGraphChange change, bool beside = false);

    core::ShaderGraph m_graph;
    core::ShaderGraphLayout m_layout;
    std::optional<core::ShaderGraphChanges> m_changes;
    std::optional<core::ShaderGraph> m_before;
    core::ShaderGraphLayout m_beforeLayout;
    QHash<QString, QString> m_assets;
    QSet<std::pair<QString, int>> m_wired;      ///< node id and port id of every wired port
    QString m_chosen;

    qreal m_zoom = 1.0;
    QPointF m_held;                             ///< the canvas point pinned under m_anchor
    QPointF m_anchor;                           ///< in view pixels
    Glide m_logZoom;
    Glide m_heldX;
    Glide m_heldY;
    QElapsedTimer m_clock;
    QTimer *m_frame;
    bool m_fitted = true;                       ///< the view has been fitted and not moved since

    QPointF m_pressAt;
    QPointF m_lastDrag;
    bool m_dragging = false;
    bool m_pressed = false;
};

/// The Inspector's viewer for a Unity Shader Graph or Sub Graph: Before / Now / Changes, a line
/// saying what changed, the canvas, and under it the list of changes, each one taking the canvas
/// to its node.
class ShaderGraphView final : public QWidget {
    Q_OBJECT
public:
    explicit ShaderGraphView(QWidget *parent = nullptr);

    /// Shows the two versions' texts; an empty one is a side that does not exist (a new or a
    /// deleted graph). Reading happens off the interface thread.
    void showGraphs(const QByteArray &before, const QByteArray &after);
    /// Asset files by their id (UnityMaterials::assetsByGuid), for naming textures; may come later.
    void setAssets(const QHash<QString, QString> &assets);

    /// The canvas zoom; 0 while there is no graph on screen.
    qreal currentZoom() const;
    /// Zooms the canvas; 0 fits.
    void setZoom(qreal zoom);
    /// Puts the Viewer's shared zoom controls at the right end of the toolbar.
    void setZoomControls(QWidget *controls);

signals:
    void zoomChanged();

private:
    /// What a graph read off the interface thread brings back.
    struct Read {
        core::ShaderGraph before;
        core::ShaderGraph now;
        core::ShaderGraph combined;
        core::ShaderGraphChanges changes;
    };
    /// Shows `read` once it has arrived, if it is still the latest.
    void present(const Read &read, int generation);
    /// Draws the chosen side, or the changes, on the canvas.
    void showMode(bool keepView);
    /// Fills the line of totals and the list of changes.
    void fillChanges();
    /// The name a node has in the list: its title, or its kind when it has none.
    QString nodeName(const core::ShaderGraphNode &node) const;
    /// "B was 2, now 3", one per field; "was 2, now 3" when the field is named like `owner`, the
    /// node or property it belongs to.
    QString fieldText(const core::ShaderGraphFieldChange &field, const QString &owner) const;
    /// A value as the list shows it: a texture's file name for its id, else the value itself.
    QString valueText(const QString &value) const;

    SegmentedToggle *m_mode;
    QHBoxLayout *m_buttons;
    QLabel *m_summary;
    QLabel *m_message;          ///< instead of the canvas when the text is not a graph GitEase reads
    ShaderGraphCanvas *m_canvas;
    QListWidget *m_list;
    Read m_read;
    QHash<QString, QString> m_assets;
    int m_generation = 0;
    bool m_hasBefore = false;
    bool m_hasNow = false;
};

} // namespace gitease::ui
