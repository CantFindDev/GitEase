#pragma once

#include "core/model/Snapshot.h"

#include <QByteArray>
#include <QDateTime>
#include <QHash>
#include <QList>
#include <QString>
#include <QStringList>

#include <optional>

namespace gitease::core {

/// One message inside a note file (docs/06). Deleted entries keep their place and lose their text.
struct NoteEntry {
    QString id;
    QString file;          ///< the project file the message is about; empty for the snapshot as a whole
    QString text;
    QDateTime createdAt;
    QDateTime editedAt;    ///< invalid until the entry is edited
    bool deleted = false;
    /// The people the message tags, by userId, or kEveryoneMention for "@everyone".
    QStringList mentions;
    QString kind; ///< empty for a message; kCorrectionKind when it is a corrected title (docs/03, Case C)
};

/// A note file under .gitease/notes/<userId>/<uuid>.json, in docs/06's schema version 1.
struct NoteFile {
    int schemaVersion = 1;
    QString author;
    QString userId;
    QDateTime createdAt;
    QString targetCommit;  ///< the snapshot it is about; empty = the snapshot that added the file
    /// The target's title and time, so the note still finds it after Sync replayed it under a new id.
    QString targetSubject;
    QDateTime targetTime;
    QList<NoteEntry> entries;
};

/// A note as the timeline shows it: who wrote what about which snapshot.
struct Note {
    QString snapshotId;
    QString author;
    QString userId;
    QString file;
    QString text;
    QDateTime when;
    bool edited = false;
    QString notePath;      ///< the repository path of the note file it came from
    QString entryId;
    QStringList mentions;  ///< userIds it tags, or kEveryoneMention
    QString kind;          ///< empty for a message, kCorrectionKind for a corrected title
};

/// Someone who can be tagged in a note: the name they save snapshots under and their userId.
struct NotePerson {
    QString name;
    QString userId;

    bool operator==(const NotePerson &) const = default;
};

/// The kind of a note entry that corrects its snapshot's title instead of saying something about it.
inline constexpr QLatin1StringView kCorrectionKind{"correction"};

/// Where a note's message tags someone, for drawing it: "@everyone" / "@all", a person by the name they
/// save under (which may have spaces), or any other "@word".
struct MentionSpan {
    qsizetype start = 0;  ///< the "@"
    qsizetype length = 0; ///< up to the end of the name, "@" included
    QString name;         ///< the person's name as `names` has it; empty for everyone and for an unknown word
    bool everyone = false;

    bool operator==(const MentionSpan &) const = default;
};

/// Every tag in `text`, in order. An "@" right after a letter or digit (an email address) isn't one;
/// the longest of `names` that follows it wins, compared without case, and must end the word.
QList<MentionSpan> mentionSpans(const QString &text, const QStringList &names);

/// What "@everyone" (or "@all") is stored as in a note's mentions.
inline constexpr QLatin1StringView kEveryoneMention{"everyone"};

/// The people `text` tags: "@<name>" for any of `people` (the longest name that fits wins, case
/// ignored), and "@everyone" or "@all" for everybody. Each person once, in the order tagged.
QStringList mentionsIn(const QString &text, const QList<NotePerson> &people);

/// Whether `note` tags the person with `userId`, by name or through "@everyone".
bool mentionsPerson(const Note &note, const QString &userId);

/// Notes grouped by the snapshot they are about, each list oldest first.
using NotesBySnapshot = QHash<QString, QList<Note>>;

/// Takes the title corrections out of `grouped` and returns the newest one per snapshot id; the
/// rest of the notes stay. A deleted correction is already gone from `grouped`.
QHash<QString, QString> takeCorrections(NotesBySnapshot &grouped);

/// The kind of a note entry that sets its snapshot's tags; the newest one per snapshot counts.
inline constexpr QLatin1StringView kTagsKind{"tags"};

/// The text of a tags entry for `ids`: one id per line, or "-" for none (an empty entry reads as deleted).
QString tagsNoteText(const QStringList &ids);

/// Takes the tags entries out of `grouped` and returns the newest tag ids per snapshot id; the
/// rest of the notes stay. A snapshot whose newest entry cleared its tags maps to an empty list.
QHash<QString, QStringList> takeTagSets(NotesBySnapshot &grouped);

/// Every note file in the current snapshot, and which snapshot added each (for groupNotes).
struct NoteSources {
    QList<std::pair<QString, NoteFile>> files;
    QHash<QString, QString> addedIn;
};

/// The folder every note file lives under, relative to the project root.
inline constexpr QLatin1StringView kNotesFolder{".gitease/notes"};

/// Whether `path` (repository-relative, '/' separators) is a note file, which GitEase never lists as a file.
bool isNotePath(const QString &path);

/// A short, stable id for a person, from their email: what names their folder of note files.
QString noteUserId(const QString &email);

/// Reads a note file; nullopt when it is not valid JSON or not schema version 1.
std::optional<NoteFile> parseNoteFile(const QByteArray &json);

/// Writes a note file the way parseNoteFile reads it back, indented for people reading the repository.
QByteArray serializeNoteFile(const NoteFile &file);

/// `file` with its entry `entryId` given `text`, marked edited at `now`; with no text the entry is
/// deleted instead (text emptied, kept in place for replies). Nullopt when no live entry has that id.
std::optional<NoteFile> withEntryChanged(NoteFile file, const QString &entryId, const std::optional<QString> &text,
                                         const QDateTime &now);

/// Two changes of the same note file put together (its writer on two computers): every entry of
/// either, and for an entry both have, the one changed last; a deletion wins a tie.
NoteFile mergedNoteFile(const NoteFile &ours, const NoteFile &theirs);

/// Whether every entry of `file` is deleted, so the file itself can go (docs/06).
bool allEntriesDeleted(const NoteFile &file);

/// The description of a snapshot that only carries a note: a title, then GitEase's marker line.
QString noteSnapshotMessage(const QString &title);

/// Whether a snapshot only carries a note, so the timeline shows the note under its target instead.
bool isNoteSnapshot(const Snapshot &snapshot);

/// Whether `subject` is the title older GitEase gave the settings snapshots it made before settings
/// moved to the shared history (team tags, a version's colour, the project's look, a sound tag).
/// A snapshot with such a title that changed only `.gitease/` is hidden like a note snapshot.
bool isOldSettingsTitle(const QString &subject);
/// Marks `snapshot` as one the timeline hides, as noteSnapshotMessage does for new ones.
void markAsNoteSnapshot(Snapshot &snapshot);

/// Takes the note snapshots (notes, corrected titles, tags) out of `snapshots` for the All versions
/// graph: whatever pointed at one (a later snapshot's parent, a version, where the folder is) points
/// at the nearest snapshot under it instead.
void hideNoteSnapshots(QList<Snapshot> &snapshots, QList<VersionTip> &versions, QList<VersionTip> &onlineTips, QString &headId);

/// Turns note files into the notes each snapshot shows. `addedIn` maps a note file's path to the
/// snapshot that added it, which is its target when the file names none. A target missing from
/// `history` is looked up by its title and time instead (a replayed snapshot). Deleted entries are left out.
NotesBySnapshot groupNotes(const QList<std::pair<QString, NoteFile>> &files, const QHash<QString, QString> &addedIn,
                           const QList<Snapshot> &history);

/// The notes about single files among `grouped`, by file path, oldest first.
QHash<QString, QList<Note>> notesByFile(const NotesBySnapshot &grouped);

/// The notes in note files written but not saved yet, oldest first. Their snapshotId is empty: they
/// belong to the snapshot that saves them (docs/06, a file note left from Changed files).
QList<Note> pendingNotes(const QList<std::pair<QString, NoteFile>> &files);

} // namespace gitease::core
