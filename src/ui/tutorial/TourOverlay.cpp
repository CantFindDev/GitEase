#include "ui/tutorial/TourOverlay.h"

#include "core/i18n/Localization.h"
#include "ui/components/Buttons.h"
#include "ui/components/FlowLayout.h"
#include "ui/components/Paint.h"
#include "ui/theme/Mascot.h"
#include "ui/theme/Theme.h"

#include <QEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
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
    auto *mascot = new QLabel(m_bubble);
    mascot->setPixmap(themeMascot(MascotFace::Wink, QStringLiteral("sm")));
    mascot->setAlignment(Qt::AlignTop);
    auto *heading = new QVBoxLayout;
    heading->setSpacing(themeSpace(QStringLiteral("xs")));
    m_place = makeLabel(m_bubble, QStringLiteral("sm"), QStringLiteral("color.text.muted"));
    m_title = makeLabel(m_bubble, QStringLiteral("title"), QStringLiteral("color.text.primary"), true);
    heading->addWidget(m_place);
    heading->addWidget(m_title);
    top->addWidget(mascot, 0, Qt::AlignTop);
    top->addLayout(heading, 1);
    column->addLayout(top);

    m_body = makeLabel(m_bubble, QStringLiteral("md"), QStringLiteral("color.text.primary"));
    m_waiting = makeLabel(m_bubble, QStringLiteral("sm"), QStringLiteral("color.text.muted"));
    m_waiting->setText(core::L(QStringLiteral("tutorial.waiting")));
    column->addWidget(m_body);
    column->addWidget(m_waiting);

    m_chapters = new QWidget(m_bubble);
    column->addWidget(m_chapters);

    m_change = new PillButton(core::L(QStringLiteral("tutorial.changeForMe")), PillButton::Variant::Secondary, m_bubble);
    m_change->setIconName(QStringLiteral("edit-file"));
    column->addWidget(m_change, 0, Qt::AlignLeft);
    m_practice = new PillButton(core::L(QStringLiteral("tutorial.goToPractice")), PillButton::Variant::Primary, m_bubble);
    column->addWidget(m_practice, 0, Qt::AlignLeft);

    // Buttons wrap rather than lose their words (FlowLayout); the way on is last.
    auto *buttons = new QWidget(m_bubble);
    auto *flow = new FlowLayout(buttons, themeSpace(QStringLiteral("xs")));
    m_skip = new PillButton(core::L(QStringLiteral("tutorial.skip")), PillButton::Variant::Ghost, buttons);
    m_skipChapter = new PillButton(core::L(QStringLiteral("tutorial.skipChapter")), PillButton::Variant::Ghost, buttons);
    m_back = new PillButton(core::L(QStringLiteral("tutorial.back")), PillButton::Variant::Secondary, buttons);
    m_next = new PillButton(core::L(QStringLiteral("tutorial.next")), PillButton::Variant::Primary, buttons);
    flow->addWidget(m_skip);
    flow->addWidget(m_skipChapter);
    flow->addWidget(m_back);
    flow->addWidget(m_next);
    column->addSpacing(themeSpace(QStringLiteral("xs")));
    column->addWidget(buttons);

    connect(m_next, &QPushButton::clicked, this, &TourOverlay::nextRequested);
    connect(m_back, &QPushButton::clicked, this, &TourOverlay::backRequested);
    connect(m_skip, &QPushButton::clicked, this, &TourOverlay::skipRequested);
    connect(m_skipChapter, &QPushButton::clicked, this, &TourOverlay::skipChapterRequested);
    connect(m_change, &QPushButton::clicked, this, &TourOverlay::changeRequested);
    connect(m_practice, &QPushButton::clicked, this, &TourOverlay::practiceRequested);
    m_bubble->setFixedWidth(kBubbleWidth + 2 * margin);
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
    m_waiting->setVisible(text.waiting && !text.elsewhere);
    m_change->setVisible(text.offersChange && !text.elsewhere);
    m_practice->setVisible(text.elsewhere);
    m_back->setVisible(!text.first && !text.elsewhere);
    m_skipChapter->setVisible(!text.last && !text.elsewhere);
    // A step that waits for something to be done moves on only by doing it: Next would leave the
    // person a step ahead of a window that never changed. Skip this part stays the way out.
    m_next->setVisible(!text.elsewhere && !text.waiting);
    m_next->setText(core::L(text.last ? QStringLiteral("tutorial.finish") : QStringLiteral("tutorial.next")));

    // The chapters to start from, as buttons, on the first step.
    delete m_chapters->layout();
    qDeleteAll(m_chapters->findChildren<QWidget *>(Qt::FindDirectChildrenOnly));
    if (!text.chapters.isEmpty() && !text.elsewhere) {
        auto *flow = new FlowLayout(m_chapters, themeSpace(QStringLiteral("xs")));
        auto *label = makeLabel(m_chapters, QStringLiteral("sm"), QStringLiteral("color.text.muted"));
        label->setText(core::L(QStringLiteral("tutorial.start.chapter")));
        flow->addWidget(label);
        for (int index = 0; index < text.chapters.size(); ++index) {
            auto *chapter = new PillButton(text.chapters.at(index), PillButton::Variant::Secondary, m_chapters);
            connect(chapter, &QPushButton::clicked, this, [this, index] { emit chapterChosen(index); });
            flow->addWidget(chapter);
        }
    }
    m_chapters->setVisible(!text.chapters.isEmpty() && !text.elsewhere);

    m_elsewhere = text.elsewhere;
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
    placeBubble(holes);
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
    for (const QRect &hole : holes)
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
    case QEvent::Resize:
    case QEvent::Move:
    case QEvent::Show:
    case QEvent::Hide:
        follow();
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

void TourOverlay::placeBubble(const QList<QRect> &holes)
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
    // How much of the holes a bubble at `place` would cover.
    const auto covered = [&holes](const QRect &place) {
        qint64 area = 0;
        for (const QRect &hole : holes) {
            const QRect both = hole.intersected(place);
            area += qint64(both.width()) * both.height();
        }
        return area;
    };
    QRect best = fit(room.center() - QPoint(bubble.width() / 2, bubble.height() / 2));
    if (!holes.isEmpty()) {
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
