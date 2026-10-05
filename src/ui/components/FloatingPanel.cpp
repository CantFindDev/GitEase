#include "ui/components/FloatingPanel.h"
#include <QPropertyAnimation>
#include "ui/theme/Motion.h"

#include "core/i18n/Localization.h"
#include "ui/components/Paint.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Theme.h"

#include <QEvent>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QPainter>
#include <QPaintEvent>
#include <QScrollArea>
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
    setMouseTracking(true);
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
    return raisedPanelMargin();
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

void FloatingPanel::setPreferredWidth(int width)
{
    m_preferredWidth = width;
    if (isVisible())
        place();
}

int FloatingPanel::contentWidth() const
{
    int widest = 0;
    for (int i = 0; i < m_content->count(); ++i) {
        QWidget *widget = m_content->itemAt(i)->widget();
        if (const auto *scroll = qobject_cast<const QScrollArea *>(widget); scroll && scroll->widget())
            widest = std::max(widest, scroll->widget()->minimumSizeHint().width() + scroll->frameWidth() * 2);
        else if (widget)
            widest = std::max(widest, widget->minimumSizeHint().width());
    }
    const QMargins margins = layout()->contentsMargins();
    return widest + margins.left() + margins.right();
}

void FloatingPanel::place()
{
    const QWidget *host = parentWidget();
    if (!host)
        return;
    const int wanted = m_preferredWidth > 0 ? m_preferredWidth : std::min(int(host->width() * kWidthShare), kMaxWidth);
    const int least = std::min(std::max(kMinWidth, contentWidth()), host->width());
    const int width = std::clamp(wanted, least, std::max(least, host->width()));
    // The shadow margin is inside the panel, so the body itself sits a margin away from the edges.
    setGeometry(host->width() - width, 0, width, host->height());
}

bool FloatingPanel::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == parentWidget() && event->type() == QEvent::Resize && isVisible())
        place();
    return QFrame::eventFilter(watched, event);
}

void FloatingPanel::mousePressEvent(QMouseEvent *event)
{
    m_resizing = event->button() == Qt::LeftButton && event->position().x() < shadowMargin() + themeSpace(QStringLiteral("sm"));
    if (!m_resizing)
        QFrame::mousePressEvent(event);
}

void FloatingPanel::mouseMoveEvent(QMouseEvent *event)
{
    if (!m_resizing) {
        if (event->position().x() < shadowMargin() + themeSpace(QStringLiteral("sm")))
            setCursor(Qt::SizeHorCursor);
        else
            unsetCursor();
        QFrame::mouseMoveEvent(event);
        return;
    }
    const QWidget *host = parentWidget();
    if (!host)
        return;
    m_preferredWidth = host->width() - host->mapFromGlobal(event->globalPosition().toPoint()).x();
    place();
}

void FloatingPanel::mouseReleaseEvent(QMouseEvent *event)
{
    if (m_resizing) {
        m_resizing = false;
        emit widthChosen(width());
        return;
    }
    QFrame::mouseReleaseEvent(event);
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
    paintRaisedPanel(painter, rect(), shadowMargin());
}

} // namespace gitease::ui
