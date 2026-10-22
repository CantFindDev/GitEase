#include "ui/shell/RailFold.h"

#include "core/i18n/Localization.h"
#include "ui/components/Paint.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Motion.h"
#include "ui/theme/Theme.h"

#include <QPainter>
#include <QVBoxLayout>
#include <QVariantAnimation>

namespace gitease::ui {

RailFoldHeader::RailFoldHeader(QWidget *parent)
    : QAbstractButton(parent)
{
    setAttribute(Qt::WA_Hover);
    setCursor(Qt::PointingHandCursor);
    setFocusPolicy(Qt::StrongFocus);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    connect(&Theme::instance(), &Theme::changed, this, QOverload<>::of(&QWidget::update));
    updateWords();
}

void RailFoldHeader::setFolded(bool folded)
{
    if (folded == m_folded)
        return;
    m_folded = folded;
    updateWords();
    update();
}

void RailFoldHeader::setIcons(const QStringList &icons)
{
    m_icons = icons;
    update();
}

void RailFoldHeader::setCurrentIcon(const QString &icon)
{
    if (icon == m_currentIcon)
        return;
    m_currentIcon = icon;
    update();
}

void RailFoldHeader::setDot(const QString &words)
{
    if (words == m_dotWords)
        return;
    m_dotWords = words;
    updateWords();
    update();
}

void RailFoldHeader::updateWords()
{
    const QString title = core::L(m_folded ? QStringLiteral("rail.fold.more") : QStringLiteral("rail.fold.hide"));
    const QString tip = core::L(m_folded ? QStringLiteral("rail.fold.moreHint") : QStringLiteral("rail.fold.hideHint"));
    setText(title);
    setAccessibleName(title);
    setAccessibleDescription(m_folded && !m_dotWords.isEmpty() ? m_dotWords + QLatin1Char('\n') + tip : tip);
    setToolTip(accessibleDescription());
}

QSize RailFoldHeader::sizeHint() const
{
    return {200, Theme::instance().rowHeight(QStringLiteral("controlSmall"), themeFont(QStringLiteral("md")),
                                             themeSpace(QStringLiteral("xs")))};
}

QSize RailFoldHeader::minimumSizeHint() const
{
    return {120, sizeHint().height()};
}

void RailFoldHeader::paintEvent(QPaintEvent *)
{
    const Theme &theme = Theme::instance();
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);

    // Folded it is always a card, so it reads as something to open; open, only on hover.
    CardStyle style;
    style.fillToken = m_folded ? QStringLiteral("color.bg.card") : QStringLiteral("color.bg.base");
    style.hoverToken = m_folded ? QStringLiteral("color.bg.cardHover") : QStringLiteral("color.bg.hover");
    style.radiusToken = QStringLiteral("sm");
    style.hovered = underMouse();
    if (m_folded || underMouse())
        paintCard(painter, rect(), style);

    const int padding = themeSpace(QStringLiteral("sm"));
    const int gap = themeSpace(QStringLiteral("xs"));
    const int iconSize = theme.size(QStringLiteral("icon.sm"), 16);
    QRect content = rect().adjusted(padding + 2, 0, -padding, 0);
    const QString inkToken = m_folded ? QStringLiteral("color.text.primary") : QStringLiteral("color.text.muted");

    painter.drawPixmap(QRect(content.left(), content.center().y() - iconSize / 2, iconSize, iconSize),
                       Icons::instance().pixmap(m_folded ? QStringLiteral("chevron-up") : QStringLiteral("chevron-down"),
                                                iconSize, inkToken));
    content.setLeft(content.left() + iconSize + padding + 2);

    QFont titleFont = themeFont(m_folded ? QStringLiteral("md") : QStringLiteral("sm"));
    titleFont.setBold(m_folded);
    const int titleWidth = fittingWidth(titleFont, text());
    const int dot = m_folded && !m_dotWords.isEmpty() ? std::max(6, theme.size(QStringLiteral("glyph"), 12) / 2) : 0;
    const int dotGap = dot > 0 ? gap + 1 : 0;

    // The sections inside, from the right, as many as fit beside the name.
    if (m_folded) {
        int right = content.right();
        const int left = content.left() + titleWidth + dot + dotGap + padding;
        for (qsizetype i = m_icons.size() - 1; i >= 0; --i) {
            if (right - iconSize < left)
                break;
            const QString &icon = m_icons.at(i);
            const QString token = icon == m_currentIcon ? QStringLiteral("color.accent.text") : QStringLiteral("color.text.muted");
            painter.drawPixmap(QRect(right - iconSize + 1, content.center().y() - iconSize / 2, iconSize, iconSize),
                               Icons::instance().pixmap(icon, iconSize, token));
            right -= iconSize + gap;
        }
    }

    painter.setFont(titleFont);
    painter.setPen(theme.color(inkToken));
    const QFontMetrics metrics(titleFont);
    const QString title = metrics.elidedText(text(), Qt::ElideRight, content.width() - dot - dotGap);
    painter.drawText(content, Qt::AlignLeft | Qt::AlignVCenter, title);
    if (dot > 0) {
        const qreal x = content.left() + fittingWidth(titleFont, title) + dotGap;
        painter.setPen(Qt::NoPen);
        painter.setBrush(theme.color(QStringLiteral("color.keptWork")));
        painter.drawEllipse(QRectF(x, content.center().y() - dot / 2.0, dot, dot));
    }

    if (hasFocus() && window()->testAttribute(Qt::WA_KeyboardFocusChange))
        paintFocusRing(painter, rect(), theme.radius(QStringLiteral("sm")));
}

RailFold::RailFold(QWidget *body, QWidget *parent)
    : QWidget(parent)
    , m_header(new RailFoldHeader(this))
    , m_body(body)
    , m_glide(new QVariantAnimation(this))
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(Theme::instance().size(QStringLiteral("rowGap"), 2));
    layout->addWidget(m_header);
    layout->addWidget(m_body);
    m_body->hide();
    connect(m_header, &QAbstractButton::clicked, this, [this] { emit foldRequested(!m_folded); });
    connect(m_glide, &QVariantAnimation::valueChanged, this, [this](const QVariant &value) { m_body->setMaximumHeight(value.toInt()); });
    connect(m_glide, &QVariantAnimation::finished, this, [this] {
        if (m_folded)
            m_body->hide();
        else
            m_body->setMaximumHeight(QWIDGETSIZE_MAX); // the sections inside may still come and go
    });
}

void RailFold::setFolded(bool folded, bool animate)
{
    m_folded = folded;
    m_header->setFolded(folded);
    m_glide->stop();
    const int duration = animate ? Motion::duration(QStringLiteral("normal")) : 0;
    const int full = m_body->sizeHint().height();
    if (duration <= 0) {
        m_body->setMaximumHeight(QWIDGETSIZE_MAX);
        m_body->setVisible(!folded);
        return;
    }
    const int from = m_body->isVisible() ? std::min(m_body->height(), full) : 0;
    m_body->setMaximumHeight(from);
    m_body->show();
    m_glide->setDuration(duration);
    m_glide->setEasingCurve(QEasingCurve::OutCubic);
    m_glide->setStartValue(from);
    m_glide->setEndValue(folded ? 0 : full);
    m_glide->start();
}

} // namespace gitease::ui
