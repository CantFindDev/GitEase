#include "ui/tutorial/TourOverlay.h"

#include "core/i18n/Localization.h"
#include "ui/components/Buttons.h"
#include "ui/components/FlowLayout.h"
#include "ui/components/Paint.h"
#include "ui/theme/Mascot.h"
#include "ui/theme/Theme.h"
#include "ui/tutorial/TypeOut.h"

#include <QApplication>
#include <QEasingCurve>
#include <QEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QTimer>
#include <QVariantAnimation>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace gitease::ui {
namespace {

/// The bubble's text column, at most this wide (at scale 1); dialog-like widths may stay literals.
constexpr int kBubbleWidth = 380;
/// How long the spotlight takes to glide from one step's controls to the next one's.
constexpr int kGlideMs = 300;

/// `value` on the pixel grid of a screen with `ratio` device pixels to a point, so edges land on whole pixels.
qreal onGrid(qreal value, qreal ratio)
{
    return std::round(value * ratio) / ratio;
}

/// `rect` with its edges on the pixel grid of a screen with `ratio` device pixels to a point.
QRectF onGrid(const QRectF &rect, qreal ratio)
{
    return QRectF(QPointF(onGrid(rect.left(), ratio), onGrid(rect.top(), ratio)),
                  QPointF(onGrid(rect.right(), ratio), onGrid(rect.bottom(), ratio)));
}

/// The ring's colour: the inverse of the theme's own background, so it stands out on every theme, the
/// shipped ones and any made in the theme editor.
QColor ringColor()
{
    const QColor base = themeColor(QStringLiteral("color.bg.base"));
    return QColor(255 - base.red(), 255 - base.green(), 255 - base.blue());
}

/// The corner radius of a hole's outer edge: the controls' own radius plus the ring, so the ring's inner
/// edge follows the controls' corners.
qreal outerRadius(int ring)
{
    return themeRadius(QStringLiteral("md")) + ring;
}

/// Strokes the ring inside `outer` (already on the pixel grid) with `painter`, `ring` wide: the pen runs
/// half its width inside the edge, so neither side of it is cut off.
void strokeRing(QPainter &painter, const QRectF &outer, qreal ring)
{
    const qreal half = ring / 2.0;
    const qreal radius = std::max<qreal>(0, outerRadius(int(std::lround(ring))) - half);
    QPainterPath path;
    path.addRoundedRect(outer.adjusted(half, half, -half, -half), radius, radius);
    QPen pen(ringColor(), ring);
    pen.setJoinStyle(Qt::RoundJoin);
    painter.setPen(pen);
    painter.setBrush(Qt::NoBrush);
    painter.drawPath(path);
}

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
        const int pad = themeSpace(QStringLiteral("xs")) / 2 + m_ring;
        const QRect area(m_target->mapTo(parentWidget(), QPoint(0, 0)), m_target->size());
        const QRect wanted = area.adjusted(-pad, -pad, pad, pad);
        if (geometry() != wanted)
            setGeometry(wanted);
        raise();
    }

    QWidget *target() const { return m_target; }

protected:
    /// Paints the ring, like the overlay's.
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const qreal ratio = devicePixelRatioF();
        strokeRing(painter, onGrid(QRectF(rect()), ratio), std::max(1.0 / ratio, onGrid(m_ring, ratio)));
    }

private:
    QPointer<QWidget> m_target;
    int m_ring;
};

} // namespace

TourOverlay::TourOverlay(QWidget *window)
    : QWidget(window)
    , m_glide(new QVariantAnimation(this))
    , m_typing(new TypeOut(this))
    , m_bubble(new BubbleSurface(this))
{
    // See-through: only the dimming is painted, never a background of its own.
    setAttribute(Qt::WA_TranslucentBackground);
    // Over the window, not part of it: a click on the bubble leaves the floating Content Viewer open.
    setProperty("giteaseFloatsOver", true);
    window->installEventFilter(this);
    setGeometry(window->rect());

    m_glide->setDuration(kGlideMs);
    m_glide->setEasingCurve(QEasingCurve::InOutCubic);
    m_glide->setStartValue(0.0);
    m_glide->setEndValue(1.0);
    connect(m_glide, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) {
        const qreal done = value.toReal();
        m_holes.clear();
        for (qsizetype index = 0; index < m_toHoles.size(); ++index) {
            const QRectF &to = m_toHoles.at(index);
            // A hole the last step didn't have grows out of its first one, or out of its own middle.
            const QRectF from = index < m_fromHoles.size() ? m_fromHoles.at(index)
                                : m_fromHoles.isEmpty()    ? QRectF(to.center(), QSizeF())
                                                           : m_fromHoles.first();
            m_holes.append(QRectF(from.left() + (to.left() - from.left()) * done, from.top() + (to.top() - from.top()) * done,
                                  from.width() + (to.width() - from.width()) * done,
                                  from.height() + (to.height() - from.height()) * done));
        }
        update();
    });
    connect(m_glide, &QVariantAnimation::finished, this, [this] {
        m_holes = m_toHoles;
        updateMask();
        update();
    });
    connect(m_typing, &TypeOut::finished, this, &TourOverlay::becomeReady);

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
    m_body->setTextFormat(Qt::RichText); // the words to type stand out (bodyHtml)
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

    // A click on the bubble's words shows the rest of them at once.
    for (QWidget *part : {static_cast<QWidget *>(m_bubble), static_cast<QWidget *>(m_mascot), static_cast<QWidget *>(m_place),
                          static_cast<QWidget *>(m_title), static_cast<QWidget *>(m_body), static_cast<QWidget *>(m_hint),
                          static_cast<QWidget *>(m_waiting), buttons})
        part->installEventFilter(this);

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

    // A new step's words type out; the same step shown again (a hint, a dialog opening) keeps its place.
    const bool newWords = text.place != m_place->text() || text.title != m_title->text() || text.body != m_bodyText
                          || text.emphasis != m_emphasis || text.elsewhere != m_elsewhere;
    m_place->setText(text.place);
    m_place->setVisible(!text.place.isEmpty());
    m_title->setText(text.title);
    m_hint->setText(text.hint);
    m_hint->setVisible(!text.hint.isEmpty() && !text.elsewhere);
    if (!text.mascot.isNull())
        m_mascot->setPixmap(text.mascot);
    m_waiting->setVisible(text.waiting && !text.elsewhere);
    m_practice->setVisible(text.elsewhere);
    m_next->setText(core::L(text.last ? QStringLiteral("tutorial.finish") : QStringLiteral("tutorial.next")));

    m_elsewhere = text.elsewhere;
    m_lookOnly = text.lookOnly;
    // A step that waits for something to be done moves on only by doing it: Next would leave the
    // person a step ahead of a window that never changed. Skip tutorial stays the way out.
    m_nextWanted = !text.elsewhere && !text.waiting;
    if (newWords) {
        m_bodyText = text.body;
        m_emphasis = text.emphasis;
        m_ready = false;
        m_glideNext = true;
        m_next->setVisible(false);
        m_typing->start(m_bodyText, [this](const QString &shown) { m_body->setText(bodyHtml(shown.size())); });
    } else {
        m_next->setVisible(m_ready && m_nextWanted);
    }
    QWidget::show();
    raise();
    follow();
}

bool TourOverlay::isTyping() const
{
    return m_typing->isRunning();
}

void TourOverlay::finishTyping()
{
    m_typing->finish();
}

void TourOverlay::becomeReady()
{
    m_ready = true;
    m_next->setVisible(m_nextWanted);
    if (m_next->isVisible())
        m_next->setFocus(Qt::OtherFocusReason);
    follow();
    emit ready();
}

QString TourOverlay::bodyHtml(qsizetype shown) const
{
    // Everything escaped; the words to stand out in bold in the accent colour; what isn't typed yet
    // there but unseen, so the lines break where they will at the end.
    const qsizetype from = m_emphasis.isEmpty() ? -1 : m_bodyText.indexOf(m_emphasis);
    const qsizetype to = from < 0 ? -1 : from + m_emphasis.size();
    const QString accent = themeColor(QStringLiteral("color.accent.text")).name();
    QString html;
    const auto add = [&](qsizetype start, qsizetype end, bool seen) {
        if (end <= start)
            return;
        QString part = m_bodyText.mid(start, end - start).toHtmlEscaped();
        part.replace(QLatin1Char('\n'), QStringLiteral("<br>"));
        const bool strong = from >= 0 && start >= from && end <= to;
        QString style;
        if (strong && seen)
            style = QStringLiteral("color:%1").arg(accent);
        else if (!seen)
            style = QStringLiteral("color:transparent");
        if (strong)
            part = QStringLiteral("<b>%1</b>").arg(part);
        html += style.isEmpty() ? part : QStringLiteral("<span style=\"%1\">%2</span>").arg(style, part);
    };
    // The text in pieces at the emphasis's edges and at `shown`: each piece is one look.
    QList<qsizetype> cuts{0, m_bodyText.size(), std::clamp<qsizetype>(shown, 0, m_bodyText.size())};
    if (from >= 0)
        cuts << from << to;
    std::sort(cuts.begin(), cuts.end());
    cuts.erase(std::unique(cuts.begin(), cuts.end()), cuts.end());
    for (qsizetype index = 0; index + 1 < cuts.size(); ++index)
        add(cuts.at(index), cuts.at(index + 1), cuts.at(index + 1) <= shown);
    return html;
}

void TourOverlay::follow()
{
    if (!parentWidget())
        return;
    if (geometry() != parentWidget()->rect())
        setGeometry(parentWidget()->rect());
    raise();
    const QList<QRect> wanted = holeRects();
    ringForeignTargets();
    // The spotlight glides to a new step's controls while its words type out; they open once shown.
    placeBubble(wanted, openWindows());
    QList<QRectF> holes;
    for (const QRect &hole : wanted)
        holes.append(QRectF(hole));
    if (m_glideNext) {
        m_glideNext = false;
        glideTo(holes);
    } else if (m_glide->state() == QAbstractAnimation::Running) {
        m_toHoles = holes; // the controls moved on the way: the glide ends where they are now
    } else if (holes != m_holes) {
        m_holes = holes;
        update();
    }
    updateMask();
}

void TourOverlay::glideTo(const QList<QRectF> &holes)
{
    m_glide->stop();
    m_fromHoles = m_holes;
    m_toHoles = holes;
    if (m_fromHoles == m_toHoles || m_elsewhere) {
        m_holes = m_toHoles;
        update();
        return;
    }
    m_glide->start();
}

void TourOverlay::updateMask()
{
    // Clicks reach the window only through the holes, once the words are shown and the spotlight got
    // there; the bubble stays clickable even over one. Away from the practice project only the bubble is
    // there, so other projects stay usable. The hole's edge, a pixel past the ring, stays the overlay's
    // own: a mask is cut in whole pixels, and there it never meets the ring's smoothed edge.
    QRegion held(m_elsewhere ? QRect() : rect());
    const bool open = m_ready && !m_lookOnly && m_glide->state() != QAbstractAnimation::Running;
    const int inset = ringWidth() + 1;
    for (const QRectF &hole : open ? m_holes : QList<QRectF>())
        held -= QRegion(holeShape(hole.adjusted(inset, inset, -inset, -inset)).toFillPolygon().toPolygon());
    held |= QRegion(m_bubble->geometry());
    if (held == m_mask)
        return;
    m_mask = held;
    setMask(held);
    update();
}

QPainterPath TourOverlay::holeShape(const QRectF &hole) const
{
    QPainterPath shape;
    const qreal radius = std::max<qreal>(0, std::min({outerRadius(ringWidth()), hole.width() / 2, hole.height() / 2}));
    shape.addRoundedRect(onGrid(hole, devicePixelRatioF()), radius, radius);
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
    for (const QRectF &hole : std::as_const(m_holes))
        shade = shade.subtracted(holeShape(hole));
    painter.fillPath(shade, scrim);
    // The ring runs round the inside of each hole, on whole device pixels at every scale.
    const qreal ratio = devicePixelRatioF();
    const qreal ring = std::max(1.0 / ratio, onGrid(ringWidth(), ratio));
    for (const QRectF &hole : std::as_const(m_holes)) {
        if (hole.width() > 2 * ring && hole.height() > 2 * ring)
            strokeRing(painter, onGrid(hole, ratio), ring);
    }
}

int TourOverlay::ringWidth()
{
    return std::max(1, Theme::instance().number(QStringLiteral("elevation.tour.ringWidth"), 3));
}

bool TourOverlay::eventFilter(QObject *watched, QEvent *event)
{
    if (event->type() == QEvent::MouseButtonPress && watched != parentWidget() && isTyping()) {
        auto *widget = qobject_cast<QWidget *>(watched);
        if (widget && (widget == m_bubble || m_bubble->isAncestorOf(widget))) {
            finishTyping();
            return true;
        }
    }
    switch (event->type()) {
    case QEvent::MouseButtonRelease:
        if (watched != parentWidget() && !m_bubble->isAncestorOf(qobject_cast<QWidget *>(watched)) && watched != m_bubble)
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
    // Room between the control and the ring's inner edge, then the ring.
    const int pad = themeSpace(QStringLiteral("xs")) / 2 + ringWidth();
    const int edge = themeSpace(QStringLiteral("xs"));
    for (const QPointer<QWidget> &target : m_targets) {
        if (!target || !target->isVisible() || target->window() != window())
            continue;
        const QRect area(target->mapTo(parentWidget(), QPoint(0, 0)), target->size());
        const QRect hole = area.adjusted(-pad, -pad, pad, pad).intersected(rect().adjusted(edge, edge, -edge, -edge));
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
