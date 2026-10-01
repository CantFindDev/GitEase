#include "ui/widgets/NoteCard.h"

#include "core/i18n/Localization.h"
#include "core/notes/NoteRefs.h"
#include "ui/components/Paint.h"
#include "ui/theme/Theme.h"
#include "ui/widgets/TimelineDelegate.h"

#include <QAbstractTextDocumentLayout>
#include <QDateTime>
#include <QPainter>
#include <QRegularExpression>
#include <QTextBlock>
#include <QTextDocument>
#include <QTextLayout>
#include <QUrl>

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

/// Whether a referenced file is in the project; unset, every file is.
std::function<bool(const QString &)> &fileExists()
{
    static std::function<bool(const QString &)> exists;
    return exists;
}

/// The message laid out `width` wide in `font`: every "@tag" in the accent colour, every "#file"
/// reference a link in it, or struck through when the file is gone.
void layOut(QTextDocument &document, const QString &text, const QFont &font, int width)
{
    static const QRegularExpression tag(QStringLiteral("(^|[^\\w])(@[\\w.-]+)"), QRegularExpression::UseUnicodePropertiesOption);
    const QString primary = Theme::instance().color(QStringLiteral("color.text.primary")).name();
    const QString accent = Theme::instance().color(QStringLiteral("color.accent.text")).name();
    const QString muted = Theme::instance().color(QStringLiteral("color.text.muted")).name();
    QString html;
    for (const core::NoteRun &run : core::parseNoteText(text)) {
        if (!run.isFile) {
            QString words = run.text.toHtmlEscaped();
            words.replace(tag, QStringLiteral("\\1<span style=\"color:%1\">\\2</span>").arg(accent));
            html += words;
            continue;
        }
        const QString name = (QLatin1Char('#') + run.text.section(QLatin1Char('/'), -1)).toHtmlEscaped();
        if (fileExists() && !fileExists()(run.text)) {
            html += QStringLiteral("<span style=\"color:%1; text-decoration:line-through\">%2</span>").arg(muted, name);
            continue;
        }
        html += QStringLiteral("<a href=\"%1\" style=\"color:%2; text-decoration:none\"><b>%3</b></a>")
                    .arg(QString::fromLatin1(QUrl::toPercentEncoding(run.text)), accent, name);
    }
    html.replace(QLatin1Char('\n'), QStringLiteral("<br>"));
    document.setDocumentMargin(0);
    document.setDefaultFont(font);
    document.setDefaultStyleSheet(QStringLiteral("body { color: %1; }").arg(primary));
    document.setHtml(QStringLiteral("<body>") + html + QStringLiteral("</body>"));
    document.setTextWidth(width);
}

} // namespace

void setFileExists(std::function<bool(const QString &)> exists)
{
    fileExists() = std::move(exists);
}

QList<std::pair<QString, QRectF>> fileRefRects(const QRect &card, const core::Note &note, const Style &style)
{
    const int side = themeSpace(QStringLiteral("sm"));
    const QRect inner = card.adjusted(accentWidth() + side, style.padding, -side, -style.padding);
    QTextDocument document;
    layOut(document, note.text, themeFont(style.fontToken), textWidth(card.width()));
    const QPointF origin(inner.left(), inner.top() + headerHeight(style) + style.padding);
    QList<std::pair<QString, QRectF>> refs;
    for (QTextBlock block = document.begin(); block.isValid(); block = block.next()) {
        const QTextLayout *layout = block.layout();
        const QPointF blockAt = document.documentLayout()->blockBoundingRect(block).topLeft();
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const QTextFragment fragment = it.fragment();
            if (!fragment.isValid() || !fragment.charFormat().isAnchor())
                continue;
            const int start = fragment.position() - block.position();
            const int end = start + fragment.length();
            const QTextLine line = layout->lineForTextPosition(start);
            if (!line.isValid())
                continue;
            const qreal left = line.cursorToX(start);
            const qreal right = line.cursorToX(end);
            const QRectF rect(origin + blockAt + QPointF(left, line.y()), QSizeF(right - left, line.height()));
            refs.append({QUrl::fromPercentEncoding(fragment.charFormat().anchorHref().toLatin1()), rect});
        }
    }
    return refs;
}

QString fileRefAt(const QRect &card, const core::Note &note, const Style &style, const QPoint &point)
{
    const int side = themeSpace(QStringLiteral("sm"));
    const QRect inner = card.adjusted(accentWidth() + side, style.padding, -side, -style.padding);
    QTextDocument document;
    layOut(document, note.text, themeFont(style.fontToken), textWidth(card.width()));
    const QPointF local = QPointF(point) - QPointF(inner.left(), inner.top() + headerHeight(style) + style.padding);
    const QString anchor = document.documentLayout()->anchorAt(local);
    return anchor.isEmpty() ? QString() : QUrl::fromPercentEncoding(anchor.toLatin1());
}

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
