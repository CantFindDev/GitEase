#include "ui/widgets/BigTabBar.h"
#include "ui/theme/Theme.h"

#include <QButtonGroup>
#include <QHBoxLayout>
#include <QPainter>
#include <QPainterPath>
#include <QStyle>
#include <QStyleOptionFocusRect>

#include <algorithm>

namespace gitease::ui {
namespace {

constexpr int kPaddingX = 16;
constexpr int kPaddingY = 9;
constexpr int kRadius = 8;

QColor mixed(const QColor &a, const QColor &b, qreal amountOfB)
{
    return QColor::fromRgbF(float(a.redF() * (1 - amountOfB) + b.redF() * amountOfB),
                            float(a.greenF() * (1 - amountOfB) + b.greenF() * amountOfB),
                            float(a.blueF() * (1 - amountOfB) + b.blueF() * amountOfB));
}

} // namespace

BigTab::BigTab(QWidget *parent)
    : QAbstractButton(parent)
{
    setCheckable(true);
    setFocusPolicy(Qt::StrongFocus);
    setCursor(Qt::PointingHandCursor);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

void BigTab::setTitle(const QString &title)
{
    setText(title);
    setAccessibleName(title);
    updateGeometry();
    update();
}

void BigTab::setHint(const QString &hint)
{
    m_hint = hint;
    setToolTip(hint);
    setAccessibleDescription(hint);
    update();
}

void BigTab::setBadge(const QString &badge, bool attention)
{
    m_badge = badge;
    m_attention = attention;
    updateGeometry();
    update();
}

QFont BigTab::titleFont() const
{
    QFont result = font();
    result.setBold(true);
    result.setPointSizeF(result.pointSizeF() * 1.2);
    return result;
}

QFont BigTab::hintFont() const
{
    QFont result = font();
    result.setPointSizeF(result.pointSizeF() * 0.92);
    return result;
}

QSize BigTab::sizeHint() const
{
    const QFontMetrics title(titleFont());
    const QFontMetrics hint(hintFont());
    int width = title.horizontalAdvance(text());
    if (!m_badge.isEmpty())
        width += hint.horizontalAdvance(m_badge) + 24;
    width = std::max(width, hint.horizontalAdvance(m_hint));
    return {width + 2 * kPaddingX, title.height() + hint.height() + 2 * kPaddingY + 2};
}

QSize BigTab::minimumSizeHint() const
{
    const QSize hint = sizeHint();
    return {std::min(hint.width(), 120), hint.height()};
}

void BigTab::enterEvent(QEnterEvent *event)
{
    m_hovered = true;
    update();
    QAbstractButton::enterEvent(event);
}

void BigTab::leaveEvent(QEvent *event)
{
    m_hovered = false;
    update();
    QAbstractButton::leaveEvent(event);
}

void BigTab::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    const QPalette &colors = palette();
    const QRectF box = QRectF(rect()).adjusted(1.5, 1.5, -1.5, -1.5);
    const QColor accent = colors.color(QPalette::Highlight);
    const QColor base = colors.color(QPalette::Window);
    const QColor ink = colors.color(QPalette::WindowText);

    // Selected: filled with the accent color. Others: an outlined card that lights up on hover.
    QColor fill = isChecked() ? accent : mixed(base, ink, m_hovered || isDown() ? 0.12 : 0.05);
    painter.setPen(QPen(isChecked() ? accent : mixed(base, ink, 0.25), 1.2));
    painter.setBrush(fill);
    painter.drawRoundedRect(box, kRadius, kRadius);

    const QColor titleColor = isChecked() ? colors.color(QPalette::HighlightedText) : ink;
    const QColor hintColor = isChecked() ? mixed(titleColor, accent, 0.25) : mixed(ink, base, 0.4);
    const QFontMetrics titleMetrics(titleFont());
    const QFontMetrics hintMetrics(hintFont());
    const int left = kPaddingX;
    const int right = width() - kPaddingX;
    const int titleTop = kPaddingY;

    // Badge (e.g. how many files changed) at the end of the title line.
    int titleRight = right;
    if (!m_badge.isEmpty()) {
        const int badgeWidth = hintMetrics.horizontalAdvance(m_badge) + 14;
        const QRectF badge(right - badgeWidth, titleTop + (titleMetrics.height() - hintMetrics.height() - 2) / 2.0,
                           badgeWidth, hintMetrics.height() + 2);
        const QColor badgeColor = m_attention ? themeColor(QStringLiteral("color.attention"))
                                              : mixed(base, ink, 0.35);
        painter.setPen(Qt::NoPen);
        painter.setBrush(badgeColor);
        painter.drawRoundedRect(badge, badge.height() / 2, badge.height() / 2);
        painter.setPen(m_attention ? themeColor(QStringLiteral("color.onAttention")) : ink);
        painter.setFont(hintFont());
        painter.drawText(badge, Qt::AlignCenter, m_badge);
        titleRight = int(badge.left()) - 8;
    }

    painter.setFont(titleFont());
    painter.setPen(titleColor);
    const QRect titleRect(left, titleTop, titleRight - left, titleMetrics.height());
    painter.drawText(titleRect, Qt::AlignLeft | Qt::AlignVCenter,
                     titleMetrics.elidedText(text(), Qt::ElideRight, titleRect.width()));

    painter.setFont(hintFont());
    painter.setPen(hintColor);
    const QRect hintRect(left, titleTop + titleMetrics.height() + 2, right - left, hintMetrics.height());
    painter.drawText(hintRect, Qt::AlignLeft | Qt::AlignVCenter,
                     hintMetrics.elidedText(m_hint, Qt::ElideRight, hintRect.width()));

    if (hasFocus()) {
        QStyleOptionFocusRect focus;
        focus.initFrom(this);
        focus.rect = rect().adjusted(4, 4, -4, -4);
        style()->drawPrimitive(QStyle::PE_FrameFocusRect, &focus, &painter, this);
    }
}

BigTabBar::BigTabBar(QWidget *parent)
    : QWidget(parent)
    , m_group(new QButtonGroup(this))
{
    m_group->setExclusive(true);
    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(8);
    connect(m_group, &QButtonGroup::idToggled, this, [this](int id, bool checked) {
        if (checked)
            emit currentChanged(id);
    });
}

int BigTabBar::addTab(const QString &title, const QString &hint)
{
    auto *tab = new BigTab(this);
    tab->setTitle(title);
    tab->setHint(hint);
    const int index = int(m_tabs.size());
    m_tabs.append(tab);
    m_group->addButton(tab, index);
    layout()->addWidget(tab);
    if (index == 0)
        tab->setChecked(true);
    return index;
}

void BigTabBar::setTitle(int index, const QString &title)
{
    if (index >= 0 && index < m_tabs.size())
        m_tabs[index]->setTitle(title);
}

void BigTabBar::setHint(int index, const QString &hint)
{
    if (index >= 0 && index < m_tabs.size())
        m_tabs[index]->setHint(hint);
}

void BigTabBar::setBadge(int index, const QString &badge, bool attention)
{
    if (index >= 0 && index < m_tabs.size())
        m_tabs[index]->setBadge(badge, attention);
}

int BigTabBar::currentIndex() const
{
    return m_group->checkedId();
}

void BigTabBar::setCurrentIndex(int index)
{
    if (index >= 0 && index < m_tabs.size())
        m_tabs[index]->setChecked(true);
}

} // namespace gitease::ui
