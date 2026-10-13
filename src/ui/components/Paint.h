#pragma once

#include "core/model/FileChange.h"

#include <QColor>
#include <QPixmap>
#include <QPainterPath>
#include <QRectF>
#include <QSizeF>
#include <QString>

class QFont;
class QPainter;

namespace gitease::ui {

// The shared drawing primitives every Studio component and delegate paints with, so a card, a
// chip or a focus ring looks the same wherever it appears (docs/ui/07 §0). Colours and sizes are
// theme tokens, read at paint time.

// How a card is filled and outlined. The state flags choose the variant; no call site picks colours.
struct CardStyle {
    QString fillToken = QStringLiteral("color.bg.raised");
    QString radiusToken = QStringLiteral("md");
    QString hoverToken = QStringLiteral("color.bg.hover");
    bool hovered = false;
    bool selected = false;
    bool outlined = false; // a quiet subtle outline even when not selected
    /// How hovered, 0 to 1, when the hover fades (HoverFader); -1 uses `hovered` as it is.
    qreal hoverAmount = -1;
    /// How much of the "just arrived" highlight is left, 0 to 1 (a new snapshot in the rail).
    qreal arrival = 0;
};

// Fills and outlines a rounded card using theme tokens; the single source of card drawing.
void paintCard(QPainter &painter, const QRectF &rect, const CardStyle &style);

/// The whole pixels `text` needs in `font`, rounded up: at fractional display scaling a rounded-down
/// width makes elidedText() shorten text that would have fitted.
int fittingWidth(const QFont &font, const QString &text);

/// The room kept around a raised panel's body for its painted shadow.
int raisedPanelMargin();
/// Draws a panel floating over a canvas: a soft shadow and a raised rounded body `margin` inside `rect`.
void paintRaisedPanel(QPainter &painter, const QRectF &rect, int margin);

// Draws the keyboard focus ring just inside `rect`, following `radius`.
void paintFocusRing(QPainter &painter, const QRectF &rect, qreal radius);

// The registry icon and colour token for a kind of change, so every list marks a change the same way.
QString stateIconName(core::ChangeKind kind);
QString stateColorToken(core::ChangeKind kind);

// Draws a status glyph (its shape and its colour) centred in `rect`.
void paintStatusGlyph(QPainter &painter, const QRectF &rect, core::ChangeKind kind);

// The look of a chip: a quiet neutral label, a selected-looking accent one, or a version's name
// with its colour dot.
/// Draws a snapshot's lane node of `node` px centred at `centre`: a diamond, filled when saved
/// online or `hollow` (filled with `hollowFill`) when not uploaded, `ringed` where the project
/// folder is. The shape carries the meaning; the rail and the marks legend share it.
void paintNodeGlyph(QPainter &painter, const QPointF &centre, qreal node, const QColor &color, const QColor &hollowFill,
                    bool hollow, bool ringed);

// Strong is the accent chip filled and outlined, for drawing on a selected surface.
enum class ChipStyle { Neutral, Accent, Strong, Version };

// The size a chip needs for `text` in `font`, including its dot when it has one.
QSizeF chipSize(const QString &text, const QFont &font, ChipStyle style);

// Draws a chip at `rect`'s top-left, sized by chipSize(). `dot` is the version colour for
// ChipStyle::Version and ignored otherwise.
void paintChip(QPainter &painter, const QRectF &rect, const QString &text, const QFont &font,
               ChipStyle style, const QColor &dot = {});

/// The size a tag chip needs for `text` in `font`.
QSizeF tagChipSize(const QString &text, const QFont &font);
/// Draws a snapshot tag at `rect`'s top-left, sized by tagChipSize(): `color` washed in behind its
/// name, which is written in the same colour.
void paintTagChip(QPainter &painter, const QRectF &rect, const QString &text, const QFont &font, const QColor &color);
/// Draws the small round (+) that adds a tag, glyph-sized and centred in `rect`; brighter while `hovered`.
void paintAddCircle(QPainter &painter, const QRectF &rect, bool hovered);
/// Draws a change mark in `rect`: a rounded square filled with the change's colour (edited yellow,
/// new green, deleted red, renamed blue, two-sided orange) and its glyph in the mark ink.
void paintChangeBadge(QPainter &painter, const QRectF &rect, core::ChangeKind kind);

// Draws an avatar: the person's profile picture when GitEase knows one, otherwise the capybara
// their email (or name) always gets (capybaraFor).
/// How round a profile picture's corners are for a picture `side` wide: profile pictures are rounded
/// squares (the owner, 2026-10-06), `size.avatar.roundness` of their side.
qreal avatarRadius(qreal side);
/// The shape of a profile picture filling the square `square`.
QPainterPath avatarShape(const QRectF &square);

void paintAvatar(QPainter &painter, const QRectF &rect, const QString &name, const QString &email);
/// Draws an avatar from `picture`, or the person's capybara when it is null.
void paintAvatar(QPainter &painter, const QRectF &rect, const QString &name, const QString &email, const QPixmap &picture);

} // namespace gitease::ui
