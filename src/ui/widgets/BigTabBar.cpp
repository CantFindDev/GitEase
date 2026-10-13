#include "ui/widgets/BigTabBar.h"
#include "ui/theme/Icons.h"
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

// How big the icon in front of the title is drawn, and how much room it leaves behind it.
constexpr int kIconSize = 18;
constexpr int kIconGap = 8;

int paddingX() { return themeSpace(QStringLiteral("md")); }
int paddingY() { return themeSpace(QStringLiteral("sm")); }
int cornerRadius() { return themeRadius(QStringLiteral("md")); }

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

void BigTab::setIconName(const QString &name)
{
    m_iconName = name;
    updateGeometry();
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
    QFont result = themeFont(QStringLiteral("title"));
    result.setBold(true);
    return result;
}

QFont BigTab::hintFont() const
{
    return themeFont(QStringLiteral("sm"));
}

QSize BigTab::sizeHint() const
{
    const QFontMetrics title(titleFont());
    const QFontMetrics hint(hintFont());
    int width = title.horizontalAdvance(text());
    if (!m_badge.isEmpty())
        width += hint.horizontalAdvance(m_badge) + 24;
    width = std::max(width, hint.horizontalAdvance(m_hint));
    if (!m_iconName.isEmpty())
        width += kIconSize + kIconGap;
    return {width + 2 * paddingX(), title.height() + hint.height() + 2 * paddingY() + 2};
}

QSize BigTab::minimumSizeHint() const
{
    // Enough for the icon and the title, because a tab whose name is cut off is not a tab anybody
    // can use. The explanation underneath is what gives way instead (see paintEvent).
    const QSize hint = sizeHint();
    const QFontMetrics title(titleFont());
    int needed = title.horizontalAdvance(text()) + 2 * paddingX();
    if (!m_iconName.isEmpty())
        needed += kIconSize + kIconGap;
    return {std::min(hint.width(), needed), hint.height()};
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
    painter.drawRoundedRect(box, cornerRadius(), cornerRadius());

    const QColor titleColor = isChecked() ? colors.color(QPalette::HighlightedText) : ink;
    const QColor hintColor = isChecked() ? mixed(titleColor, accent, 0.25) : mixed(ink, base, 0.4);
    const QFontMetrics titleMetrics(titleFont());
    const QFontMetrics hintMetrics(hintFont());
    int left = paddingX();
    const int right = width() - paddingX();
    const int titleTop = paddingY();

    // The icon sits in front of both lines, in the same colour as the title, so a tab is told apart
    // by its picture as well as by its words (docs/07: never by colour alone).
    if (!m_iconName.isEmpty()) {
        const QPixmap glyph = Icons::instance().pixmap(m_iconName, kIconSize, titleColor);
        const int top = (height() - kIconSize) / 2;
        painter.drawPixmap(QRect(left, top, kIconSize, kIconSize), glyph);
        left += kIconSize + kIconGap;
    }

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
        painter.drawRoundedRect(badge, themeRadius(QStringLiteral("sm")), themeRadius(QStringLiteral("sm")));
        painter.setPen(m_attention ? themeColor(QStringLiteral("color.onAttention")) : ink);
        painter.setFont(hintFont());
        painter.drawText(badge, Qt::AlignCenter, m_badge);
        titleRight = int(badge.left()) - 8;
    }

    // In a narrow window the title matters and the explanation does not: rather than clipping both,
    // the hint goes and the title gets the whole tab.
    const bool titleFits = titleMetrics.horizontalAdvance(text()) <= titleRight - left;
    painter.setFont(titleFont());
    painter.setPen(titleColor);
    const QRect titleRect(left, titleFits ? titleTop : 0, titleRight - left,
                          titleFits ? titleMetrics.height() : height());
    painter.drawText(titleRect, Qt::AlignLeft | Qt::AlignVCenter,
                     titleMetrics.elidedText(text(), Qt::ElideRight, titleRect.width()));

    if (titleFits) {
        painter.setFont(hintFont());
        painter.setPen(hintColor);
        const QRect hintRect(left, titleTop + titleMetrics.height() + 2, right - left, hintMetrics.height());
        painter.drawText(hintRect, Qt::AlignLeft | Qt::AlignVCenter,
                         hintMetrics.elidedText(m_hint, Qt::ElideRight, hintRect.width()));
    }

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
    layout->setSpacing(themeSpace(QStringLiteral("sm")));
    connect(m_group, &QButtonGroup::idToggled, this, [this](int id, bool checked) {
        if (checked)
            emit currentChanged(id);
    });
}

int BigTabBar::addTab(const QString &title, const QString &hint, const QString &iconName)
{
    auto *tab = new BigTab(this);
    tab->setTitle(title);
    tab->setHint(hint);
    tab->setIconName(iconName);
    const int index = int(m_tabs.size());
    m_tabs.append(tab);
    m_group->addButton(tab, index);
    // Share the row out in proportion to how much each tab has to say, so a long name like
    // History of "chapter-three" is not squeezed into the same width as Help.
    static_cast<QHBoxLayout *>(layout())->addWidget(tab, tab->sizeHint().width());
    if (index == 0)
        tab->setChecked(true);
    return index;
}

void BigTabBar::setTitle(int index, const QString &title)
{
    if (index < 0 || index >= m_tabs.size())
        return;
    m_tabs[index]->setTitle(title);
    // The History tab carries the version's name, so its share of the row changes with it.
    if (auto *row = qobject_cast<QHBoxLayout *>(layout()))
        row->setStretch(index, m_tabs[index]->sizeHint().width());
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
