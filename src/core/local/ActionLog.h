#pragma once

#include <QDateTime>
#include <QList>
#include <QString>
#include <QStringList>

namespace gitease::core {

/// One thing GitEase did to a project, in the words it was described with at the time (docs/05).
struct ActionRecord {
    QDateTime when;
    QString what;          ///< the operation's description, e.g. "Saving a snapshot"
    bool succeeded = true;
    QString errorCode;     ///< "GE-408" when it failed with a catalogued problem, else empty
    QString version;       ///< the version being worked on, empty while visiting
    QString before;        ///< the snapshot the project was on before, empty before the first
    QString after;         ///< the snapshot it was on afterwards
    QStringList backups;   ///< safety copies and put-aside entries it made (refs)

    bool operator==(const ActionRecord &) const = default;
};

/// The per-computer list of what GitEase did, one JSON object per line in `actions.jsonl` inside
/// the project's local folder. Written as each action ends, so a crash loses nothing older.
namespace ActionLog {

/// How many records are kept; older ones are dropped when the file is rewritten.
constexpr int kKept = 1000;

/// Adds `record` to the end of the log in `localFolder`, creating it; trims to kKept now and then.
bool append(const QString &localFolder, const ActionRecord &record);
/// The newest `limit` records, newest first. Lines that can't be read are skipped.
QList<ActionRecord> read(const QString &localFolder, int limit = kKept);

} // namespace ActionLog

} // namespace gitease::core
