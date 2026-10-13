#pragma once

#include <QDateTime>
#include <QStyledItemDelegate>

namespace gitease::ui {

// Paints one timeline row: a day heading when the day changes, the version lanes with
// "started" (→) and "brought in" (←) arrows, the snapshot dot, version labels, the description,
// who and when, and a "not uploaded" mark.
class TimelineDelegate final : public QStyledItemDelegate {
    Q_OBJECT
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    static QColor laneColor(int colorIndex);
    static QString dayHeading(const QDate &date, const QDate &today);
    static QString friendlyTime(const QDateTime &when, const QDateTime &now);
    /// The date and time for a snapshot's own page, said once: today's and yesterday's also say how long ago.
    static QString fullTime(const QDateTime &when, const QDateTime &now);

    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override;
};

} // namespace gitease::ui
