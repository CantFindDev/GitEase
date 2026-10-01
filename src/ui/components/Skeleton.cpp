#include "ui/components/Skeleton.h"

#include "ui/theme/Motion.h"
#include "ui/theme/Theme.h"

#include <QAbstractScrollArea>
#include <QAccessible>
#include <QEvent>
#include <QPainter>
#include <QTime>
#include <QTimer>

#include <cmath>
#include <numbers>

namespace gitease::ui {
namespace {

/// How long a load may take before its skeleton shows, so fast loads never flash.
constexpr int kShowAfterMs = 150;
/// One breath of the skeleton's fill, in and out.
constexpr int kBreathMs = 1600;
/// How often a breathing skeleton repaints.
constexpr int kBreathFrameMs = 50;
/// How many file rows a list skeleton draws at most.
constexpr int kMaxRows = 14;

} // namespace

QColor skeletonColor()
{
    QColor color = Theme::instance().color(QStringLiteral("color.bg.panel"));
    qreal alpha = 0.6;
    if (Motion::enabled()) {
        const qreal phase = qreal(QTime::currentTime().msecsSinceStartOfDay() % kBreathMs) / kBreathMs;
        alpha = 0.45 + 0.3 * (0.5 - 0.5 * std::cos(phase * 2 * std::numbers::pi));
    }
    color.setAlphaF(float(alpha));
    return color;
}

void paintSkeleton(QPainter &painter, const QRectF &rect, qreal radius)
{
    painter.setPen(Qt::NoPen);
    painter.setBrush(skeletonColor());
    painter.drawRoundedRect(rect, radius, radius);
}

Skeleton::Skeleton(Shape shape, QWidget *parent, QAbstractScrollArea *list)
    : QWidget(list ? list->viewport() : parent)
    , m_shape(shape)
    , m_list(list)
    , m_delay(new QTimer(this))
    , m_breath(new QTimer(this))
{
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setFocusPolicy(Qt::NoFocus);
    m_delay->setSingleShot(true);
    m_delay->setInterval(kShowAfterMs);
    connect(m_delay, &QTimer::timeout, this, [this] {
        if (!m_loading)
            return;
        if (m_list)
            setGeometry(m_list->viewport()->rect());
        show();
        raise();
        if (Motion::enabled())
            m_breath->start();
    });
    m_breath->setInterval(kBreathFrameMs);
    connect(m_breath, &QTimer::timeout, this, QOverload<>::of(&QWidget::update));
    if (m_list)
        m_list->viewport()->installEventFilter(this);
    hide();
}

void Skeleton::start(const QString &what)
{
    if (m_loading)
        return;
    m_loading = true;
    setAccessibleName(what);
    QAccessibleEvent announce(this, QAccessible::NameChanged);
    QAccessible::updateAccessibility(&announce);
    m_delay->start();
}

void Skeleton::stop()
{
    m_loading = false;
    m_delay->stop();
    m_breath->stop();
    hide();
}

bool Skeleton::eventFilter(QObject *watched, QEvent *event)
{
    if (m_list && watched == m_list->viewport() && event->type() == QEvent::Resize && isVisible())
        setGeometry(m_list->viewport()->rect());
    return QWidget::eventFilter(watched, event);
}

void Skeleton::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const Theme &theme = Theme::instance();
    const qreal radius = theme.radius(QStringLiteral("sm"));
    const int gap = theme.size(QStringLiteral("rowGap"), 2);
    const int pad = themeSpace(QStringLiteral("sm"));
    const qreal bar = pad;
    const qreal barRadius = bar / 2;
    const qreal shortBar = theme.size(QStringLiteral("column.size"), 96) / 2.0;
    if (m_shape == Shape::FileRows) {
        const int row = theme.size(QStringLiteral("row.file"), 32);
        const int icon = row - 2 * pad;
        for (int i = 0, top = gap; i < kMaxRows && top + row <= height(); ++i, top += row + gap) {
            const QRectF card(0, top, width(), row);
            paintSkeleton(painter, card, radius);
            painter.setOpacity(0.8);
            paintSkeleton(painter, QRectF(card.left() + pad, card.top() + pad, icon, icon), radius);
            const qreal nameWidth = card.width() * (0.25 + 0.05 * ((i * 7) % 5));
            paintSkeleton(painter, QRectF(card.left() + 2 * pad + icon, card.center().y() - bar / 2, nameWidth, bar), barRadius);
            paintSkeleton(painter, QRectF(card.right() - pad - shortBar, card.center().y() - bar / 2, shortBar, bar), barRadius);
            painter.setOpacity(1.0);
        }
        return;
    }
    const qreal detailsHeight = 4 * (theme.size(QStringLiteral("row.file"), 32) / 2.0) + pad;
    const QRectF canvas(pad, pad, width() - 2 * pad, std::max<qreal>(0, height() - detailsHeight - 3 * pad));
    paintSkeleton(painter, canvas, theme.radius(QStringLiteral("md")));
    qreal top = canvas.bottom() + 2 * pad;
    const qreal valueLeft = pad + shortBar + 2 * pad;
    for (const qreal share : {0.25, 0.4, 0.33, 0.2}) {
        paintSkeleton(painter, QRectF(pad, top, shortBar, bar), barRadius);
        paintSkeleton(painter, QRectF(valueLeft, top, (width() - pad - valueLeft) * share, bar), barRadius);
        top += 2 * bar;
    }
}

} // namespace gitease::ui
