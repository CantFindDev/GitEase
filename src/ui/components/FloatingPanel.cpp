#include "ui/components/FloatingPanel.h"
#include <QPropertyAnimation>
#include "ui/theme/Motion.h"

#include "core/i18n/Localization.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Theme.h"

#include <QEvent>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QPainter>
#include <QPaintEvent>
#include <QPainterPath>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>

namespace gitease::ui {
namespace {

// The share of the parent's width the panel takes, and the bounds it stays within. A window size,
// like a dialog's minimum width, not a design token.
constexpr double kWidthShare = 0.42;
constexpr int kMinWidth = 360;
constexpr int kMaxWidth = 600;

} // namespace

FloatingPanel::FloatingPanel(const QString &title, QWidget *parent)
    : QFrame(parent)
    , m_content(new QVBoxLayout)
    , m_close(new QToolButton(this))
{
    setAttribute(Qt::WA_TranslucentBackground);
    setFocusPolicy(Qt::StrongFocus);
    setAccessibleName(title);

    auto *heading = new QLabel(title, this);
    QFont headingFont = themeFont(QStringLiteral("lg"));
    headingFont.setBold(true);
    heading->setFont(headingFont);

    m_close->setIcon(themeIcon(QStringLiteral("close")));
    m_close->setAutoRaise(true);
    m_close->setToolTip(core::L(QStringLiteral("graph.closeDetails")));
    m_close->setAccessibleName(core::L(QStringLiteral("graph.closeDetails")));
    connect(m_close, &QToolButton::clicked, this, [this] {
        hidePanel();
    });

    auto *top = new QHBoxLayout;
    top->setContentsMargins(0, 0, 0, 0);
    top->addWidget(heading, 1);
    top->addWidget(m_close);

    const int margin = shadowMargin();
    const int padding = themeSpace(QStringLiteral("md"));
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(margin + padding, margin + padding, margin + padding, margin + padding);
    outer->setSpacing(themeSpace(QStringLiteral("sm")));
    outer->addLayout(top);
    m_content->setContentsMargins(0, 0, 0, 0);
    outer->addLayout(m_content, 1);

    connect(&Theme::instance(), &Theme::changed, this, [this] {
        m_background = QPixmap();
        update();
    });
    parent->installEventFilter(this);
    hide();
}

int FloatingPanel::shadowMargin() const
{
    return std::max(4, Theme::instance().number(QStringLiteral("elevation.popup.shadowBlur"), 16) / 2);
}

void FloatingPanel::showPanel()
{
    const bool wasHidden = !isVisible() || (m_slide && m_slide->endValue().toPoint().x() > x());
    place();
    const int home = x();
    show();
    raise();
    // Opening glides in from the right edge; choosing another card while it is open just updates.
    if (wasHidden && parentWidget() && Motion::enabled())
        slide(parentWidget()->width(), home, {});
}

void FloatingPanel::hidePanel()
{
    if (!isVisible())
        return;
    const QPointer<FloatingPanel> self(this);
    const auto finish = [self] {
        if (!self)
            return;
        self->hide();
        self->place();
        emit self->closed();
    };
    if (!parentWidget() || !Motion::enabled()) {
        finish();
        return;
    }
    slide(x(), parentWidget()->width(), finish);
}

void FloatingPanel::slide(int from, int to, std::function<void()> done)
{
    if (m_slide)
        m_slide->stop();
    auto *animation = new QPropertyAnimation(this, "pos", this);
    animation->setDuration(Motion::duration(QStringLiteral("normal")));
    animation->setStartValue(QPoint(from, y()));
    animation->setEndValue(QPoint(to, y()));
    animation->setEasingCurve(to > from ? QEasingCurve::InCubic : QEasingCurve::OutCubic);
    connect(animation, &QPropertyAnimation::finished, this, [done] {
        if (done)
            done();
    });
    m_slide = animation;
    animation->start(QAbstractAnimation::DeleteWhenStopped);
}

void FloatingPanel::place()
{
    const QWidget *host = parentWidget();
    if (!host)
        return;
    const int width = std::clamp(int(host->width() * kWidthShare), std::min(kMinWidth, host->width()),
                                 kMaxWidth);
    // The shadow margin is inside the panel, so the body itself sits a margin away from the edges.
    setGeometry(host->width() - width, 0, width, host->height());
}

bool FloatingPanel::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == parentWidget() && event->type() == QEvent::Resize && isVisible())
        place();
    return QFrame::eventFilter(watched, event);
}

void FloatingPanel::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Escape) {
        hidePanel();
        return;
    }
    QFrame::keyPressEvent(event);
}

QRect FloatingPanel::coveredRect() const
{
    if (!isVisible())
        return {};
    const int inset = shadowMargin() + Theme::instance().radius(QStringLiteral("lg"));
    return geometry().adjusted(inset, inset, -inset, -inset);
}

void FloatingPanel::moveEvent(QMoveEvent *event)
{
    QFrame::moveEvent(event);
    emit coverChanged();
}

void FloatingPanel::resizeEvent(QResizeEvent *event)
{
    QFrame::resizeEvent(event);
    emit coverChanged();
}

void FloatingPanel::showEvent(QShowEvent *event)
{
    QFrame::showEvent(event);
    emit coverChanged();
}

void FloatingPanel::hideEvent(QHideEvent *event)
{
    QFrame::hideEvent(event);
    emit coverChanged();
}

void FloatingPanel::paintEvent(QPaintEvent *event)
{
    const qreal dpr = devicePixelRatioF();
    if (m_background.isNull() || m_background.size() != size() * dpr) {
        m_background = QPixmap(size() * dpr);
        m_background.setDevicePixelRatio(dpr);
        m_background.fill(Qt::transparent);
        QPainter background(&m_background);
        paintBackground(background);
    }
    QPainter painter(this);
    const QRect dirty = event->rect();
    painter.drawPixmap(dirty, m_background, QRectF(QPointF(dirty.topLeft()) * dpr, QSizeF(dirty.size()) * dpr));
}

void FloatingPanel::paintBackground(QPainter &painter) const
{
    const Theme &theme = Theme::instance();
    painter.setRenderHint(QPainter::Antialiasing);

    const int margin = shadowMargin();
    const qreal radius = theme.radius(QStringLiteral("lg"));
    const QRectF body = QRectF(rect()).adjusted(margin, margin, -margin, -margin);

    // A soft shadow built from a few widening, fading outlines: cheaper than a graphics effect, and
    // safe over a video or 3D viewer, which an effect on this widget would slow down or blank.
    const double alpha = theme.alpha(QStringLiteral("elevation.popup.shadowAlpha"), 0.35);
    const int offsetY = theme.number(QStringLiteral("elevation.popup.shadowOffsetY"), 4);
    const QColor shadowBase = theme.color(QStringLiteral("color.bg.canvas")).darker(300);
    for (int i = margin; i > 0; --i) {
        QColor shade = shadowBase;
        shade.setAlphaF(float(alpha * (1.0 - double(i) / margin) / 3.0));
        painter.setPen(Qt::NoPen);
        painter.setBrush(shade);
        painter.drawRoundedRect(body.adjusted(-i, -i + offsetY, i, i + offsetY), radius + i, radius + i);
    }

    QPainterPath path;
    path.addRoundedRect(body, radius, radius);
    painter.fillPath(path, theme.color(QStringLiteral("color.bg.raised")));
    painter.setPen(QPen(theme.color(QStringLiteral("color.line.subtle")), 1.0));
    painter.drawPath(path);
}

} // namespace gitease::ui
