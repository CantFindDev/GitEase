#include "ui/components/Feedback.h"

#include "ui/theme/Motion.h"
#include "ui/theme/Theme.h"

#include <QPainter>
#include <QTimer>
#include <QVariantAnimation>

#include <algorithm>

namespace gitease::ui {
namespace {

// How often the spinner turns and by how much. A steady rotation, not an eased transition, so it is
// not a motion token; it is switched off with the rest of the motion all the same.
constexpr int kSpinnerTickMs = 50;
constexpr int kSpinnerStepDegrees = 30;
// One pass of the indeterminate sweep, and the share of the width the moving segment covers.
constexpr int kSweepMs = 1400;
constexpr double kSegmentShare = 0.3;

} // namespace

InlineSpinner::InlineSpinner(int side, QWidget *parent)
    : QWidget(parent)
    , m_timer(new QTimer(this))
    , m_side(side)
{
    m_timer->setInterval(kSpinnerTickMs);
    connect(m_timer, &QTimer::timeout, this, [this] {
        m_angle = (m_angle + kSpinnerStepDegrees) % 360;
        update();
    });
    setAttribute(Qt::WA_TransparentForMouseEvents);
}

QSize InlineSpinner::sizeHint() const
{
    return {m_side, m_side};
}

void InlineSpinner::showEvent(QShowEvent *event)
{
    if (Motion::enabled())
        m_timer->start();
    QWidget::showEvent(event);
}

void InlineSpinner::hideEvent(QHideEvent *event)
{
    m_timer->stop();
    QWidget::hideEvent(event);
}

void InlineSpinner::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const QColor ink = palette().color(QPalette::WindowText);
    if (!Motion::enabled()) {
        painter.setPen(ink);
        painter.drawText(rect(), Qt::AlignCenter, QStringLiteral("…"));
        return;
    }
    const qreal pen = std::max<qreal>(1.5, m_side / 8.0);
    const QRectF arc = QRectF(rect()).adjusted(pen, pen, -pen, -pen);
    QColor track = ink;
    track.setAlphaF(0.2f);
    painter.setPen(QPen(track, pen));
    painter.drawEllipse(arc);
    painter.setPen(QPen(ink, pen, Qt::SolidLine, Qt::RoundCap));
    painter.drawArc(arc, -m_angle * 16, 100 * 16);
}

ProgressLine::ProgressLine(QWidget *parent)
    : QWidget(parent)
    , m_sweep(new QVariantAnimation(this))
{
    m_sweep->setStartValue(0.0);
    m_sweep->setEndValue(1.0);
    m_sweep->setDuration(kSweepMs);
    m_sweep->setLoopCount(-1);
    connect(m_sweep, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) {
        m_sweepAt = value.toDouble();
        update();
    });
    setAttribute(Qt::WA_TransparentForMouseEvents);
    hide();
}

QSize ProgressLine::sizeHint() const
{
    return {100, 2};
}

void ProgressLine::setProgress(double fraction)
{
    m_fraction = fraction;
    show();
    if (fraction < 0 && Motion::enabled()) {
        if (m_sweep->state() != QAbstractAnimation::Running)
            m_sweep->start();
    } else {
        m_sweep->stop();
    }
    update();
}

void ProgressLine::stop()
{
    m_sweep->stop();
    hide();
}

void ProgressLine::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    const QColor accent = themeColor(QStringLiteral("color.accent.base"));
    const double thickness = std::min<double>(height(), sizeHint().height());
    const double top = (height() - thickness) / 2;
    if (m_fraction >= 0) {
        painter.fillRect(QRectF(0, top, width() * std::min(1.0, m_fraction), thickness), accent);
        return;
    }
    const double segment = width() * kSegmentShare;
    const double left = Motion::enabled() ? (width() + segment) * m_sweepAt - segment : 0.0;
    painter.fillRect(QRectF(left, top, segment, thickness), accent);
}

} // namespace gitease::ui
