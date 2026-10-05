#include "ui/components/PanelSurface.h"

#include "ui/theme/Theme.h"

#include <QPainter>

namespace gitease::ui {

PanelSurface::PanelSurface(const QString &fillToken, Qt::Edge edge, QWidget *parent)
    : QWidget(parent)
    , m_fill(fillToken)
    , m_edge(edge)
{
    connect(&Theme::instance(), &Theme::changed, this, QOverload<>::of(&QWidget::update));
}

void PanelSurface::setEdge(Qt::Edge edge)
{
    m_edge = edge;
    update();
}

void PanelSurface::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    paintPanelSurface(painter, rect(), m_fill, m_edge);
}

void paintPanelSurface(QPainter &painter, const QRect &rect, const QString &fillToken, Qt::Edge edge)
{
    painter.fillRect(rect, themeColor(fillToken));
    painter.setPen(themeColor(QStringLiteral("color.line.subtle")));
    switch (edge) {
    case Qt::LeftEdge:
        painter.drawLine(rect.topLeft(), rect.bottomLeft());
        break;
    case Qt::RightEdge:
        painter.drawLine(rect.topRight(), rect.bottomRight());
        break;
    case Qt::TopEdge:
        painter.drawLine(rect.topLeft(), rect.topRight());
        break;
    case Qt::BottomEdge:
        painter.drawLine(rect.bottomLeft(), rect.bottomRight());
        break;
    }
}

} // namespace gitease::ui
