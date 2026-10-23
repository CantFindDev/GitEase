#include "ui/tutorial/TourOverlay.h"

#include "core/i18n/Localization.h"
#include "ui/components/Buttons.h"
#include "ui/components/FlowLayout.h"
#include "ui/components/Paint.h"
#include "ui/theme/Mascot.h"
#include "ui/theme/Theme.h"

#include <QApplication>
#include <QEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>

namespace gitease::ui {
namespace {

/// The bubble's text column, at most this wide (at scale 1); dialog-like widths may stay literals.
constexpr int kBubbleWidth = 380;

/// The bubble's card: a raised panel with its shadow, like a popup.
class BubbleSurface final : public QWidget {
public:
    using QWidget::QWidget;

protected:
    /// Paints the raised panel the bubble's contents sit on.
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        paintRaisedPanel(painter, QRectF(rect()), raisedPanelMargin());
    }
};

/// A label that wraps, in `font` and the theme colour `token`.
QLabel *makeLabel(QWidget *parent, const QString &font, const QString &token, bool bold = false)
{
    auto *label = new QLabel(parent);
    QFont shown = themeFont(font);
    shown.setBold(bold);
    label->setFont(shown);
    label->setWordWrap(true);
    QPalette palette = label->palette();
    palette.setColor(QPalette::WindowText, themeColor(token));
    label->setPalette(palette);
    label->setTextInteractionFlags(Qt::NoTextInteraction);
    return label;
}

/// A ring round a control in a dialog or popup, drawn in that window: the tutorial's overlay covers only
/// the main window. It lets every click through.
class TourRing final : public QWidget {
public:
    TourRing(QWidget *target, int ring)
        : QWidget(target->window())
        , m_target(target)
        , m_ring(ring)
    {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_TranslucentBackground);
        setObjectName(QStringLiteral("gitease-tour-ring"));
        follow();
        show();
        raise();
    }

    /// Stands round the target again, wherever it is now.
    void follow()
    {
        if (!m_target)
            return;
        const int pad = themeSpace(QStringLiteral("xs"));
        const QRect area(m_target->mapTo(parentWidget(), QPoint(0, 0)), m_target->size());
        const QRect wanted = area.adjusted(-pad - m_ring, -pad - m_ring, pad + m_ring, pad + m_ring);
        if (geometry() != wanted)
            setGeometry(wanted);
        raise();
    }

    QWidget *target() const { return m_target; }

protected:
    /// Paints the ring, in the inverse of the theme's background like the overlay's.
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const QColor base = themeColor(QStringLiteral("color.bg.base"));
        QPen pen(QColor(255 - base.red(), 255 - base.green(), 255 - base.blue()), m_ring);
        painter.setPen(pen);
        const qreal radius = themeRadius(QStringLiteral("md"));
        painter.drawRoundedRect(QRectF(rect()).adjusted(m_ring / 2.0, m_ring / 2.0, -m_ring / 2.0, -m_ring / 2.0), radius, radius);
    }

private:
    QPointer<QWidget> m_target;
    int m_ring;
};

} // namespace

TourOverlay::TourOverlay(QWidget *window)
    : QWidget(window)
    , m_bubble(new BubbleSurface(this))
{
    // See-through: only the dimming is painted, never a background of its own.
    setAttribute(Qt::WA_TranslucentBackground);
    window->installEventFilter(this);
    setGeometry(window->rect());

    const int margin = raisedPanelMargin() + themeSpace(QStringLiteral("lg"));
    auto *column = new QVBoxLayout(m_bubble);
    column->setContentsMargins(margin, margin, margin, margin);
    column->setSpacing(themeSpace(QStringLiteral("sm")));

    auto *top = new QHBoxLayout;
    top->setSpacing(themeSpace(QStringLiteral("md")));
    m_mascot = new QLabel(m_bubble);
    m_mascot->setPixmap(themeMascot(MascotFace::Wink, QStringLiteral("lg")));
    m_mascot->setAlignment(Qt::AlignTop);
    auto *heading = new QVBoxLayout;
    heading->setSpacing(themeSpace(QStringLiteral("xs")));
    m_place = makeLabel(m_bubble, QStringLiteral("sm"), QStringLiteral("color.text.muted"));
    m_title = makeLabel(m_bubble, QStringLiteral("title"), QStringLiteral("color.text.primary"), true);
    heading->addWidget(m_place);
    heading->addWidget(m_title);
    top->addWidget(m_mascot, 0, Qt::AlignTop);
    top->addLayout(heading, 1);
    column->addLayout(top);

    m_body = makeLabel(m_bubble, QStringLiteral("md"), QStringLiteral("color.text.primary"));
    m_body->setTextFormat(Qt::RichText); // the words to type stand out (TourController::refresh)
    m_hint = makeLabel(m_bubble, QStringLiteral("md"), QStringLiteral("color.accent.text"), true);
    m_waiting = makeLabel(m_bubble, QStringLiteral("sm"), QStringLiteral("color.text.muted"));
    m_waiting->setText(core::L(QStringLiteral("tutorial.waiting")));
    column->addWidget(m_body);
    column->addWidget(m_hint);
    column->addWidget(m_waiting);

    m_practice = new PillButton(core::L(QStringLiteral("tutorial.goToPractice")), PillButton::Variant::Primary, m_bubble);
    column->addWidget(m_practice, 0, Qt::AlignLeft);

    // Buttons wrap rather than lose their words (FlowLayout); the way on is last.
    auto *buttons = new QWidget(m_bubble);
    auto *flow = new FlowLayout(buttons, themeSpace(QStringLiteral("xs")));
    m_skip = new PillButton(core::L(QStringLiteral("tutorial.skip")), PillButton::Variant::Ghost, buttons);
    m_next = new PillButton(core::L(QStringLiteral("tutorial.next")), PillButton::Variant::Primary, buttons);
    flow->addWidget(m_skip);
    flow->addWidget(m_next);
    column->addSpacing(themeSpace(QStringLiteral("xs")));
    column->addWidget(buttons);

    connect(m_next, &QPushButton::clicked, this, &TourOverlay::nextRequested);
    connect(m_skip, &QPushButton::clicked, this, &TourOverlay::skipRequested);
    connect(m_practice, &QPushButton::clicked, this, &TourOverlay::practiceRequested);
    m_bubble->setFixedWidth(kBubbleWidth + 2 * margin);
}

TourOverlay::~TourOverlay()
{
    for (const QPointer<QWidget> &ring : std::as_const(m_rings))
        delete ring.data();
}

void TourOverlay::hideEvent(QHideEvent *event)
{
    for (const QPointer<QWidget> &ring : std::as_const(m_rings)) {
        if (ring)
            ring->deleteLater();
    }
    m_rings.clear();
    QWidget::hideEvent(event);
}

void TourOverlay::show(const QList<QWidget *> &targets, const TourBubbleText &text)
{
    for (const QPointer<QWidget> &target : std::as_const(m_targets)) {
        if (target)
            target->removeEventFilter(this);
    }
    m_targets.clear();
    if (!text.elsewhere) {
        for (QWidget *target : targets) {
            if (!target)
                continue;
            target->installEventFilter(this);
            m_targets.append(target);
        }
    }

    m_place->setText(text.place);
    m_place->setVisible(!text.place.isEmpty());
    m_title->setText(text.title);
    m_body->setText(text.body);
    m_hint->setText(text.hint);
    m_hint->setVisible(!text.hint.isEmpty() && !text.elsewhere);
    if (!text.mascot.isNull())
        m_mascot->setPixmap(text.mascot);
    m_waiting->setVisible(text.waiting && !text.elsewhere);
    m_practice->setVisible(text.elsewhere);
    // A step that waits for something to be done moves on only by doing it: Next would leave the
    // person a step ahead of a window that never changed. Skip tutorial stays the way out.
    m_next->setVisible(!text.elsewhere && !text.waiting);
    m_next->setText(core::L(text.last ? QStringLiteral("tutorial.finish") : QStringLiteral("tutorial.next")));

    m_elsewhere = text.elsewhere;
    m_lookOnly = text.lookOnly;
    m_holes.clear();
    m_bubbleRect = QRect();
    QWidget::show();
    raise();
    follow();
    if (m_next->isVisible())
        m_next->setFocus(Qt::OtherFocusReason);
}

void TourOverlay::follow()
{
    if (!parentWidget())
        return;
    if (geometry() != parentWidget()->rect())
        setGeometry(parentWidget()->rect());
    raise();
    const QList<QRect> holes = holeRects();
    ringForeignTargets();
    placeBubble(holes, openWindows());
    const QRect bubble = m_bubble->geometry();
    if (holes == m_holes && bubble == m_bubbleRect)
        return;
    m_holes = holes;
    m_bubbleRect = bubble;
    // Clicks reach the window only through the holes; the bubble stays clickable even over one.
    // Away from the practice project only the bubble is there, so other projects stay usable.
    // The hole's outer edge, as wide as the ring, stays the overlay's own so the ring can be drawn there.
    QRegion held(m_elsewhere ? QRect() : rect());
    const int ring = ringWidth();
    for (const QRect &hole : m_lookOnly ? QList<QRect>() : holes)
        held -= QRegion(holeShape(hole.adjusted(ring, ring, -ring, -ring)).toFillPolygon().toPolygon());
    setMask(held | QRegion(bubble));
    update();
}

QPainterPath TourOverlay::holeShape(const QRect &hole)
{
    QPainterPath shape;
    const qreal radius = themeRadius(QStringLiteral("md"));
    shape.addRoundedRect(QRectF(hole), radius, radius);
    return shape;
}

void TourOverlay::paintEvent(QPaintEvent *)
{
    if (m_elsewhere)
        return;
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    QColor scrim = themeColor(QStringLiteral("color.backdrop.black"));
    scrim.setAlphaF(float(Theme::instance().alpha(QStringLiteral("elevation.tour.scrimAlpha"), 0.6)));
    QPainterPath shade;
    shade.addRect(QRectF(rect()));
    for (const QRect &hole : std::as_const(m_holes))
        shade = shade.subtracted(holeShape(hole));
    painter.fillPath(shade, scrim);
    // The ring runs round the inside of the hole in the inverse of the theme's own background, so it
    // stands out on every theme, the shipped ones and any made in the theme editor.
    const int ring = ringWidth();
    const QColor base = themeColor(QStringLiteral("color.bg.base"));
    const QColor inverse(255 - base.red(), 255 - base.green(), 255 - base.blue());
    for (const QRect &hole : std::as_const(m_holes)) {
        const QPainterPath band = holeShape(hole).subtracted(holeShape(hole.adjusted(ring, ring, -ring, -ring)));
        painter.fillPath(band, inverse);
    }
}

int TourOverlay::ringWidth()
{
    return std::max(2, themeSpace(QStringLiteral("xs")) / 2);
}

bool TourOverlay::eventFilter(QObject *watched, QEvent *event)
{
    switch (event->type()) {
    case QEvent::MouseButtonRelease:
        if (watched != parentWidget())
            emit targetClicked();
        break;
    case QEvent::Resize:
    case QEvent::Move:
    case QEvent::Show:
    case QEvent::Hide:
        // Once the event is through: a target's window may be in the middle of showing or hiding.
        if (!m_followQueued) {
            m_followQueued = true;
            QTimer::singleShot(0, this, [this] {
                m_followQueued = false;
                if (isVisible())
                    follow();
            });
        }
        break;
    default:
        break;
    }
    return QWidget::eventFilter(watched, event);
}

QList<QRect> TourOverlay::holeRects() const
{
    QList<QRect> holes;
    const int pad = themeSpace(QStringLiteral("xs"));
    for (const QPointer<QWidget> &target : m_targets) {
        if (!target || !target->isVisible() || target->window() != window())
            continue;
        const QRect area(target->mapTo(parentWidget(), QPoint(0, 0)), target->size());
        const QRect hole = area.adjusted(-pad, -pad, pad, pad).intersected(rect().adjusted(pad, pad, -pad, -pad));
        if (!hole.isEmpty())
            holes.append(hole);
    }
    return holes;
}

QList<QRect> TourOverlay::openWindows() const
{
    QList<QRect> open;
    if (!parentWidget())
        return open;
    QWidget *window = parentWidget()->window();
    for (QWidget *top : QApplication::topLevelWidgets()) {
        if (top == window || !top->isVisible() || !(top->isModal() || top->windowType() == Qt::Popup || top->windowType() == Qt::Dialog))
            continue;
        const QRect global = top->frameGeometry();
        const QRect local(mapFromGlobal(global.topLeft()), global.size());
        if (local.intersects(rect()))
            open.append(local);
    }
    return open;
}

void TourOverlay::ringForeignTargets()
{
    QList<QWidget *> foreign;
    for (const QPointer<QWidget> &target : std::as_const(m_targets)) {
        if (target && target->isVisible() && parentWidget() && target->window() != parentWidget()->window())
            foreign.append(target);
    }
    for (qsizetype index = m_rings.size() - 1; index >= 0; --index) {
        auto *ring = static_cast<TourRing *>(m_rings[index].data());
        if (!ring || !foreign.contains(ring->target()) || isHidden()) {
            // Later: this may run while Qt is going through the ring's window's children (hiding a popup).
            if (ring) {
                ring->hide();
                ring->deleteLater();
            }
            m_rings.removeAt(index);
            continue;
        }
        ring->follow();
        foreign.removeAll(ring->target());
    }
    if (isHidden())
        return;
    for (QWidget *target : std::as_const(foreign))
        m_rings.append(new TourRing(target, ringWidth()));
}

void TourOverlay::placeBubble(const QList<QRect> &holes, const QList<QRect> &keepClear)
{
    const int gap = themeSpace(QStringLiteral("md"));
    const int width = m_bubble->width();
    QLayout *layout = m_bubble->layout();
    m_bubble->resize(width, layout->hasHeightForWidth() ? layout->heightForWidth(width) : layout->sizeHint().height());
    const QSize bubble = m_bubble->size();
    const QRect room = rect().adjusted(gap, gap, -gap, -gap);
    const auto fit = [&](QPoint at) {
        at.setX(std::clamp(at.x(), room.left(), std::max(room.left(), room.right() - bubble.width())));
        at.setY(std::clamp(at.y(), room.top(), std::max(room.top(), room.bottom() - bubble.height())));
        return QRect(at, bubble);
    };
    // How much of the holes a bubble at `place` would cover; a dialog over the window counts for more,
    // since a bubble behind it can't be read.
    const auto covered = [&holes, &keepClear](const QRect &place) {
        qint64 area = 0;
        for (const QRect &hole : holes) {
            const QRect both = hole.intersected(place);
            area += qint64(both.width()) * both.height();
        }
        for (const QRect &open : keepClear) {
            const QRect both = open.intersected(place);
            area += 4 * qint64(both.width()) * both.height();
        }
        return area;
    };
    QRect best = fit(room.center() - QPoint(bubble.width() / 2, bubble.height() / 2));
    if (holes.isEmpty() && !keepClear.isEmpty()) {
        const QList<QRect> corners{fit(room.bottomLeft() - QPoint(0, bubble.height())), fit(room.bottomRight() - QPoint(bubble.width(), bubble.height())),
                                   fit(room.topLeft()), fit(room.topRight() - QPoint(bubble.width(), 0))};
        for (const QRect &place : corners) {
            if (covered(place) < covered(best))
                best = place;
        }
    } else if (!holes.isEmpty()) {
        // Beside the first hole where it fits; otherwise whichever place covers the holes least.
        const QRect hole = holes.first();
        const int middleY = hole.center().y() - bubble.height() / 2;
        const int middleX = hole.center().x() - bubble.width() / 2;
        const QList<QRect> places{fit({hole.right() + gap, middleY}), fit({hole.left() - gap - bubble.width(), middleY}),
                                  fit({middleX, hole.bottom() + gap}), fit({middleX, hole.top() - gap - bubble.height()}),
                                  fit(room.bottomLeft() - QPoint(0, bubble.height())), fit(room.bottomRight() - QPoint(bubble.width(), bubble.height())),
                                  fit(room.topLeft()), fit(room.topRight() - QPoint(bubble.width(), 0))};
        best = places.first();
        for (const QRect &place : places) {
            if (covered(place) < covered(best))
                best = place;
        }
    }
    m_bubble->move(best.topLeft());
    m_bubble->show();
    m_bubble->raise();
}

} // namespace gitease::ui
