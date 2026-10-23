#include "ui/components/Inputs.h"

#include "ui/components/Paint.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Theme.h"

#include <QEvent>
#include <QHelpEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QTimer>
#include <QToolTip>

#include <algorithm>

namespace gitease::ui {
namespace {

// How long after the last key the search is reported. Not a motion: it is about typing, so it
// stays the same when animations are turned off.
constexpr int kDebounceMs = 120;

} // namespace

SearchField::SearchField(const QString &placeholder, QWidget *parent)
    : QLineEdit(parent)
    , m_debounce(new QTimer(this))
{
    setPlaceholderText(placeholder);
    setAccessibleName(placeholder);
    setClearButtonEnabled(true);
    setMinimumWidth(Theme::instance().size(QStringLiteral("searchMin"), 140));
    addAction(themeIcon(QStringLiteral("search"), QStringLiteral("color.text.muted")), QLineEdit::LeadingPosition);
    m_debounce->setSingleShot(true);
    m_debounce->setInterval(kDebounceMs);
    connect(m_debounce, &QTimer::timeout, this, [this] { emit searchChanged(text()); });
    connect(this, &QLineEdit::textChanged, this, [this](const QString &value) {
        if (value.isEmpty()) {
            m_debounce->stop();
            emit searchChanged(value); // clearing should show everything again at once
        } else {
            m_debounce->start();
        }
    });
}

void SearchField::setMatchCount(int count)
{
    m_count = count;
    setTextMargins(0, 0, count >= 0 ? fontMetrics().horizontalAdvance(QString::number(count)) + 8 : 0, 0);
    update();
}

QSize SearchField::sizeHint() const
{
    QSize hint = QLineEdit::sizeHint();
    hint.setHeight(Theme::instance().rowHeight(QStringLiteral("control"), font(), themeSpace(QStringLiteral("xs"))));
    return hint;
}

void SearchField::paintEvent(QPaintEvent *event)
{
    QLineEdit::paintEvent(event);
    if (m_count < 0 || text().isEmpty())
        return;
    QPainter painter(this);
    painter.setFont(themeFont(QStringLiteral("sm")));
    painter.setPen(themeColor(QStringLiteral("color.text.muted")));
    // Left of the clear button, which Qt keeps at the right edge.
    const QRect area = rect().adjusted(0, 0, -height(), 0);
    painter.drawText(area, Qt::AlignRight | Qt::AlignVCenter, QString::number(m_count));
}

void SearchField::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Escape && !text().isEmpty()) {
        clear();
        return;
    }
    QLineEdit::keyPressEvent(event);
}

SegmentedToggle::SegmentedToggle(QWidget *parent)
    : QWidget(parent)
    , m_slide(new Motion::Tween(this, QStringLiteral("normal")))
{
    m_slide->jumpTo(1.0);
    setAttribute(Qt::WA_Hover);
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setFont(themeFont(QStringLiteral("sm")));
    connect(&Theme::instance(), &Theme::changed, this, QOverload<>::of(&QWidget::update));
}

int SegmentedToggle::addOption(const QString &iconName, const QString &text)
{
    m_options.append({iconName, text});
    if (m_current < 0)
        m_current = 0;
    updateGeometry();
    update();
    return int(m_options.size()) - 1;
}

int SegmentedToggle::addToggle(const QString &iconName, const QString &text)
{
    m_options.append({iconName, text, true, false});
    updateGeometry();
    update();
    return int(m_options.size()) - 1;
}

void SegmentedToggle::setToggled(int index, bool on)
{
    if (index < 0 || index >= m_options.size() || !m_options[index].toggle || m_options[index].on == on)
        return;
    m_options[index].on = on;
    update();
    emit toggled(index, on);
}

void SegmentedToggle::setCurrentIndex(int index)
{
    if (index < 0 || index >= m_options.size() || index == m_current || m_options[index].toggle)
        return;
    // The highlight slides over from wherever it is, even mid-slide.
    m_slideFrom = highlightRect();
    m_current = index;
    m_slide->jumpTo(0.0);
    m_slide->animateTo(1.0);
    setAccessibleDescription(m_options[index].text);
    update();
    emit currentIndexChanged(index);
}

void SegmentedToggle::clearCurrentIndex()
{
    if (m_current < 0)
        return;
    m_current = -1;
    m_slideFrom = QRectF();
    setAccessibleDescription(QString());
    update();
}

int SegmentedToggle::segmentWidthWithWords(int index) const
{
    // An option with no icon is its words alone.
    const int icon = m_options[index].icon.isEmpty()
                         ? 0
                         : Theme::instance().size(QStringLiteral("icon.sm"), 16) + themeSpace(QStringLiteral("xs"));
    return icon + fittingWidth(font(), m_options[index].text) + 2 * themeSpace(QStringLiteral("sm"));
}

QSize SegmentedToggle::sizeHint() const
{
    int width = 2;
    for (int i = 0; i < m_options.size(); ++i)
        width += segmentWidthWithWords(i);
    return {width, Theme::instance().size(QStringLiteral("controlSmall"), 24)};
}

QSize SegmentedToggle::minimumSizeHint() const
{
    const int side = Theme::instance().size(QStringLiteral("controlSmall"), 24);
    return {int(m_options.size()) * side + 2, side};
}

void SegmentedToggle::setWraps(bool wraps)
{
    m_wraps = wraps;
    QSizePolicy policy = sizePolicy();
    policy.setHeightForWidth(wraps);
    setSizePolicy(policy);
    updateGeometry();
}

int SegmentedToggle::rowsFor(int width) const
{
    if (!m_wraps || m_options.size() < 3 || width >= sizeHint().width())
        return 1;
    const int perRow = (int(m_options.size()) + 1) / 2;
    const int cell = (width - 2) / perRow;
    for (int i = 0; i < m_options.size(); ++i) {
        if (segmentWidthWithWords(i) > cell)
            return 1;
    }
    return 2;
}

int SegmentedToggle::heightForWidth(int width) const
{
    return rowsFor(width) * Theme::instance().size(QStringLiteral("controlSmall"), 24);
}

bool SegmentedToggle::showsWords() const
{
    // Words with no icon to fall back on always show.
    return width() >= sizeHint().width() || rowsFor(width()) == 2
           || std::any_of(m_options.cbegin(), m_options.cend(), [](const Option &option) { return option.icon.isEmpty(); });
}

QRect SegmentedToggle::segmentRect(int index) const
{
    if (index < 0 || index >= m_options.size())
        return {};
    const QRect inner = rect().adjusted(1, 1, -1, -1);
    if (rowsFor(width()) == 2) {
        const int perRow = (int(m_options.size()) + 1) / 2;
        const int each = inner.width() / perRow;
        const int line = inner.height() / 2;
        return QRect(inner.left() + (index % perRow) * each, inner.top() + (index / perRow) * line, each, line);
    }
    if (!showsWords()) {
        const int each = inner.width() / int(m_options.size());
        return QRect(inner.left() + index * each, inner.top(), each, inner.height());
    }
    int left = inner.left();
    for (int i = 0; i < index; ++i)
        left += segmentWidthWithWords(i);
    return QRect(left, inner.top(), segmentWidthWithWords(index), inner.height());
}

QRectF SegmentedToggle::highlightRect() const
{
    const QRectF to = QRectF(segmentRect(m_current)).adjusted(1, 1, -1, -1);
    const qreal t = m_slide->value();
    if (t >= 1.0 || m_slideFrom.isNull())
        return to;
    const auto lerp = [t](qreal a, qreal b) { return a + (b - a) * t; };
    return QRectF(QPointF(lerp(m_slideFrom.left(), to.left()), lerp(m_slideFrom.top(), to.top())),
                  QPointF(lerp(m_slideFrom.right(), to.right()), lerp(m_slideFrom.bottom(), to.bottom())));
}

int SegmentedToggle::segmentAt(const QPoint &point) const
{
    for (int i = 0; i < m_options.size(); ++i) {
        if (segmentRect(i).contains(point))
            return i;
    }
    return -1;
}

void SegmentedToggle::paintEvent(QPaintEvent *)
{
    const Theme &theme = Theme::instance();
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);

    CardStyle container;
    container.fillToken = QStringLiteral("color.bg.base");
    container.radiusToken = QStringLiteral("sm");
    container.outlined = true;
    paintCard(painter, rect(), container);

    const bool words = showsWords();
    const int iconSize = theme.size(QStringLiteral("icon.sm"), 16);
    // A toggle segment that is on has its own raised fill, and a thin line sets the toggles apart.
    for (int i = 0; i < m_options.size(); ++i) {
        if (!m_options[i].toggle)
            continue;
        if (i > 0 && !m_options[i - 1].toggle) {
            const QRect segment = segmentRect(i);
            painter.setPen(QPen(theme.color(QStringLiteral("color.line.subtle")), 1.0));
            painter.drawLine(QPointF(segment.left() + 0.5, segment.top() + 4), QPointF(segment.left() + 0.5, segment.bottom() - 4));
        }
        if (m_options[i].on) {
            CardStyle onStyle;
            onStyle.radiusToken = QStringLiteral("sm");
            onStyle.fillToken = QStringLiteral("color.bg.raised");
            paintCard(painter, QRectF(segmentRect(i)).adjusted(2, 1, -1, -1), onStyle);
        }
    }
    if (m_hovered >= 0 && m_hovered != m_current && !(m_options[m_hovered].toggle && m_options[m_hovered].on)) {
        CardStyle hover;
        hover.radiusToken = QStringLiteral("sm");
        hover.fillToken = QStringLiteral("color.bg.hover");
        paintCard(painter, QRectF(segmentRect(m_hovered)).adjusted(1, 1, -1, -1), hover);
    }
    if (m_current >= 0) {
        CardStyle chosenStyle;
        chosenStyle.radiusToken = QStringLiteral("sm");
        chosenStyle.fillToken = QStringLiteral("color.bg.raised");
        paintCard(painter, highlightRect(), chosenStyle);
    }
    for (int i = 0; i < m_options.size(); ++i) {
        const QRect segment = segmentRect(i);
        const bool chosen = i == m_current || m_options[i].on;
        const QColor ink = theme.color(chosen ? QStringLiteral("color.accent.text") : QStringLiteral("color.text.muted"));
        const bool wordsOnly = m_options[i].icon.isEmpty();
        const int textWidth = words ? fittingWidth(font(), m_options[i].text) : 0;
        const int iconWidth = wordsOnly ? 0 : iconSize;
        const int gap = words && !wordsOnly ? themeSpace(QStringLiteral("xs")) : 0;
        const int left = segment.left() + (segment.width() - iconWidth - gap - textWidth) / 2;
        if (!wordsOnly) {
            painter.drawPixmap(QRect(left, segment.center().y() - iconSize / 2 + 1, iconSize, iconSize),
                               Icons::instance().pixmap(m_options[i].icon, iconSize, ink));
        }
        if (words) {
            painter.setPen(ink);
            painter.drawText(QRect(left + iconWidth + gap, segment.top(), textWidth + 2, segment.height()),
                             Qt::AlignLeft | Qt::AlignVCenter, m_options[i].text);
        }
    }
    if (hasFocus() && window()->testAttribute(Qt::WA_KeyboardFocusChange))
        paintFocusRing(painter, rect(), theme.radius(QStringLiteral("sm")));
}

void SegmentedToggle::mousePressEvent(QMouseEvent *event)
{
    const int index = segmentAt(event->position().toPoint());
    if (index >= 0 && m_options[index].toggle)
        setToggled(index, !m_options[index].on);
    else if (index >= 0)
        setCurrentIndex(index);
}

void SegmentedToggle::mouseMoveEvent(QMouseEvent *event)
{
    const int index = segmentAt(event->position().toPoint());
    if (index != m_hovered) {
        m_hovered = index;
        update();
    }
}

void SegmentedToggle::leaveEvent(QEvent *event)
{
    m_hovered = -1;
    update();
    QWidget::leaveEvent(event);
}

void SegmentedToggle::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Left || event->key() == Qt::Key_Up) {
        setCurrentIndex(std::max(0, m_current - 1));
        return;
    }
    if (event->key() == Qt::Key_Right || event->key() == Qt::Key_Down) {
        setCurrentIndex(std::min(int(m_options.size()) - 1, m_current + 1)); // a toggle segment is skipped
        return;
    }
    // Space turns the first toggle segment on or off, the way a check box does.
    if (event->key() == Qt::Key_Space) {
        for (int i = 0; i < m_options.size(); ++i) {
            if (m_options[i].toggle) {
                setToggled(i, !m_options[i].on);
                return;
            }
        }
    }
    QWidget::keyPressEvent(event);
}

bool SegmentedToggle::event(QEvent *event)
{
    // With only icons showing, hovering an option says its words.
    if (event->type() == QEvent::ToolTip) {
        auto *help = static_cast<QHelpEvent *>(event);
        const int index = segmentAt(help->pos());
        if (index >= 0)
            QToolTip::showText(help->globalPos(), m_options[index].text, this);
        else
            QToolTip::hideText();
        return true;
    }
    return QWidget::event(event);
}

Switch::Switch(QWidget *parent)
    : QAbstractButton(parent)
    , m_knob(new Motion::Tween(this, QStringLiteral("fast")))
{
    setCheckable(true);
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::StrongFocus);
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
}

Switch::Switch(const QString &text, QWidget *parent)
    : Switch(parent)
{
    setText(text);
    setAccessibleName(text);
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
}

QSize Switch::sizeHint() const
{
    const int height = Theme::instance().size(QStringLiteral("icon.sm"), 16) + 4;
    const QSize track(height * 2 - 2, height);
    if (text().isEmpty())
        return track;
    return {track.width() + themeSpace(QStringLiteral("sm")) + fittingWidth(font(), text()) + 2,
            std::max(track.height(), fontMetrics().height())};
}

void Switch::nextCheckState()
{
    QAbstractButton::nextCheckState();
    m_knob->animateTo(isChecked() ? 1.0 : 0.0);
}

void Switch::checkStateSet()
{
    QAbstractButton::checkStateSet();
    m_knob->jumpTo(isChecked() ? 1.0 : 0.0);
}

void Switch::setOnToken(const QString &token)
{
    m_onToken = token;
    update();
}

void Switch::paintEvent(QPaintEvent *)
{
    const Theme &theme = Theme::instance();
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const int side = Theme::instance().size(QStringLiteral("icon.sm"), 16) + 4;
    const QSize size(side * 2 - 2, side);
    const QRectF track(0.5, (height() - size.height()) / 2.0 + 0.5, size.width() - 1.0, size.height() - 1.0);
    const qreal on = m_knob->value();
    const QColor off = theme.color(QStringLiteral("color.bg.hover"));
    const QColor accent = theme.color(m_onToken);
    QColor fill = Motion::mix(off, accent, on);
    if (!isEnabled())
        fill.setAlphaF(0.4f);
    const qreal radius = std::min<qreal>(theme.radius(QStringLiteral("sm")), track.height() / 3);
    painter.setPen(QPen(theme.color(QStringLiteral("color.line.subtle")), 1.0));
    painter.setBrush(fill);
    painter.drawRoundedRect(track, radius, radius);
    const qreal knob = track.height() - 4;
    const qreal x = track.left() + 2 + (track.width() - knob - 4) * on;
    painter.setPen(Qt::NoPen);
    painter.setBrush(theme.color(on > 0.5 ? QStringLiteral("color.text.onAccent") : QStringLiteral("color.text.muted")));
    painter.drawRoundedRect(QRectF(x, track.top() + 2, knob, knob), radius - 1, radius - 1);
    if (!text().isEmpty()) {
        painter.setPen(palette().color(isEnabled() ? QPalette::WindowText : QPalette::PlaceholderText));
        const QRectF words(track.right() + themeSpace(QStringLiteral("sm")), 0, width() - track.right() - themeSpace(QStringLiteral("sm")), height());
        painter.drawText(words, Qt::AlignLeft | Qt::AlignVCenter, fontMetrics().elidedText(text(), Qt::ElideRight, int(words.width())));
    }
    if (hasFocus())
        paintFocusRing(painter, track.adjusted(-2, -2, 2, 2), radius + 2);
}

} // namespace gitease::ui
