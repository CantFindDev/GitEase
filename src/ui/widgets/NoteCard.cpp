#include "ui/widgets/NoteCard.h"

#include "core/i18n/Localization.h"
#include "ui/components/Paint.h"
#include "ui/theme/Theme.h"
#include "ui/widgets/TimelineDelegate.h"

#include <QAbstractTextDocumentLayout>
#include <QDateTime>
#include <QPainter>
#include <QRegularExpression>
#include <QTextDocument>

#include <algorithm>
#include <cmath>

namespace gitease::ui::NoteCard {
namespace {

int accentWidth()
{
    return Theme::instance().size(QStringLiteral("note.accent"), 3);
}

/// The height of the name line: the taller of the avatar and the text beside it.
int headerHeight(const Style &style)
{
    return std::max(style.avatar, QFontMetrics(themeFont(style.fontToken)).height());
}

/// The width the message wraps at inside a card `cardWidth` wide.
int textWidth(int cardWidth)
{
    return std::max(40, cardWidth - accentWidth() - 2 * themeSpace(QStringLiteral("sm")));
}

/// The person using GitEase, for the "@ you" mark.
QString &myUserId()
{
    static QString id;
    return id;
}

/// The message laid out `width` wide in `font`, every "@tag" in the accent colour.
void layOut(QTextDocument &document, const QString &text, const QFont &font, int width)
{
    static const QRegularExpression tag(QStringLiteral("(^|[^\\w])(@[\\w.-]+)"), QRegularExpression::UseUnicodePropertiesOption);
    const QString primary = Theme::instance().color(QStringLiteral("color.text.primary")).name();
    const QString accent = Theme::instance().color(QStringLiteral("color.accent.text")).name();
    QString html = text.toHtmlEscaped();
    html.replace(tag, QStringLiteral("\\1<span style=\"color:%1\">\\2</span>").arg(accent));
    html.replace(QLatin1Char('\n'), QStringLiteral("<br>"));
    document.setDocumentMargin(0);
    document.setDefaultFont(font);
    document.setDefaultStyleSheet(QStringLiteral("body { color: %1; }").arg(primary));
    document.setHtml(QStringLiteral("<body>") + html + QStringLiteral("</body>"));
    document.setTextWidth(width);
}

} // namespace

Style compact()
{
    return {QStringLiteral("sm"), Theme::instance().size(QStringLiteral("note.avatar"), 16), themeSpace(QStringLiteral("xs"))};
}

Style roomy()
{
    return {QStringLiteral("md"), Theme::instance().size(QStringLiteral("avatar.md"), 24), themeSpace(QStringLiteral("sm"))};
}

void setMyUserId(const QString &userId)
{
    myUserId() = userId;
}

bool tagsMe(const core::Note &note)
{
    return core::mentionsPerson(note, myUserId());
}

int height(const core::Note &note, int cardWidth, const Style &style)
{
    QTextDocument document;
    layOut(document, note.text, themeFont(style.fontToken), textWidth(cardWidth));
    return headerHeight(style) + int(std::ceil(document.size().height())) + 3 * style.padding;
}

void paint(QPainter &painter, const QRect &card, const core::Note &note, const QString &email, const QColor &accent,
           const Style &style, bool selected, bool hovered, bool focused)
{
    const Theme &theme = Theme::instance();
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    CardStyle look;
    look.fillToken = QStringLiteral("color.bg.panel");
    look.radiusToken = QStringLiteral("sm");
    look.selected = selected;
    look.hovered = hovered;
    paintCard(painter, card, look);
    const int accentSide = accentWidth();
    painter.setPen(Qt::NoPen);
    painter.setBrush(accent);
    painter.drawRoundedRect(QRectF(card.left(), card.top(), accentSide, card.height()), accentSide / 2.0, accentSide / 2.0);
    if (focused)
        paintFocusRing(painter, card, theme.radius(QStringLiteral("sm")));

    const int side = themeSpace(QStringLiteral("sm"));
    const QRect inner = card.adjusted(accentSide + side, style.padding, -side, -style.padding);
    const int header = headerHeight(style);
    paintAvatar(painter, QRectF(inner.left(), inner.top() + (header - style.avatar) / 2.0, style.avatar, style.avatar),
                note.author, email);

    const QFont body = themeFont(style.fontToken);
    const QFont small = themeFont(QStringLiteral("sm"));
    QFont nameFont = body;
    nameFont.setBold(true);
    const QFontMetrics nameMetrics(nameFont);
    QString meta = TimelineDelegate::friendlyTime(note.when, QDateTime::currentDateTime());
    if (tagsMe(note))
        meta = core::L(QStringLiteral("notes.tagsYou")) + QStringLiteral(" · ") + meta;
    if (note.edited)
        meta += QStringLiteral(" ") + core::L(QStringLiteral("rail.note.edited"));
    if (!note.file.isEmpty())
        meta += QStringLiteral(" · ") + core::L(QStringLiteral("rail.note.onFile"), {{QStringLiteral("file"), note.file.section(QLatin1Char('/'), -1)}});
    const int nameLeft = inner.left() + style.avatar + themeSpace(QStringLiteral("xs"));
    const int nameWidth = std::min(nameMetrics.horizontalAdvance(note.author), std::max(0, inner.right() - nameLeft) / 2);
    painter.setFont(nameFont);
    painter.setPen(theme.color(QStringLiteral("color.text.primary")));
    painter.drawText(QRect(nameLeft, inner.top(), nameWidth, header), Qt::AlignLeft | Qt::AlignVCenter,
                     nameMetrics.elidedText(note.author, Qt::ElideRight, nameWidth));
    const int metaLeft = nameLeft + nameWidth + themeSpace(QStringLiteral("xs"));
    const int metaWidth = std::max(0, inner.right() - metaLeft);
    painter.setFont(small);
    painter.setPen(theme.color(QStringLiteral("color.text.muted")));
    painter.drawText(QRect(metaLeft, inner.top(), metaWidth, header), Qt::AlignLeft | Qt::AlignVCenter,
                     QFontMetrics(small).elidedText(meta, Qt::ElideMiddle, metaWidth));

    QTextDocument document;
    layOut(document, note.text, body, textWidth(card.width()));
    painter.translate(inner.left(), inner.top() + header + style.padding);
    QAbstractTextDocumentLayout::PaintContext context;
    context.clip = QRectF(0, 0, textWidth(card.width()), inner.bottom() - inner.top() - header);
    document.documentLayout()->draw(&painter, context);
    painter.restore();
}

} // namespace gitease::ui::NoteCard
