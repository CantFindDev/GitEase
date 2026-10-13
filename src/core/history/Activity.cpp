#include "core/history/Activity.h"

#include <QHash>
#include <QSet>

#include <algorithm>

namespace gitease::core {
namespace {

/// Fewer snapshots than this, or fewer spans of time, say nothing about how steady somebody is.
constexpr int kLeastSnapshots = 5;
constexpr int kLeastSpans = 3;
/// The rhythms steadiness is looked for in, in days: a little every day, or about the same every week.
constexpr int kRhythms[] = {1, 7};
/// At or above these a person is Steady, or Uneven; below, their work came in bursts.
constexpr double kSteadyFrom = 0.6;
constexpr double kUnevenFrom = 0.35;
/// Ranges up to this many days get a bar a day, up to kWeeklyUpTo a bar a week, longer ones a bar
/// every 30 days, so a chart never has more bars than it can show.
constexpr int kDailyUpTo = 62;
constexpr int kWeeklyUpTo = 730;

/// What tells one person from another: the email in lower case, or the name when there is none.
QString personKey(const Snapshot &snapshot)
{
    const QString email = snapshot.authorEmail.trimmed().toLower();
    return email.isEmpty() ? QLatin1Char(' ') + snapshot.authorName.trimmed().toLower() : email;
}

/// How many days `range` covers when it ends on `today` and the project began on `first`.
int daysCovered(ActivityRange range, const QDate &today, const QDate &first)
{
    switch (range) {
    case ActivityRange::Month:
        return 30;
    case ActivityRange::Quarter:
        return 90;
    case ActivityRange::Year:
        return 365;
    case ActivityRange::Everything:
        break;
    }
    return first.isValid() ? std::max<int>(1, int(first.daysTo(today)) + 1) : 1;
}

/// What a person keeps while their snapshots are read.
struct Tally {
    PersonActivity person;
    QDate firstEver;
    QDateTime newest;
    int everCount = 0;
    QSet<QDate> days;
    QHash<int, int> perDayAgo; ///< snapshots by how many days before today, in the time looked at
};

/// How steady `tally`'s person was over their last `span` days: the most even of the rhythms that
/// give enough spans to tell, or -1 when none does.
double steadinessOver(const Tally &tally, int span)
{
    double best = -1;
    if (tally.person.count < kLeastSnapshots)
        return best;
    for (const int rhythm : kRhythms) {
        // Counted back from today, like the bars, so only the oldest span can be short.
        QList<int> spans((span + rhythm - 1) / rhythm, 0);
        if (spans.size() < kLeastSpans)
            continue;
        for (auto day = tally.perDayAgo.cbegin(); day != tally.perDayAgo.cend(); ++day) {
            if (day.key() < span)
                spans[day.key() / rhythm] += day.value();
        }
        best = std::max(best, evenness(spans));
    }
    return best;
}

} // namespace

Steadiness PersonActivity::kind() const
{
    if (steadiness < 0)
        return Steadiness::Unknown;
    if (steadiness >= kSteadyFrom)
        return Steadiness::Steady;
    return steadiness >= kUnevenFrom ? Steadiness::Uneven : Steadiness::Bursts;
}

double evenness(const QList<int> &perBar)
{
    QList<int> sorted = perBar;
    std::sort(sorted.begin(), sorted.end());
    double sum = 0;
    double weighted = 0;
    for (qsizetype i = 0; i < sorted.size(); ++i) {
        sum += sorted.at(i);
        weighted += double(i + 1) * sorted.at(i);
    }
    if (sum <= 0)
        return 0;
    const double n = double(sorted.size());
    const double gini = 2 * weighted / (n * sum) - (n + 1) / n;
    return std::clamp(1 - gini, 0.0, 1.0);
}

ActivitySummary summariseActivity(const QList<Snapshot> &snapshots, ActivityRange range, ActivityOrder order, const QDate &today)
{
    ActivitySummary summary;
    QDate first;
    for (const Snapshot &snapshot : snapshots) {
        const QDate day = snapshot.when.toLocalTime().date();
        if (day.isValid() && (!first.isValid() || day < first))
            first = day;
    }
    const int days = daysCovered(range, today, first);
    summary.barDays = days <= kDailyUpTo ? 1 : days <= kWeeklyUpTo ? 7 : 30;
    const int bars = (days + summary.barDays - 1) / summary.barDays;
    // Bars are counted back from today, so the newest one always ends today and only the oldest
    // can be short.
    const QDate start = today.addDays(-qint64(bars) * summary.barDays + 1);
    for (int bar = 0; bar < bars; ++bar)
        summary.barStarts.append(start.addDays(qint64(bar) * summary.barDays));
    const auto barOf = [&](const QDate &day) {
        // A clock set ahead puts a snapshot after today: it counts for today.
        const int ago = std::max<int>(0, int(day.daysTo(today)));
        return bars - 1 - ago / summary.barDays;
    };

    QHash<QString, Tally> tallies;
    QStringList keys; // in the order first met, so equal people keep a stable order
    for (const Snapshot &snapshot : snapshots) {
        const QDate day = snapshot.when.toLocalTime().date();
        if (!day.isValid())
            continue;
        const QString key = personKey(snapshot);
        if (!tallies.contains(key)) {
            keys.append(key);
            tallies[key].person.email = snapshot.authorEmail.trimmed().toLower();
            tallies[key].person.perBar = QList<int>(bars, 0);
        }
        Tally &tally = tallies[key];
        ++tally.everCount;
        if (!tally.firstEver.isValid() || day < tally.firstEver)
            tally.firstEver = day;
        if (!tally.newest.isValid() || snapshot.when > tally.newest) {
            tally.newest = snapshot.when;
            tally.person.name = snapshot.authorName.trimmed();
        }
        const int bar = barOf(day);
        if (bar < 0)
            continue; // before the time looked at
        ++tally.person.count;
        ++tally.person.perBar[bar];
        tally.days.insert(day);
        ++tally.perDayAgo[std::max<int>(0, int(day.daysTo(today)))];
        tally.person.snapshots.append(snapshot);
        ++summary.total;
    }

    // A colour follows the person, not their place in the list (see PersonActivity::series).
    QStringList byEver = keys;
    std::stable_sort(byEver.begin(), byEver.end(), [&](const QString &a, const QString &b) {
        return tallies[a].everCount > tallies[b].everCount;
    });
    for (int i = 0; i < byEver.size(); ++i)
        tallies[byEver.at(i)].person.series = i;

    for (const QString &key : std::as_const(keys)) {
        Tally &tally = tallies[key];
        PersonActivity &person = tally.person;
        if (person.count == 0)
            continue;
        person.activeDays = int(tally.days.size());
        std::sort(person.snapshots.begin(), person.snapshots.end(),
                  [](const Snapshot &a, const Snapshot &b) { return a.when > b.when; });
        const QDate since = std::max(tally.firstEver, start);
        person.steadiness = steadinessOver(tally, std::max<int>(1, int(since.daysTo(today)) + 1));
        // Half of a snapshot's weight is being there at all, the other half how steadily; too
        // little to tell counts as the middle.
        person.score = person.count * (0.5 + 0.5 * (person.steadiness < 0 ? 0.5 : person.steadiness));
        summary.people.append(person);
    }

    std::stable_sort(summary.people.begin(), summary.people.end(), [order](const PersonActivity &a, const PersonActivity &b) {
        switch (order) {
        case ActivityOrder::Count:
            break;
        case ActivityOrder::Steadiest:
            if (a.steadiness != b.steadiness)
                return a.steadiness > b.steadiness;
            break;
        case ActivityOrder::Overall:
            if (a.score != b.score)
                return a.score > b.score;
            break;
        }
        if (a.count != b.count)
            return a.count > b.count;
        return a.name.localeAwareCompare(b.name) < 0;
    });
    return summary;
}

} // namespace gitease::core
