#pragma once

#include <QColor>
#include <QDate>
#include <QList>
#include <QString>
#include <QWidget>

namespace gitease::ui {

/// One colour of an Activity chart: a person, or everyone past the theme's chart colours as one.
struct ActivitySeries {
    QString key;       ///< the person's email; empty for "Everyone else"
    QString name;
    QColor color;
    int count = 0;     ///< snapshots in the time looked at
    QList<int> perBar; ///< snapshots in each bar, oldest first
};

/// Snapshots over time: one stacked bar per day, week or 30 days, a colour per person. Hovering a
/// bar says when it was and who saved how much in it.
class ActivityBars final : public QWidget {
    Q_OBJECT
public:
    explicit ActivityBars(QWidget *parent = nullptr);

    /// What to draw: `series` bottom to top, and the first day of each bar, which covers `barDays` days.
    void setData(const QList<ActivitySeries> &series, const QList<QDate> &barStarts, int barDays);
    /// Draws every series but `key` faintly; an empty key draws all of them in full.
    void setHighlighted(const QString &key);

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void leaveEvent(QEvent *event) override;

private:
    /// Where the bars are drawn, inside the axis labels.
    QRectF plotRect() const;
    /// The bar under `x`, or -1.
    int barAt(qreal x) const;
    /// The days bar `bar` covers, in words ("3 Oct" or "29 Sep – 5 Oct").
    QString barLabel(int bar) const;
    /// How many snapshots bar `bar` holds.
    int barTotal(int bar) const;
    /// The top of the scale: the fullest bar rounded up to a round number.
    int scaleTop() const;

    QList<ActivitySeries> m_series;
    QList<QDate> m_barStarts;
    int m_barDays = 1;
    QString m_highlighted;
    int m_hovered = -1;
};

/// Who saved how much: a ring with a part per person and the number of snapshots in its middle.
/// Hovering a part names the person, their snapshots and their share.
class ActivityDonut final : public QWidget {
    Q_OBJECT
public:
    explicit ActivityDonut(QWidget *parent = nullptr);

    void setData(const QList<ActivitySeries> &series);
    /// Draws every part but `key`'s faintly; an empty key draws all of them in full.
    void setHighlighted(const QString &key);

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void leaveEvent(QEvent *event) override;

private:
    /// The square the ring is drawn in.
    QRectF ringRect() const;
    /// The part under `point`, or -1.
    int partAt(const QPointF &point) const;

    QList<ActivitySeries> m_series;
    int m_total = 0;
    QString m_highlighted;
    int m_hovered = -1;
};

/// The key to the charts' colours: a swatch, the name and that person's share, a line each.
class ActivityLegend final : public QWidget {
    Q_OBJECT
public:
    explicit ActivityLegend(QWidget *parent = nullptr);

    void setData(const QList<ActivitySeries> &series);

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    /// The height of one line.
    int lineHeight() const;

    QList<ActivitySeries> m_series;
    int m_total = 0;
};

/// The share `count` is of `total`, in words ("35%", or "<1%" for a sliver).
QString activityShare(int count, int total);

} // namespace gitease::ui
