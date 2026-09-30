#pragma once

#include <QObject>
#include <QPersistentModelIndex>

class QAbstractItemView;
class QStyleOptionViewItem;

namespace gitease::ui {

namespace Motion {
class Tween;
}

/// Fades the hover fill of an item view's rows in and out (docs/ui/08 §6): one glide for the row
/// the pointer is on and one for the row it just left, however many rows the view has.
class HoverFader final : public QObject {
    Q_OBJECT
public:
    /// How hovered the row `option` paints is, from 0 to 1. The first call for a view starts
    /// fading it, so a delegate only has to ask; `option.index` must be set.
    static qreal amount(const QStyleOptionViewItem &option);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    explicit HoverFader(QAbstractItemView *view);
    /// Moves the hover to `index` (invalid: to no row), fading the old row out.
    void hoverOn(const QModelIndex &index);

    QAbstractItemView *m_view;
    QPersistentModelIndex m_in;
    QPersistentModelIndex m_out;
    Motion::Tween *m_fadeIn;
    Motion::Tween *m_fadeOut;
};

} // namespace gitease::ui
