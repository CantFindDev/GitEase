#pragma once

#include "core/model/Snapshot.h"

#include <QDate>
#include <QDateTime>
#include <QList>
#include <QString>

namespace gitease::core {

// Who saved how much, and how evenly, for the Activity section. Pure: the view hands it every
// snapshot of the project and gets back the people in order, with what the charts draw.

/// How far back the Activity section looks.
enum class ActivityRange {
    Month,     ///< the last 30 days, a day per bar
    Quarter,   ///< the last 90 days, a week per bar
    Year,      ///< the last 365 days, a week per bar
    Everything ///< from the project's first snapshot
};

/// What the list of people is ordered by.
enum class ActivityOrder {
    Overall,  ///< snapshots weighed by steadiness (PersonActivity::score)
    Count,    ///< most snapshots first
    Steadiest ///< most even first; people with too little to tell come last
};

/// How evenly somebody's snapshots are spread, in words.
enum class Steadiness {
    Unknown, ///< too few snapshots, or too short a time, to tell
    Bursts,  ///< most of the work came close together
    Uneven,  ///< busy at some times, quiet at others
    Steady   ///< about the same every day, or every week
};

/// One person's part of the time looked at.
struct PersonActivity {
    QString name;  ///< the name on their newest snapshot
    QString email; ///< lower-cased; what tells people apart
    int count = 0; ///< snapshots in the time looked at
    int activeDays = 0; ///< different days with at least one snapshot
    /// 0 (everything at once) to 1 (the same every day, or every week), or -1 when there is too little to tell.
    double steadiness = -1;
    double score = 0; ///< count weighed by steadiness: what Overall orders by
    /// Their place in the project's whole history by number of snapshots, 0 = most: what a chart
    /// picks their colour by, so it stays theirs whatever the range and the order.
    int series = 0;
    QList<int> perBar;         ///< snapshots in each bar, oldest first; as long as ActivitySummary::barStarts
    QList<Snapshot> snapshots; ///< theirs in the time looked at, newest first

    /// `steadiness` in words.
    Steadiness kind() const;
};

/// Everything the Activity section shows for one range.
struct ActivitySummary {
    QList<PersonActivity> people; ///< in the order asked for
    QList<QDate> barStarts;       ///< the first day of each bar, oldest first
    int barDays = 1;              ///< how many days a bar covers
    int total = 0;                ///< snapshots in the time looked at

    bool isEmpty() const { return total == 0; }
};

/// How evenly `perBar` is spread: 1 minus the Gini coefficient, so 2 in every bar is 1 and 15 in
/// one bar of four with 1 in another is about 0.28. An empty or all-zero list is 0.
double evenness(const QList<int> &perBar);

/// Sums up `snapshots` (any order; the ones that bring a version in should be left out by the
/// caller) for `range` ending on `today`. A person is whoever shares an email, whatever its letter
/// case; with no email, a name. Steadiness is how evenly a person's snapshots fall on the days, or
/// failing that the weeks (a few every week is steady too), from their first snapshot in the
/// project, or from the start of the range when they began before it, to today: someone who
/// joined last week is not marked down for the months before.
ActivitySummary summariseActivity(const QList<Snapshot> &snapshots, ActivityRange range, ActivityOrder order, const QDate &today);

} // namespace gitease::core
