#pragma once

#include <QWidget>

namespace gitease::ui {

/// A region on a surface colour of its own with a line along one edge, so the window reads as
/// layers (the rail beside the workspace, the tab strip over it) rather than one flat sheet.
class PanelSurface final : public QWidget {
public:
    /// `fillToken` is the surface colour; `edge` is the side that gets the line.
    PanelSurface(const QString &fillToken, Qt::Edge edge, QWidget *parent = nullptr);
    /// Moves the line to another side, e.g. the rail's when it moves to the right of the window.
    void setEdge(Qt::Edge edge);

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QString m_fill;
    Qt::Edge m_edge;
};

/// Paints `rect` in `fillToken` with a line along its `edge`; the shared look of PanelSurface for
/// widgets that cannot be one.
void paintPanelSurface(QPainter &painter, const QRect &rect, const QString &fillToken, Qt::Edge edge);

} // namespace gitease::ui
