#include "ui/shell/RailNav.h"
#include "ui/shell/Shortcuts.h"

#include "ui/components/Paint.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Theme.h"

#include <QButtonGroup>
#include <QPainter>
#include <QVBoxLayout>

namespace gitease::ui {
namespace {

// The icon colour a card was given, kept on the card so painting can ask for it.
const char *kIconColorProperty = "railIconColor";

} // namespace

RailNavCard::RailNavCard(QWidget *parent)
    : QAbstractButton(parent)
{
    setCheckable(true);
    setAttribute(Qt::WA_Hover);
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::StrongFocus);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    connect(&Theme::instance(), &Theme::changed, this, QOverload<>::of(&QWidget::update));
}

void RailNavCard::setTitle(const QString &title)
{
    setText(title);
    setAccessibleName(title);
    update();
}

void RailNavCard::setHint(const QString &hint)
{
    m_hint = hint;
    setAccessibleDescription(hint);
    setToolTip(m_shortcutId.isEmpty() ? hint : Shortcuts::tip(hint, m_shortcutId));
    update();
}

void RailNavCard::setBadge(const QString &badge, bool attention)
{
    m_badge = badge;
    m_attention = attention;
    update();
}

void RailNavCard::setIconName(const QString &name)
{
    m_iconName = name;
    update();
}

void RailNavCard::setCompact(bool compact)
{
    m_compact = compact;
    updateGeometry();
    update();
}

QSize RailNavCard::sizeHint() const
{
    if (m_compact)
        return {200, Theme::instance().rowHeight(QStringLiteral("controlSmall"), themeFont(QStringLiteral("md")),
                                                 themeSpace(QStringLiteral("xs")))};
    const int padding = themeSpace(QStringLiteral("sm"));
    const QFontMetrics title(themeFont(QStringLiteral("md")));
    const QFontMetrics hint(themeFont(QStringLiteral("sm")));
    const int height = std::max(Theme::instance().size(QStringLiteral("row.timeline"), 34),
                                title.height() + hint.height() + 2 * padding);
    return {200, height};
}

QSize RailNavCard::minimumSizeHint() const
{
    return {120, sizeHint().height()};
}

void RailNavCard::paintEvent(QPaintEvent *)
{
    const Theme &theme = Theme::instance();
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);

    CardStyle style;
    style.fillToken = QStringLiteral("color.bg.base");
    if (m_compact)
        style.radiusToken = QStringLiteral("sm");
    style.hovered = underMouse() && !isChecked();
    style.selected = isChecked();
    if (isChecked() || underMouse())
        paintCard(painter, rect(), style);

    const int padding = themeSpace(QStringLiteral("sm"));
    const int iconSize = theme.size(QStringLiteral("icon.sm"), 16);
    QRect content = rect().adjusted(padding + 2, padding, -padding, -padding);

    // The icon, vertically centred against the two lines.
    const QString iconColor = property(kIconColorProperty).toString();
    const QString iconToken = !iconColor.isEmpty() ? iconColor
        : isChecked()                               ? QStringLiteral("color.accent.text")
                                                    : QStringLiteral("color.text.muted");
    if (!m_iconName.isEmpty()) {
        painter.drawPixmap(QRect(content.left(), content.center().y() - iconSize / 2, iconSize, iconSize),
                           Icons::instance().pixmap(m_iconName, iconSize, iconToken));
        content.setLeft(content.left() + iconSize + padding + 2);
    }

    // The count, on the right.
    if (!m_badge.isEmpty()) {
        QFont badgeFont = themeFont(QStringLiteral("sm"));
        badgeFont.setBold(true);
        const QFontMetrics metrics(badgeFont);
        const int badgeHeight = metrics.height() + 2;
        const int badgeWidth = std::max(badgeHeight, metrics.horizontalAdvance(m_badge) + badgeHeight / 2 + 4);
        const QRectF badge(content.right() - badgeWidth, content.center().y() - badgeHeight / 2.0, badgeWidth, badgeHeight);
        QColor fill = theme.color(m_attention ? QStringLiteral("color.state.modified") : QStringLiteral("color.bg.hover"));
        if (m_attention)
            fill.setAlphaF(float(theme.alpha(QStringLiteral("alpha.noticeFill"), 0.18)));
        painter.setPen(Qt::NoPen);
        painter.setBrush(fill);
        painter.drawRoundedRect(badge, theme.radius(QStringLiteral("sm")), theme.radius(QStringLiteral("sm")));
        painter.setFont(badgeFont);
        painter.setPen(theme.color(m_attention ? QStringLiteral("color.state.modified") : QStringLiteral("color.text.primary")));
        painter.drawText(badge, Qt::AlignCenter, m_badge);
        content.setRight(int(badge.left()) - padding);
    }

    // Name over its one-line explanation.
    QFont titleFont = themeFont(QStringLiteral("md"));
    titleFont.setBold(true);
    const QFontMetrics titleMetrics(titleFont);
    const QFont hintFont = themeFont(QStringLiteral("sm"));
    const QFontMetrics hintMetrics(hintFont);
    const bool showHint = !m_hint.isEmpty() && !m_compact;
    const int block = titleMetrics.height() + (showHint ? hintMetrics.height() : 0);
    const int top = content.center().y() - block / 2;
    painter.setFont(titleFont);
    painter.setPen(theme.color(isEnabled() ? QStringLiteral("color.text.primary") : QStringLiteral("color.text.disabled")));
    const int dot = m_dotWords.isEmpty() ? 0 : std::max(6, theme.size(QStringLiteral("glyph"), 12) / 2);
    const int dotGap = dot > 0 ? themeSpace(QStringLiteral("xs")) + 1 : 0;
    const QString title = titleMetrics.elidedText(text(), Qt::ElideRight, content.width() - dot - dotGap);
    painter.drawText(QRect(content.left(), top, content.width(), titleMetrics.height()), Qt::AlignLeft | Qt::AlignVCenter, title);
    if (dot > 0) {
        const qreal x = content.left() + fittingWidth(titleFont, title) + dotGap;
        painter.setPen(Qt::NoPen);
        painter.setBrush(theme.color(QStringLiteral("color.keptWork")));
        painter.drawEllipse(QRectF(x, top + (titleMetrics.height() - dot) / 2.0, dot, dot));
    }
    if (showHint) {
        painter.setFont(hintFont);
        painter.setPen(theme.color(QStringLiteral("color.text.muted")));
        painter.drawText(QRect(content.left(), top + titleMetrics.height(), content.width(), hintMetrics.height()),
                         Qt::AlignLeft | Qt::AlignVCenter, hintMetrics.elidedText(m_hint, Qt::ElideRight, content.width()));
    }

    if (hasFocus() && window()->testAttribute(Qt::WA_KeyboardFocusChange))
        paintFocusRing(painter, rect(), theme.radius(QStringLiteral("md")));
}

RailNav::RailNav(QWidget *parent)
    : QWidget(parent)
    , m_group(new QButtonGroup(this))
    , m_layout(new QVBoxLayout(this))
{
    m_group->setExclusive(true);
    m_layout->setContentsMargins(0, 0, 0, 0);
    m_layout->setSpacing(Theme::instance().size(QStringLiteral("rowGap"), 2));
    connect(m_group, &QButtonGroup::idClicked, this, [this](int id) { emit currentChanged(id); });
}

int RailNav::addTab(const QString &title, const QString &hint, const QString &iconName)
{
    auto *card = new RailNavCard(this);
    card->setTitle(title);
    card->setHint(hint);
    card->setIconName(iconName);
    const int index = int(m_cards.size());
    m_cards.append(card);
    m_group->addButton(card, index);
    m_layout->addWidget(card);
    if (index == 0)
        card->setChecked(true);
    return index;
}

void RailNav::setTitle(int index, const QString &title)
{
    if (RailNavCard *card = m_cards.value(index))
        card->setTitle(title);
}

void RailNavCard::setShortcutId(const QString &id)
{
    m_shortcutId = id;
    setToolTip(Shortcuts::tip(m_hint, id));
}

void RailNavCard::setDot(const QString &words)
{
    if (words == m_dotWords)
        return;
    m_dotWords = words;
    const QString tip = m_shortcutId.isEmpty() ? m_hint : Shortcuts::tip(m_hint, m_shortcutId);
    setToolTip(words.isEmpty() ? tip : words + QLatin1Char('\n') + tip);
    setAccessibleDescription(words);
    update();
}

void RailNav::setDot(int index, const QString &words)
{
    if (RailNavCard *card = m_cards.value(index))
        card->setDot(words);
}

void RailNav::setShortcutId(int index, const QString &id)
{
    if (RailNavCard *card = m_cards.value(index))
        card->setShortcutId(id);
}

void RailNav::setHint(int index, const QString &hint)
{
    if (RailNavCard *card = m_cards.value(index))
        card->setHint(hint);
}

void RailNav::setBadge(int index, const QString &badge, bool attention)
{
    if (RailNavCard *card = m_cards.value(index))
        card->setBadge(badge, attention);
}

void RailNav::setIconColor(int index, const QString &colorToken)
{
    if (RailNavCard *card = m_cards.value(index)) {
        card->setProperty(kIconColorProperty, colorToken);
        card->update();
    }
}

void RailNav::setCompact(bool compact)
{
    for (RailNavCard *card : std::as_const(m_cards))
        card->setCompact(compact);
}

void RailNav::setCardVisible(int index, bool visible)
{
    if (RailNavCard *card = m_cards.value(index))
        card->setVisible(visible);
}

QWidget *RailNav::takeCard(int index)
{
    RailNavCard *card = m_cards.value(index);
    if (card)
        m_layout->removeWidget(card);
    return card;
}

int RailNav::currentIndex() const
{
    return m_group->checkedId();
}

void RailNav::setCurrentIndex(int index)
{
    RailNavCard *card = m_cards.value(index);
    if (!card || card->isChecked())
        return;
    card->setChecked(true);
    emit currentChanged(index);
}

} // namespace gitease::ui
