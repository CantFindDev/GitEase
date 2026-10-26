#include "core/service/RepositoryState.h"

#include <algorithm>

#include "core/fs/PathUtils.h"
#include "core/model/FileTreeModel.h"

namespace gitease::core {

RepositoryState::RepositoryState(QObject *parent)
    : QObject(parent)
    , m_changedFiles(new FileTreeModel(/*checkable=*/true, this))
{
}

void RepositoryState::open(const QString &root, const QString &localFolder, std::optional<bool> caseSensitive)
{
    m_root = root;
    m_localFolder = localFolder;
    m_caseSensitive = caseSensitive;
    m_status = {};
    m_hasStatus = false;
    m_caseCollisions.clear();
    m_caseMismatches.clear();
    m_putAside.clear();
    m_locks.clear();
    m_onlineClashes.clear();
    m_otherVersionChanges.clear();
    m_historyLock.reset();
    m_presence.clear();
    m_pendingNotes.clear();
    m_changedFiles->setLocks({}, {}); // no lock marks left over from the project before
    m_changedFiles->setFiles({});
    emit opened(root);
}

void RepositoryState::close()
{
    if (!isOpen())
        return;
    m_root.clear();
    m_localFolder.clear();
    m_personalId.clear();
    m_server.clear();
    m_firstServer.clear();
    m_skippedCopies.clear();
    m_adoptedVersions.clear();
    m_followedRenames.clear();
    m_status = {};
    m_hasStatus = false;
    m_caseCollisions.clear();
    m_caseMismatches.clear();
    m_putAside.clear();
    m_locks.clear();
    m_onlineClashes.clear();
    m_otherVersionChanges.clear();
    m_historyLock.reset();
    m_presence.clear();
    m_pendingNotes.clear();
    m_changedFiles->setLocks({}, {}); // no lock marks left over from the project before
    m_changedFiles->setFiles({});
    emit closed();
}

void RepositoryState::setStatus(RepoStatus status)
{
    m_status = std::move(status);
    m_hasStatus = true;

    QStringList paths;
    for (const FileChange &file : std::as_const(m_status.files)) {
        paths.append(file.path);
        if (!file.originalPath.isEmpty())
            paths.append(file.originalPath);
    }
    m_caseCollisions = PathUtils::caseOnlyCollisions(paths);

    m_changedFiles->setFiles(m_status.shownFiles());
    emit statusChanged();
}

void RepositoryState::setCaseMismatches(QList<CaseMismatch> mismatches)
{
    if (mismatches == m_caseMismatches)
        return;
    m_caseMismatches = std::move(mismatches);
    emit caseMismatchesChanged();
}

void RepositoryState::setPutAside(QList<PutAsideEntry> entries)
{
    if (entries == m_putAside)
        return;
    m_putAside = std::move(entries);
    emit putAsideChanged();
}

void RepositoryState::setLocks(QList<FileLock> locks)
{
    if (locks == m_locks)
        return;
    m_locks = std::move(locks);

    QHash<QString, QString> owners;
    QSet<QString> mine;
    for (const FileLock &lock : std::as_const(m_locks)) {
        owners.insert(lock.path, lock.owner);
        if (lock.mine)
            mine.insert(lock.path);
    }
    m_changedFiles->setLocks(std::move(owners), std::move(mine));
    emit locksChanged();
}

void RepositoryState::setPresence(QList<PresenceRecord> records)
{
    if (records == m_presence)
        return;
    m_presence = std::move(records);
    emit presenceChanged();
}

void RepositoryState::setHistoryLock(const std::optional<HistoryLock> &lock)
{
    if (lock == m_historyLock)
        return;
    m_historyLock = lock;
    emit historyLockChanged();
}

void RepositoryState::setOnlineClashes(QList<OnlineClash> clashes)
{
    if (clashes == m_onlineClashes)
        return;
    m_onlineClashes = std::move(clashes);
    emit onlineClashesChanged();
}

void RepositoryState::setOtherVersionChanges(QList<OtherVersionChange> changes)
{
    if (changes == m_otherVersionChanges)
        return;
    m_otherVersionChanges = std::move(changes);
    emit otherVersionChangesChanged();
}

void RepositoryState::setCorrections(QHash<QString, QString> corrections)
{
    if (corrections == m_corrections)
        return;
    m_corrections = std::move(corrections);
    emit fileNotesChanged();
}

void RepositoryState::setTagSets(QHash<QString, QStringList> sets)
{
    if (sets == m_tagSets)
        return;
    m_tagSets = std::move(sets);
    emit tagsChanged();
}

void RepositoryState::setTagsOn(const QString &snapshotId, const QStringList &ids)
{
    if (m_tagSets.value(snapshotId) == ids && m_tagSets.contains(snapshotId))
        return;
    m_tagSets.insert(snapshotId, ids);
    emit tagsChanged();
}

void RepositoryState::setTagLists(QList<SnapshotTag> conventions, QList<TagDefinition> tags)
{
    if (conventions == m_conventions && tags == m_tagDefinitions)
        return;
    m_conventions = std::move(conventions);
    m_tagDefinitions = std::move(tags);
    emit tagListsChanged();
}

void RepositoryState::setNotes(const NotesBySnapshot &grouped)
{
    const auto sameNotes = [](const QList<Note> &a, const QList<Note> &b) {
        return a.size() == b.size()
            && std::equal(a.cbegin(), a.cend(), b.cbegin(), [](const Note &x, const Note &y) {
                   return x.entryId == y.entryId && x.notePath == y.notePath && x.text == y.text && x.mentions == y.mentions;
               });
    };
    const bool same = grouped.size() == m_snapshotNotes.size()
        && std::all_of(grouped.cbegin(), grouped.cend(), [&](const QList<Note> &notes) {
               return !notes.isEmpty() && sameNotes(notes, m_snapshotNotes.value(notes.first().snapshotId));
           });
    if (same)
        return;
    m_snapshotNotes = grouped;
    m_fileNotes = notesByFile(grouped);
    emit fileNotesChanged();
}

QList<Note> RepositoryState::notesAboutOn(const QString &path, const QString &snapshotId) const
{
    QList<Note> notes;
    for (const Note &note : m_snapshotNotes.value(snapshotId)) {
        if (note.file == path)
            notes.append(note);
    }
    return notes;
}

QHash<QString, int> RepositoryState::noteCountsOn(const QString &snapshotId) const
{
    QHash<QString, int> counts;
    for (const Note &note : m_snapshotNotes.value(snapshotId)) {
        if (!note.file.isEmpty())
            ++counts[note.file];
    }
    return counts;
}

void RepositoryState::setPendingNotes(QList<Note> notes)
{
    const auto same = [](const Note &a, const Note &b) {
        return a.notePath == b.notePath && a.entryId == b.entryId && a.text == b.text && a.file == b.file;
    };
    if (notes.size() == m_pendingNotes.size() && std::equal(notes.cbegin(), notes.cend(), m_pendingNotes.cbegin(), same))
        return;
    m_pendingNotes = std::move(notes);
    emit fileNotesChanged();
}

QList<Note> RepositoryState::pendingNotesAbout(const QString &path) const
{
    QList<Note> notes;
    for (const Note &note : m_pendingNotes) {
        if (note.file == path)
            notes.append(note);
    }
    return notes;
}

QHash<QString, int> RepositoryState::pendingNoteCounts() const
{
    QHash<QString, int> counts;
    for (const Note &note : m_pendingNotes) {
        if (!note.file.isEmpty())
            ++counts[note.file];
    }
    return counts;
}

QHash<QString, int> RepositoryState::noteCounts() const
{
    QHash<QString, int> counts;
    counts.reserve(m_fileNotes.size());
    for (auto it = m_fileNotes.cbegin(); it != m_fileNotes.cend(); ++it)
        counts.insert(it.key(), int(it.value().size()));
    return counts;
}

} // namespace gitease::core
