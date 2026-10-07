#pragma once

#include <QStyledItemDelegate>

class QAbstractItemView;

namespace gitease::ui {

/// What every list row in GitEase shares (docs/ui/07): the row as a card of its own a couple of
/// pixels from the next, its hover fading in and out (HoverFader), the quiet selected fill, and a
/// focus ring while the keyboard is on it. Delegates draw their content on top.
class RowDelegateBase : public QStyledItemDelegate {
    Q_OBJECT
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    /// Whether the click that just ended on `view` pressed a control drawn in a row (a lock, a
    /// Decide… button) rather than the row itself; reading it clears it.
    static bool takeControlClick(QAbstractItemView *view);
    /// Marks the click now ending on the view behind `option` as one on a control in a row, so what
    /// follows a click on the row (opening the floating viewer) leaves it alone.
    static void markControlClick(const QStyleOptionViewItem &option);

protected:

    /// How a row's background is drawn.
    enum class RowSurface {
        Card,    ///< a raised card: a file, a snapshot
        Heading, ///< no card at rest, only hover and selection: a folder, a group heading
    };

    /// The card inside `option.rect`, less the gap that separates it from the next row.
    static QRect cardRect(const QStyleOptionViewItem &option);
    /// Draws the row's card in `fillToken`, its hover and selection for `surface`, and the focus
    /// ring; returns the card.
    static QRect paintRowBackground(QPainter &painter, const QStyleOptionViewItem &option, RowSurface surface,
                                    const QString &fillToken);
};

} // namespace gitease::ui
