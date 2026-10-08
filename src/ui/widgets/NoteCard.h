#pragma once

#include "core/notes/Notes.h"

#include <QColor>
#include <QList>
#include <QRect>
#include <QRectF>

#include <utility>

#include <functional>

class QPainter;

namespace gitease::ui::NoteCard {

/// How big a note card is drawn: small under a snapshot in the rail, roomy in the Notes view.
struct Style {
    QString fontToken;   ///< the type-scale step for the message and the name
    int avatar = 16;     ///< avatar diameter in pixels
    int padding = 4;     ///< space inside the card around its content
};

/// The rail's child rows under a snapshot.
Style compact();
/// The Notes view, where the notes are what is being read.
Style roomy();

/// Who is using GitEase (their note userId), so a note tagging them carries an "@ you" mark.
void setMyUserId(const QString &userId);
/// Whether `note` tags the person using GitEase.
bool tagsMe(const core::Note &note);

/// Remembers who saves in the project (name, email), so "@Ada Moreno" in a message is drawn as one tag in
/// Ada's avatar colour. People are added, never forgotten; a name nobody has is drawn in the accent colour.
void rememberPeople(const QList<std::pair<QString, QString>> &namesAndEmails);

/// Tells the cards whether a file is in the project, so a reference to one that is gone is drawn
/// struck through and does nothing; unset, every file counts as present.
void setFileExists(std::function<bool(const QString &)> exists);

/// Every "#file" reference in a card drawn at `card`, in reading order: its file and where it is.
QList<std::pair<QString, QRectF>> fileRefRects(const QRect &card, const core::Note &note, const Style &style);

/// The file a "#file" reference at `point` in a card drawn at `card` points to, or empty.
QString fileRefAt(const QRect &card, const core::Note &note, const Style &style, const QPoint &point);

/// How tall a card is at `cardWidth` pixels with its message wrapped.
int height(const core::Note &note, int cardWidth, const Style &style);

/// Draws one note as a message card inside `card`: a coloured edge in `accent`, the avatar
/// (coloured from `email` when known, so it matches the person's snapshots), name, time, what it
/// is about, and the whole message wrapped.
void paint(QPainter &painter, const QRect &card, const core::Note &note, const QString &email, const QColor &accent,
           const Style &style, bool selected, bool hovered, bool focused);

} // namespace gitease::ui::NoteCard
