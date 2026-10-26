#pragma once

#include "core/fs/CaseMismatchScanner.h"
#include "core/model/Coordination.h"
#include "core/model/FileLock.h"
#include "core/model/OnlineClash.h"
#include "core/coordination/OtherVersionChanges.h"
#include "core/model/Presence.h"
#include "core/model/PutAsideEntry.h"
#include "core/model/RepoStatus.h"
#include "core/model/SnapshotTags.h"
#include "core/notes/Notes.h"

#include <QObject>

#include <optional>

namespace gitease::core {

class FileTreeModel;

// The last known state of the open repository. Updated only by the backend.
class RepositoryState final : public QObject {
    Q_OBJECT
public:
    explicit RepositoryState(QObject *parent = nullptr);

    bool isOpen() const { return !m_root.isEmpty(); }
    QString root() const { return m_root; }
    /// Whose copies of the versions this computer works on (docs/03): the `<id>` in `gitease/<id>/<version>`.
    QString personalId() const { return m_personalId; }
    void setPersonalId(const QString &id) { m_personalId = id; }
    /// The plain branches turned into personal copies when the project was opened; said once in a notice.
    QStringList adoptedVersions() const { return m_adoptedVersions; }
    void setAdoptedVersions(const QStringList &versions) { m_adoptedVersions = versions; }
    /// Versions a teammate renamed that this computer's copies followed (docs/14); said once in a notice.
    QList<RenameRecord> followedRenames() const { return m_followedRenames; }
    void setFollowedRenames(const QList<RenameRecord> &renames) { m_followedRenames = renames; }
    /// The git remote of the server this computer syncs with (docs/14): the first server unless another
    /// was chosen (`gitease.server`). Sync, reservations, presence and the team's records go through it alone.
    QString server() const { return m_server.isEmpty() ? firstServer() : m_server; }
    void setServer(const QString &remote) { m_server = remote; }
    /// The server whose personal copies keep the plain names (`Servers::firstServer`); "origin" before any is known.
    QString firstServer() const { return m_firstServer.isEmpty() ? QStringLiteral("origin") : m_firstServer; }
    void setFirstServer(const QString &remote) { m_firstServer = remote; }
    /// The copy-only servers the last Sync couldn't update (changed elsewhere, or out of reach); said in a notice.
    QStringList skippedCopies() const { return m_skippedCopies; }
    void setSkippedCopies(const QStringList &labels) { m_skippedCopies = labels; }
    /// Where GitEase keeps this computer's files for the project (`<git dir>/gitease`), never committed.
    QString localFolder() const { return m_localFolder; }
    const RepoStatus &status() const { return m_status; }
    bool hasStatus() const { return m_hasStatus; }
    std::optional<bool> caseSensitive() const { return m_caseSensitive; }
    FileTreeModel *changedFiles() const { return m_changedFiles; }

    // Changed paths that differ only by case (problematic on most Windows/Mac disks).
    QList<QStringList> caseCollisions() const { return m_caseCollisions; }

    // Tracked files renamed on disk only by capital letters, which Git can't see on this disk.
    QList<CaseMismatch> caseMismatches() const { return m_caseMismatches; }

    // Put-aside work and safety backups, newest first. Refreshed together with the status.
    const QList<PutAsideEntry> &putAside() const { return m_putAside; }

    // Files somebody has reserved in the online copy (only projects using Git LFS have these).
    const QList<FileLock> &locks() const { return m_locks; }

    /// The teammates' statuses as of the last online check (this person not included).
    const QList<PresenceRecord> &presence() const { return m_presence; }
    void setPresence(QList<PresenceRecord> records);

    /// The history lock someone else holds right now (docs/13), as of the last online check.
    const std::optional<HistoryLock> &historyLock() const { return m_historyLock; }
    void setHistoryLock(const std::optional<HistoryLock> &lock);

    /// Files changed online that this person is working on too, as of the last online check.
    const QList<OnlineClash> &onlineClashes() const { return m_onlineClashes; }

    void open(const QString &root, const QString &localFolder, std::optional<bool> caseSensitive);
    void close();
    void setStatus(RepoStatus status);
    void setCaseMismatches(QList<CaseMismatch> mismatches);
    void setPutAside(QList<PutAsideEntry> entries);
    void setLocks(QList<FileLock> locks);
    void setOnlineClashes(QList<OnlineClash> clashes);
    /// Files changed lately in other versions (docs/17 TA-5), one per file and version, by path.
    const QList<OtherVersionChange> &otherVersionChanges() const { return m_otherVersionChanges; }
    void setOtherVersionChanges(QList<OtherVersionChange> changes);
    /// Every note of this version's history, by the snapshot it is about (docs/06); set when notes
    /// are read. Also keeps them by file, for the file lists and the Inspector.
    void setNotes(const NotesBySnapshot &grouped);
    /// The corrected title of `snapshotId` (docs/03, Case C), or empty when it has none.
    QString correctionFor(const QString &snapshotId) const { return m_corrections.value(snapshotId); }
    /// Every snapshot's corrected title, by snapshot id.
    const QHash<QString, QString> &corrections() const { return m_corrections; }
    /// Sets the corrected titles; announced with fileNotesChanged.
    void setCorrections(QHash<QString, QString> corrections);
    /// The tag ids on `snapshotId`, in the order they were chosen.
    QStringList tagsOn(const QString &snapshotId) const { return m_tagSets.value(snapshotId); }
    /// Every snapshot's tag ids, by snapshot id.
    const QHash<QString, QStringList> &tagSets() const { return m_tagSets; }
    /// Sets every snapshot's tags; announced with tagsChanged.
    void setTagSets(QHash<QString, QStringList> sets);
    /// Shows `ids` as `snapshotId`'s tags at once, before saving them has finished; announced with tagsChanged.
    void setTagsOn(const QString &snapshotId, const QStringList &ids);
    /// The conventions the Save box offers in this project.
    const QList<SnapshotTag> &conventions() const { return m_conventions; }
    /// The tags snapshots of this project can carry.
    const QList<TagDefinition> &tagDefinitions() const { return m_tagDefinitions; }
    /// Sets both lists, read from the project or the central settings; announced with tagListsChanged.
    void setTagLists(QList<SnapshotTag> conventions, QList<TagDefinition> tags);
    /// The notes on `snapshotId`, oldest first.
    QList<Note> notesOn(const QString &snapshotId) const { return m_snapshotNotes.value(snapshotId); }
    /// Every note about `path` across this version's history, oldest first.
    QList<Note> notesAbout(const QString &path) const { return m_fileNotes.value(path); }
    /// How many notes are about each file, for the file lists' marks.
    QHash<QString, int> noteCounts() const;
    /// The notes about `path` on `snapshotId` only, oldest first: a note belongs to that snapshot's file.
    QList<Note> notesAboutOn(const QString &path, const QString &snapshotId) const;
    /// How many notes on `snapshotId` are about each file.
    QHash<QString, int> noteCountsOn(const QString &snapshotId) const;
    /// File notes written from Changed files that wait for the next save of their file, oldest first.
    const QList<Note> &pendingNotes() const { return m_pendingNotes; }
    void setPendingNotes(QList<Note> notes);
    /// The waiting notes about `path`, oldest first.
    QList<Note> pendingNotesAbout(const QString &path) const;
    /// How many waiting notes are about each file.
    QHash<QString, int> pendingNoteCounts() const;

signals:
    void opened(const QString &root);
    void closed();
    void statusChanged();
    void caseMismatchesChanged();
    void putAsideChanged();
    void locksChanged();
    void onlineClashesChanged();
    void otherVersionChangesChanged();
    void historyLockChanged();
    void presenceChanged();
    /// Notes were read again and something in them changed.
    void fileNotesChanged();
    /// A snapshot's tags changed.
    void tagsChanged();
    /// The project's conventions or tag list changed.
    void tagListsChanged();

private:
    QString m_root;
    QString m_localFolder;
    QString m_personalId;
    QString m_server;
    QString m_firstServer;
    QStringList m_skippedCopies;
    QStringList m_adoptedVersions;
    QList<RenameRecord> m_followedRenames;
    RepoStatus m_status;
    bool m_hasStatus = false;
    std::optional<bool> m_caseSensitive;
    QList<QStringList> m_caseCollisions;
    QList<CaseMismatch> m_caseMismatches;
    QList<PutAsideEntry> m_putAside;
    QList<FileLock> m_locks;
    QList<OnlineClash> m_onlineClashes;
    QList<OtherVersionChange> m_otherVersionChanges;
    std::optional<HistoryLock> m_historyLock;
    QList<PresenceRecord> m_presence;
    QHash<QString, QList<Note>> m_fileNotes;
    NotesBySnapshot m_snapshotNotes;
    QHash<QString, QString> m_corrections;
    QHash<QString, QStringList> m_tagSets;
    QList<SnapshotTag> m_conventions;
    QList<TagDefinition> m_tagDefinitions;
    QList<Note> m_pendingNotes;
    FileTreeModel *m_changedFiles;
};

} // namespace gitease::core
