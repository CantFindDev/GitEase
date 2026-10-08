#include "ui/widgets/NoteCard.h"

#include "core/i18n/Localization.h"
#include "core/notes/NoteRefs.h"
#include "core/model/People.h"
#include "ui/components/Paint.h"
#include "ui/theme/Motion.h"
#include "ui/theme/Theme.h"
#include "ui/widgets/TimelineDelegate.h"

#include <QAbstractTextDocumentLayout>
#include <QDateTime>
#include <QPainter>
#include <QRegularExpression>
#include <QTextBlock>
#include <QTextCursor>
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

/// Everyone who saves in the project, by lower-case name: their email, for their avatar colour.
QHash<QString, QString> &peopleByName()
{
    static QHash<QString, QString> people;
    return people;
}

/// The text format property holding a tag's fill colour; a fragment with it is drawn on a rounded box.
constexpr int kMentionFill = QTextFormat::UserProperty + 1;

/// The colour of a tag: everyone's in the accent, a known person's in their avatar colour.
QColor mentionColor(const core::MentionSpan &span)
{
    const Theme &theme = Theme::instance();
    if (span.everyone || span.name.isEmpty())
        return theme.color(QStringLiteral("color.accent.base"));
    const QString email = peopleByName().value(span.name.toLower());
    return theme.avatarColor(core::People::avatarIndex(email, span.name, theme.avatarColorCount()));
}

/// Adds the plain words of a message at `cursor` in `plain`, every tag in it as a tinted run (kMentionFill)
/// that doesn't break across lines, with a narrow space either side so its box has room. A tag of everyone
/// or of the person using GitEase is tinted more strongly.
void insertWords(QTextCursor &cursor, const QString &words, const QTextCharFormat &plain)
{
    const Theme &theme = Theme::instance();
    const QColor primary = theme.color(QStringLiteral("color.text.primary"));
    qsizetype from = 0;
    for (const core::MentionSpan &span : core::mentionSpans(words, peopleByName().keys())) {
        cursor.insertText(words.mid(from, span.start - from), plain);
        const QColor color = mentionColor(span);
        QColor fill = color;
        const bool me = span.everyone
            || (!span.name.isEmpty() && !myUserId().isEmpty() && core::noteUserId(peopleByName().value(span.name.toLower())) == myUserId());
        fill.setAlphaF(theme.alpha(me ? QStringLiteral("alpha.mentionFillMe") : QStringLiteral("alpha.mentionFill"), 0.28));
        QTextCharFormat tag = plain;
        tag.setForeground(Motion::mix(color, primary, 0.45));
        tag.setFontWeight(QFont::DemiBold);
        tag.setProperty(kMentionFill, fill);
        QString shown = words.mid(span.start, span.length);
        shown.replace(QLatin1Char(' '), QChar(0x00A0));
        cursor.insertText(QChar(0x202F) + shown + QChar(0x202F), tag);
        from = span.start + span.length;
    }
    cursor.insertText(words.mid(from), plain);
}

/// The message laid out `width` wide in `font`: every "@tag" on a tinted rounded box (drawn by
/// paintMentions), every "#file" reference a link in the accent colour, or struck through when the file is gone.
void layOut(QTextDocument &document, const QString &text, const QFont &font, int width)
{
    const Theme &theme = Theme::instance();
    const QColor primary = theme.color(QStringLiteral("color.text.primary"));
    const QColor accent = theme.color(QStringLiteral("color.accent.text"));
    const QColor muted = theme.color(QStringLiteral("color.text.muted"));
    document.setDocumentMargin(0);
    document.setDefaultFont(font);
    QTextCursor cursor(&document);
    QTextCharFormat plain;
    plain.setForeground(primary);
    for (const core::NoteRun &run : core::parseNoteText(text)) {
        if (!run.isFile) {
            insertWords(cursor, run.text, plain);
            continue;
        }
        const QString name = QLatin1Char('#') + run.text.section(QLatin1Char('/'), -1);
        QTextCharFormat file = plain;
        if (fileExists() && !fileExists()(run.text)) {
            file.setForeground(muted);
            file.setFontStrikeOut(true);
        } else {
            file.setForeground(accent);
            file.setFontWeight(QFont::Bold);
            file.setAnchor(true);
            file.setAnchorHref(QString::fromLatin1(QUrl::toPercentEncoding(run.text)));
        }
        cursor.insertText(name, file);
    }
    document.setTextWidth(width);
}

/// Draws the rounded box behind every tag of a document laid out by layOut, line by line where one wraps.
void paintMentions(QPainter &painter, const QTextDocument &document)
{
    const qreal radius = themeRadius(QStringLiteral("sm"));
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    for (QTextBlock block = document.begin(); block.isValid(); block = block.next()) {
        const QTextLayout *layout = block.layout();
        const QPointF blockAt = document.documentLayout()->blockBoundingRect(block).topLeft();
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const QTextFragment fragment = it.fragment();
            if (!fragment.isValid() || !fragment.charFormat().hasProperty(kMentionFill))
                continue;
            painter.setBrush(fragment.charFormat().property(kMentionFill).value<QColor>());
            const int start = fragment.position() - block.position();
            const int end = start + fragment.length();
            for (int i = 0; i < layout->lineCount(); ++i) {
                const QTextLine line = layout->lineAt(i);
                const int from = std::max(start, line.textStart());
                const int to = std::min(end, line.textStart() + line.textLength());
                if (from >= to)
                    continue;
                const qreal left = line.cursorToX(from);
                const qreal right = line.cursorToX(to);
                painter.drawRoundedRect(QRectF(blockAt + QPointF(left, line.y()), QSizeF(right - left, line.height())), radius, radius);
            }
        }
    }
    painter.restore();
}

} // namespace

void rememberPeople(const QList<std::pair<QString, QString>> &namesAndEmails)
{
    for (const auto &[name, email] : namesAndEmails) {
        if (!name.trimmed().isEmpty())
            peopleByName().insert(name.trimmed().toLower(), email);
    }
}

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
    paintMentions(painter, document);
    QAbstractTextDocumentLayout::PaintContext context;
    context.clip = QRectF(0, 0, textWidth(card.width()), inner.bottom() - inner.top() - header);
    document.documentLayout()->draw(&painter, context);
    painter.restore();
}

} // namespace gitease::ui::NoteCard
