#include "ui/components/Skeleton.h"

#include "ui/theme/Motion.h"
#include "ui/theme/Theme.h"

#include <QAbstractScrollArea>
#include <QAccessible>
#include <QEvent>
#include <QListView>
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
        if (m_follow)
            setGeometry(m_follow->rect());
        show();
        raise();
        if (Motion::enabled())
            m_breath->start();
    });
    m_breath->setInterval(kBreathFrameMs);
    connect(m_breath, &QTimer::timeout, this, QOverload<>::of(&QWidget::update));
    m_follow = list ? list->viewport() : nullptr;
    if (m_follow)
        m_follow->installEventFilter(this);
    hide();
}

Skeleton *Skeleton::covering(Shape shape, QWidget *cover)
{
    auto *skeleton = new Skeleton(shape, cover);
    skeleton->m_follow = cover;
    cover->installEventFilter(skeleton);
    return skeleton;
}

void Skeleton::alsoOver(QListView *grid)
{
    m_twin = new Skeleton(Shape::FileTiles, this, grid);
}

void Skeleton::start(const QString &what)
{
    if (m_twin)
        m_twin->start(what);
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
    if (m_twin)
        m_twin->stop();
    m_loading = false;
    m_delay->stop();
    m_breath->stop();
    hide();
}

bool Skeleton::eventFilter(QObject *watched, QEvent *event)
{
    if (m_follow && watched == m_follow && m_loading
        && (event->type() == QEvent::Resize || event->type() == QEvent::Show || event->type() == QEvent::LayoutRequest)) {
        setGeometry(m_follow->rect());
        raise();
    }
    return QWidget::eventFilter(watched, event);
}

void Skeleton::paintCards(QPainter &painter)
{
    const Theme &theme = Theme::instance();
    QWidget *under = m_follow ? m_follow : parentWidget();
    painter.fillRect(rect(), under ? under->palette().color(under->backgroundRole()) : theme.color(QStringLiteral("color.bg.base")));
    const int pad = themeSpace(QStringLiteral("sm"));
    const qreal bar = pad;
    const qreal radius = theme.radius(QStringLiteral("sm"));
    const int card = theme.size(QStringLiteral("row.card"), 44);
    if (m_shape == Shape::Graph) {
        const qreal cardWidth = std::min<qreal>(272, width() * 0.6);
        const qreal cardHeight = 84;
        const qreal left = (width() - cardWidth) / 2;
        for (qreal top = height() * 0.2; top + cardHeight < height(); top += cardHeight + 2 * pad) {
            paintSkeleton(painter, QRectF(left, top, cardWidth, cardHeight), 0);
            painter.setOpacity(0.8);
            paintSkeleton(painter, QRectF(left + 2 * pad, top + 2 * pad, cardWidth * 0.6, bar), bar / 2);
            paintSkeleton(painter, QRectF(left + 2 * pad, top + cardHeight - 3 * pad, cardWidth * 0.3, bar), bar / 2);
            painter.setOpacity(1.0);
        }
        return;
    }
    const int avatar = theme.size(QStringLiteral("avatar.sm"), 20);
    const int indent = avatar + 2 * pad;
    qreal top = pad;
    for (int group = 0; top < height(); ++group) {
        paintSkeleton(painter, QRectF(pad, top, avatar, avatar), avatar * 0.28);
        paintSkeleton(painter, QRectF(indent, top + (avatar - bar) / 2, width() * 0.35, bar), bar / 2);
        top += avatar + pad;
        for (int i = 0; i < 2 + group % 2 && top < height(); ++i, top += card + pad) {
            paintSkeleton(painter, QRectF(pad + avatar / 2.0 - 3, top + card / 2.0 - 3, 6, 6), 1.5);
            paintSkeleton(painter, QRectF(indent, top, width() - indent - pad, card), radius);
            painter.setOpacity(0.8);
            paintSkeleton(painter, QRectF(indent + pad, top + (card - bar) / 2, (width() - indent) * (0.4 + 0.1 * ((i + group) % 3)), bar), bar / 2);
            painter.setOpacity(1.0);
        }
        top += pad;
    }
}

void Skeleton::paintActivity(QPainter &painter)
{
    const Theme &theme = Theme::instance();
    QWidget *under = m_follow ? m_follow : parentWidget();
    painter.fillRect(rect(), under ? under->palette().color(under->backgroundRole()) : theme.color(QStringLiteral("color.bg.base")));
    const int pad = themeSpace(QStringLiteral("md"));
    const qreal radius = theme.radius(QStringLiteral("md"));
    const qreal chart = std::min<qreal>(240, height() * 0.4);
    const qreal wide = (width() - pad) * 0.6;
    paintSkeleton(painter, QRectF(0, 0, wide, chart), radius);
    paintSkeleton(painter, QRectF(wide + pad, 0, width() - wide - pad, chart), radius);
    const qreal row = 52;
    for (qreal top = chart + 3 * pad; top + row <= height(); top += row + theme.size(QStringLiteral("rowGap"), 2))
        paintSkeleton(painter, QRectF(0, top, wide, row), theme.radius(QStringLiteral("sm")));
}

void Skeleton::paintDetails(QPainter &painter)
{
    const Theme &theme = Theme::instance();
    QWidget *under = m_follow ? m_follow : parentWidget();
    painter.fillRect(rect(), under ? under->palette().color(under->backgroundRole()) : theme.color(QStringLiteral("color.bg.base")));
    const int pad = themeSpace(QStringLiteral("sm"));
    const qreal bar = pad;
    const qreal radius = theme.radius(QStringLiteral("sm"));
    const qreal cardRadius = theme.radius(QStringLiteral("md"));
    const int avatar = theme.size(QStringLiteral("avatar.sm"), 20);
    const int row = theme.size(QStringLiteral("row.file"), 32);
    const qreal full = width();
    qreal top = pad;
    paintSkeleton(painter, QRectF(0, top, full * 0.45, 2 * bar), bar);
    top += 2 * bar + 2 * pad;
    paintSkeleton(painter, QRectF(0, top, avatar, avatar), avatar * 0.28);
    paintSkeleton(painter, QRectF(avatar + pad, top + (avatar - bar) / 2, full * 0.3, bar), bar / 2);
    top += avatar + 2 * pad;
    const qreal description = 4 * bar + 3 * pad;
    paintSkeleton(painter, QRectF(0, top, full, description), cardRadius);
    painter.setOpacity(0.8);
    for (int i = 0; i < 3; ++i)
        paintSkeleton(painter, QRectF(2 * pad, top + 2 * pad + i * (bar + pad / 2.0), (full - 4 * pad) * (0.6 - 0.15 * i), bar), bar / 2);
    painter.setOpacity(1.0);
    top += description + 2 * pad;
    qreal left = 0;
    for (const qreal share : {0.11, 0.1, 0.13, 0.09, 0.14}) {
        const qreal pill = std::max<qreal>(4 * bar, full * share);
        if (left + pill > full)
            break;
        paintSkeleton(painter, QRectF(left, top, pill, row - pad), radius);
        left += pill + pad;
    }
    top += row + 2 * pad;
    paintSkeleton(painter, QRectF(0, top, full * 0.65, row - pad), radius);
    top += row + pad;
    const int icon = row - 2 * pad;
    for (int i = 0; top + row <= height(); ++i, top += row + pad / 2) {
        const QRectF card(0, top, full, row);
        paintSkeleton(painter, card, radius);
        painter.setOpacity(0.8);
        paintSkeleton(painter, QRectF(pad + (i % 3 == 0 ? 0 : 2 * pad), top + pad, icon, icon), radius);
        paintSkeleton(painter, QRectF(2 * pad + icon + (i % 3 == 0 ? 0 : 2 * pad), card.center().y() - bar / 2,
                                      full * (0.2 + 0.05 * ((i * 7) % 5)), bar), bar / 2);
        painter.setOpacity(1.0);
    }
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
    if (m_shape == Shape::Snapshots || m_shape == Shape::Graph) {
        paintCards(painter);
        return;
    }
    if (m_shape == Shape::Details) {
        paintDetails(painter);
        return;
    }
    if (m_shape == Shape::Activity) {
        paintActivity(painter);
        return;
    }
    if (m_shape == Shape::FileTiles) {
        const auto *grid = qobject_cast<const QListView *>(m_list);
        const QSize cell = grid && grid->gridSize().isValid() ? grid->gridSize() : QSize(120, 140);
        const int spacing = grid ? grid->spacing() : gap;
        const int columns = std::max(1, (width() - spacing) / std::max(1, cell.width()));
        for (int i = 0, top = spacing; top + cell.height() <= height() + cell.height() / 2; top += cell.height()) {
            for (int column = 0; column < columns; ++column, ++i) {
                const QRectF tile(spacing + column * cell.width(), top, cell.width() - spacing, cell.height() - spacing);
                paintSkeleton(painter, tile, radius);
                painter.setOpacity(0.8);
                const qreal side = tile.width() - 2 * pad;
                paintSkeleton(painter, QRectF(tile.left() + pad, tile.top() + pad, side, std::min(side, tile.height() - 4 * pad - bar)), radius);
                paintSkeleton(painter, QRectF(tile.left() + pad, tile.bottom() - pad - bar, side * (0.5 + 0.1 * ((i * 7) % 4)), bar), barRadius);
                painter.setOpacity(1.0);
            }
        }
        return;
    }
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
