#pragma once

#include "core/model/FileChange.h"
#include "core/model/PutAsideEntry.h"

#include <QHash>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

#include <functional>

namespace gitease::core {

/// What to do with a kept file that is also changed, unsaved, in the project folder.
enum class ClashChoice {
    KeepMine, ///< the folder's version stays; the kept version stays in the entry
    UseKept,  ///< the kept version replaces the folder's, which goes to a safety copy first
    KeepBoth, ///< the kept version is written beside the folder's as "name (put aside copy).ext"
};

/// Which files of a kept entry to bring back, and the answer for each file that clashes.
struct BringBackRequest {
    QStringList paths; ///< the entry's files to bring back; empty means all of them
    QHash<QString, ClashChoice> choices;
};

/// How one bring-back splits an entry's files. Every path is the entry's own `FileChange::path`.
struct BringBackPlan {
    QStringList apply;     ///< brought back in place
    QStringList asCopy;    ///< brought back beside the folder's version
    QStringList stay;      ///< left in the entry
    QStringList undecided; ///< clash with unsaved work and have no choice yet
    QStringList overwrite; ///< brought back over unsaved work, which is backed up first

    /// True when nothing of the entry is left once this plan has run.
    bool emptiesEntry() const { return stay.isEmpty(); }
    /// True when nothing would be brought back at all.
    bool bringsNothing() const { return apply.isEmpty() && asCopy.isEmpty(); }
};

/// What one bring-back did: enough to describe it, and to undo it while nothing has moved since.
struct BringBackResult {
    PutAsideEntry entry;        ///< the entry as it was before
    QString restId;             ///< what the entry holds now; empty when it is gone
    QStringList broughtBack;    ///< the entry's files that came back in place
    QStringList replaced;       ///< those of them that replaced unsaved work (kept in the safety copy)
    QStringList copies;         ///< "(put aside copy)" files written beside the folder's own
    int left = 0;               ///< files still in the entry
    QString safetyCopyRef;      ///< the folder's versions of the replaced files; empty when none
    /// Every path the bring-back touched, with the content it left there (empty = no file).
    QHash<QString, QByteArray> contents;
    bool waitingForDecisions = false; ///< stopped for decisions; there is nothing to undo yet
};

/// The entry's files that are also changed, unsaved, in the folder (by either side of a rename).
QStringList clashingFiles(const QList<FileChange> &entryFiles, const QSet<QString> &unsavedPaths);

/// Splits `entryFiles` for `request`. A deleted file cannot be kept as a copy, so KeepBoth on one
/// keeps the folder's version, like KeepMine.
BringBackPlan planBringBack(const QList<FileChange> &entryFiles, const QSet<QString> &unsavedPaths,
                            const BringBackRequest &request);

/// A free name beside `path` carrying `label`: "art/cover (label).psd", then "(label 2)", and so on.
/// Only the last ending moves (".tar.gz" moves whole); a dotfile keeps its name in front.
/// `taken` answers whether a repository-relative path is already used.
QString sideCopyPath(const QString &path, const QString &label, const std::function<bool(const QString &)> &taken);

} // namespace gitease::core
