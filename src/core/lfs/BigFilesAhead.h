#pragma once

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>

namespace gitease::core {

/// A big file in the online copy's newest snapshot that differs from this computer's.
struct AheadFile {
    QString path;         ///< repo-relative, '/' separators
    QString id;           ///< the big-file store's id for it (sha256)
    qint64 bytes = 0;     ///< as its pointer says
    bool present = false; ///< already in this computer's big-file store

    bool operator==(const AheadFile &other) const
    {
        return path == other.path && id == other.id && bytes == other.bytes && present == other.present;
    }
};

/// What a download ahead of time would get.
struct AheadPlan {
    QList<AheadFile> files;  ///< to download
    QList<AheadFile> tooBig; ///< left for Sync: each is over the size limit
    QStringList exclude;     ///< patterns for `git lfs fetch --exclude`, one per file in `tooBig`
    qint64 bytes = 0;        ///< of `files` together

    bool isEmpty() const { return files.isEmpty(); }
};

/// What GitEase knows when a quiet check online has finished.
struct AheadSituation {
    bool enabled = true;       ///< Settings: "Download big files ahead of time"
    bool metered = false;      ///< the computer says the connection is metered
    bool onMetered = false;    ///< Settings: also on metered connections
    bool syncing = false;      ///< a Sync (or anything else the person started) is running
    bool running = false;      ///< a download ahead is already under way
    int newOnline = 0;         ///< snapshots online the current version doesn't have yet
};

/// Downloading teammates' big files before Sync needs them (docs/17 TA-1): when to start, which
/// files, and reading the git output that answers it. Pure: no git, no files, no widgets.
class BigFilesAhead {
public:
    /// The default size limit for one file: bigger ones wait for Sync.
    static constexpr qint64 kDefaultMaxFileBytes = 2LL * 1024 * 1024 * 1024;
    /// A blob above this is a file stored the normal way, never a big-file pointer.
    static constexpr qint64 kPointerMaxBytes = 1024;

    /// True when a download ahead should start now. Whether the newest online snapshot was already
    /// got is the operation's own first question.
    static bool shouldStart(const AheadSituation &situation);

    /// The files `git diff-tree -r -z <here> <online>` names as added or changed, as blob id to the
    /// paths holding it. Removed files, folders of other projects and links are left out.
    static QHash<QString, QStringList> changedBlobs(const QByteArray &diffTree);

    /// The ids in `git cat-file --batch-check` output that are small enough to be pointers.
    static QStringList pointerSized(const QByteArray &batchCheck);

    /// The big files among `git cat-file --batch` output, one per path `blobs` gives the id. The
    /// `present` flag is left false.
    static QList<AheadFile> pointers(const QByteArray &batch, const QHash<QString, QStringList> &blobs);

    /// Which of `files` to download: those not here yet, each at most `maxFileBytes` (0 = no
    /// limit). Empty when there is nothing to get, or when a file over the limit has a name that
    /// can't be written as an exclude pattern (it would be downloaded anyway).
    static AheadPlan plan(const QList<AheadFile> &files, qint64 maxFileBytes);

    /// `path` as a `git lfs fetch --exclude` pattern matching only that file, or empty when its
    /// name holds a character the pattern can't say plainly (a comma, a wildcard, a backslash).
    static QString excludePattern(const QString &path);

    /// The names in `git log --format=%aN%x00` output, each once, newest first.
    static QStringList people(const QByteArray &log);
};

} // namespace gitease::core
