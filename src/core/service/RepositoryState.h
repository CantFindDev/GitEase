#pragma once

#include "core/fs/CaseMismatchScanner.h"
#include "core/model/FileLock.h"
#include "core/model/PutAsideEntry.h"
#include "core/model/RepoStatus.h"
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

    void open(const QString &root, const QString &localFolder, std::optional<bool> caseSensitive);
    void close();
    void setStatus(RepoStatus status);
    void setCaseMismatches(QList<CaseMismatch> mismatches);
    void setPutAside(QList<PutAsideEntry> entries);
    void setLocks(QList<FileLock> locks);
    /// Every note of this version's history, by the snapshot it is about (docs/06); set when notes
    /// are read. Also keeps them by file, for the file lists and the Inspector.
    void setNotes(const NotesBySnapshot &grouped);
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
    /// Notes were read again and something in them changed.
    void fileNotesChanged();

private:
    QString m_root;
    QString m_localFolder;
    RepoStatus m_status;
    bool m_hasStatus = false;
    std::optional<bool> m_caseSensitive;
    QList<QStringList> m_caseCollisions;
    QList<CaseMismatch> m_caseMismatches;
    QList<PutAsideEntry> m_putAside;
    QList<FileLock> m_locks;
    QHash<QString, QList<Note>> m_fileNotes;
    NotesBySnapshot m_snapshotNotes;
    QList<Note> m_pendingNotes;
    FileTreeModel *m_changedFiles;
};

} // namespace gitease::core
