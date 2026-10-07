#include "core/service/GitService.h"
#include "core/local/GiteaseFolder.h"
#include "core/local/SharedRecords.h"
// GitService: notes people leave on snapshots (docs/06), stored as files in the shared history
// (GitServiceShared.cpp); notes from before it are read from .gitease/notes/ in the snapshots.

#include "core/errors/UserFacingError.h"
#include "core/fs/PathUtils.h"
#include "core/i18n/Localization.h"
#include "core/service/GitOperation.h"
#include "core/service/RepositoryState.h"
#include "core/service/ServiceSteps.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QUuid>

#include <algorithm>
#include <memory>

namespace gitease::core {
namespace {

using namespace ServiceSteps;

/// Splits `git cat-file --batch` output into the contents of each object, in the order asked for.
/// A missing object contributes an empty entry, so the list lines up with the request.
QList<QByteArray> splitBatch(const QByteArray &output, qsizetype expected)
{
    QList<QByteArray> contents;
    contents.reserve(expected);
    qsizetype at = 0;
    while (at < output.size() && contents.size() < expected) {
        const qsizetype headerEnd = output.indexOf('\n', at);
        if (headerEnd < 0)
            break;
        const QList<QByteArray> header = output.mid(at, headerEnd - at).split(' ');
        at = headerEnd + 1;
        if (header.size() < 3) {
            contents.append(QByteArray());
            continue;
        }
        bool ok = false;
        const qsizetype size = header.at(2).toLongLong(&ok);
        if (!ok || at + size > output.size())
            break;
        contents.append(output.mid(at, size));
        at += size + 1;
    }
    return contents;
}

/// Reads `git log --format=%x01%H --name-only` output into "note file -> the snapshot that added it".
QHash<QString, QString> parseAddedIn(const QByteArray &output)
{
    QHash<QString, QString> addedIn;
    QString commit;
    for (const QByteArray &raw : output.split('\n')) {
        const QByteArray line = raw.trimmed();
        if (line.isEmpty())
            continue;
        if (line.startsWith('\x01')) {
            commit = QString::fromLatin1(line.mid(1));
            continue;
        }
        const QString path = QString::fromUtf8(line);
        if (!commit.isEmpty() && isNotePath(path))
            addedIn.insert(path, commit);
    }
    return addedIn;
}

} // namespace

GitOperation *GitService::loadNotes(std::function<void(const NoteSources &)> onResult)
{
    auto *operation = newOperation(L(QStringLiteral("operation.loadingNotes")));
    if (!m_state->status().hasFirstSnapshot()) {
        operation->addAction([onResult](ScriptedGitOperation &) { onResult({}); });
        return enqueue(operation);
    }
    const QString root = m_state->root();
    auto sources = std::make_shared<NoteSources>();
    auto paths = std::make_shared<QStringList>();

    const GitCommand list{{QStringLiteral("ls-tree"), QStringLiteral("-r"), QStringLiteral("-z"), QStringLiteral("--name-only"),
                           QStringLiteral("HEAD"), QStringLiteral("--"), QString(kNotesFolder)}, root};
    operation->addCommand(list, [paths](ScriptedGitOperation &, const GitResult &result) {
        if (!result.succeeded())
            return;
        for (const QByteArray &entry : result.standardOutput.split('\0')) {
            const QString path = QString::fromUtf8(entry);
            if (isNotePath(path) && path.endsWith(QLatin1StringView(".json")))
                paths->append(path);
        }
    });

    operation->addAction([root, paths, sources](ScriptedGitOperation &self) {
        if (paths->isEmpty())
            return;
        const GitCommand addedIn{{QStringLiteral("-c"), QStringLiteral("core.quotePath=false"), QStringLiteral("log"),
                                  QStringLiteral("--diff-filter=A"), QStringLiteral("--format=%x01%H"), QStringLiteral("--name-only"),
                                  QStringLiteral("HEAD"), QStringLiteral("--"), QString(kNotesFolder)}, root};
        self.addCommand(addedIn, [sources](ScriptedGitOperation &, const GitResult &result) {
            if (result.succeeded())
                sources->addedIn = parseAddedIn(result.standardOutput);
        });
        GitCommand read{{QStringLiteral("cat-file"), QStringLiteral("--batch")}, root};
        for (const QString &path : std::as_const(*paths))
            read.standardInput += "HEAD:" + path.toUtf8() + '\n';
        self.addCommand(read, [paths, sources](ScriptedGitOperation &, const GitResult &result) {
            if (!result.succeeded())
                return;
            const QList<QByteArray> contents = splitBatch(result.standardOutput, paths->size());
            for (qsizetype i = 0; i < contents.size(); ++i) {
                if (std::optional<NoteFile> file = parseNoteFile(contents.at(i)))
                    sources->files.append({paths->at(i), std::move(*file)});
            }
        });
    });

    // Notes in the shared history (docs/06); one changed there replaces its older copy in the snapshots.
    auto shared = std::make_shared<QHash<QString, QString>>();
    const GitCommand sharedList{{QStringLiteral("ls-tree"), QStringLiteral("-r"), QStringLiteral("-z"), QString(SharedRecords::kRef),
                                 QStringLiteral("--"), QStringLiteral("notes")},
                                root};
    operation->addCommand(sharedList, [shared](ScriptedGitOperation &, const GitResult &result) {
        if (result.succeeded())
            *shared = SharedRecords::parseTree(result.standardOutput);
    });
    operation->addAction([root, shared, sources](ScriptedGitOperation &self) {
        QStringList sharedPaths;
        QByteArray request;
        for (auto it = shared->cbegin(); it != shared->cend(); ++it) {
            const QString path = SharedRecords::projectPathOf(it.key());
            if (!isNotePath(path) || !path.endsWith(QLatin1StringView(".json")))
                continue;
            sharedPaths.append(path);
            request += it.value().toLatin1() + '\n';
        }
        if (sharedPaths.isEmpty())
            return;
        GitCommand read{{QStringLiteral("cat-file"), QStringLiteral("--batch")}, root};
        read.standardInput = request;
        self.addCommand(read, [sharedPaths, sources](ScriptedGitOperation &, const GitResult &result) {
            if (!result.succeeded())
                return;
            const QList<QByteArray> contents = splitBatch(result.standardOutput, sharedPaths.size());
            for (qsizetype i = 0; i < contents.size(); ++i) {
                std::optional<NoteFile> file = parseNoteFile(contents.at(i));
                if (!file)
                    continue;
                const QString &path = sharedPaths.at(i);
                sources->files.removeIf([&path](const std::pair<QString, NoteFile> &older) { return older.first == path; });
                sources->files.append({path, std::move(*file)});
            }
        });
    });

    operation->addAction([sources, onResult](ScriptedGitOperation &) { onResult(*sources); });
    return enqueue(operation);
}

GitOperation *GitService::addNote(const Snapshot &target, const QString &file, const QString &text,
                                  const QStringList &mentions)
{
    const QString description = L(QStringLiteral("operation.savingNote"));
    const RepoStatus &status = m_state->status();
    if (!m_state->isOpen() || !status.hasFirstSnapshot())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_noteNeedsSnapshot"))));
    if (status.isVisiting())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_returnToAddNote"))));
    if (status.needsDecisions())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_decideBeforeSaving"))));
    if (text.trimmed().isEmpty())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_noteEmpty"))));

    auto *operation = newOperation(description);
    const QString root = m_state->root();
    addIdentityCheckSteps(*operation, root);

    addWriteNoteSteps(*operation, root, target, file, text, mentions,
                      [this, root, target](ScriptedGitOperation &self, const QString &path, const QByteArray &json) {
                          addWriteSharedSteps(self, root, {{SharedRecords::sharedPathOf(path), json}},
                                              L(QStringLiteral("notes.snapshotTitle"), {{QStringLiteral("title"), target.subject}}));
                      });
    addStatusSteps(*operation);
    return enqueue(operation);
}

GitOperation *GitService::correctSnapshotTitle(const Snapshot &target, const QString &title)
{
    const QString description = L(QStringLiteral("operation.savingCorrection"));
    const RepoStatus &status = m_state->status();
    if (!m_state->isOpen() || !status.hasFirstSnapshot())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_noteNeedsSnapshot"))));
    if (status.isVisiting())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_returnToAddNote"))));
    if (status.needsDecisions())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_decideBeforeSaving"))));
    if (title.trimmed().isEmpty())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_wordingNeedsTitle"))));

    auto *operation = newOperation(description);
    const QString root = m_state->root();
    addIdentityCheckSteps(*operation, root);
    addWriteNoteSteps(*operation, root, target, QString(), title.trimmed(), {},
                      [this, root, target](ScriptedGitOperation &self, const QString &path, const QByteArray &json) {
                          addWriteSharedSteps(self, root, {{SharedRecords::sharedPathOf(path), json}},
                                              L(QStringLiteral("notes.correctionSnapshotTitle"), {{QStringLiteral("title"), target.subject}}));
                      },
                      QString(kCorrectionKind));
    addStatusSteps(*operation);
    return enqueue(operation);
}

GitOperation *GitService::setSnapshotTags(const Snapshot &target, const QStringList &ids)
{
    const QString description = L(QStringLiteral("operation.savingTags"));
    const RepoStatus &status = m_state->status();
    if (!m_state->isOpen() || !status.hasFirstSnapshot())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_noteNeedsSnapshot"))));
    if (status.isVisiting())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_returnToAddNote"))));
    if (status.needsDecisions())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_decideBeforeSaving"))));

    auto *operation = newOperation(description);
    const QString root = m_state->root();
    addIdentityCheckSteps(*operation, root);
    addWriteNoteSteps(*operation, root, target, QString(), tagsNoteText(ids), {},
                      [this, root, target](ScriptedGitOperation &self, const QString &path, const QByteArray &json) {
                          addWriteSharedSteps(self, root, {{SharedRecords::sharedPathOf(path), json}},
                                              L(QStringLiteral("notes.tagsSnapshotTitle"), {{QStringLiteral("title"), target.subject}}));
                      },
                      QString(kTagsKind));
    addStatusSteps(*operation);
    return enqueue(operation);
}

GitOperation *GitService::holdFileNote(const QString &file, const QString &text, const QStringList &mentions)
{
    const QString description = L(QStringLiteral("operation.savingNote"));
    if (!m_state->isOpen() || file.isEmpty())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_noteNeedsSnapshot"))));
    if (text.trimmed().isEmpty())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_noteEmpty"))));

    auto *operation = newOperation(description);
    const QString root = m_state->root();
    addIdentityCheckSteps(*operation, root);
    const QString localFolder = m_state->localFolder();
    addWriteNoteSteps(*operation, root, std::nullopt, file, text, mentions,
                      [localFolder](ScriptedGitOperation &self, const QString &path, const QByteArray &json) {
                          // Kept on this computer until the file is saved; then it moves to the shared history.
                          const QString held = SharedRecords::heldFile(localFolder, path);
                          QDir().mkpath(QFileInfo(held).absolutePath());
                          QFile out(held);
                          if (held.isEmpty() || !out.open(QIODevice::WriteOnly) || out.write(json) != json.size())
                              self.failWith(blocked(QStringLiteral("guard_noteNotWritten")));
                      });
    addStatusSteps(*operation);
    return enqueue(operation);
}

GitOperation *GitService::changeHeldNote(const Note &note, const std::optional<QString> &text)
{
    const QString description = L(QStringLiteral("operation.savingNote"));
    const QList<Note> &waiting = m_state->pendingNotes();
    const bool held = std::any_of(waiting.cbegin(), waiting.cend(), [&note](const Note &candidate) {
        return candidate.notePath == note.notePath && candidate.entryId == note.entryId;
    });
    if (!m_state->isOpen() || !held)
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_noteGone"))));
    if (text && text->trimmed().isEmpty())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_noteEmpty"))));

    auto *operation = newOperation(description);
    const QString root = m_state->root();
    const QString localFolder = m_state->localFolder();
    operation->addAction([root, localFolder, note, text](ScriptedGitOperation &self) {
        const QString absolute = SharedRecords::heldLocation(root, localFolder, note.notePath);
        QFile in(absolute);
        std::optional<NoteFile> file = in.open(QIODevice::ReadOnly) ? parseNoteFile(in.readAll()) : std::nullopt;
        in.close();
        std::optional<NoteFile> changed = file ? withEntryChanged(*file, note.entryId, text, QDateTime()) : std::nullopt;
        if (!changed) {
            self.failWith(blocked(QStringLiteral("guard_noteGone")));
            return;
        }
        for (NoteEntry &entry : changed->entries)
            entry.editedAt = QDateTime();
        if (allEntriesDeleted(*changed)) {
            if (!QFile::remove(absolute))
                self.failWith(blocked(QStringLiteral("guard_noteNotWritten")));
            OwnFiles::remember(localFolder, root, note.notePath);
            return;
        }
        QFile out(absolute);
        if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate) || out.write(serializeNoteFile(*changed)) < 0) {
            self.failWith(blocked(QStringLiteral("guard_noteNotWritten")));
            return;
        }
        out.close();
        OwnFiles::remember(localFolder, root, note.notePath);
    });
    addStatusSteps(*operation);
    return enqueue(operation);
}

GitOperation *GitService::editNote(const Note &note, const QString &text, const QStringList &mentions)
{
    return changeNote(note, text, mentions);
}

GitOperation *GitService::deleteNote(const Note &note)
{
    return changeNote(note, std::nullopt, {});
}

GitOperation *GitService::changeNote(const Note &note, const std::optional<QString> &text, const QStringList &mentions)
{
    const QString description = L(QStringLiteral("operation.savingNote"));
    const RepoStatus &status = m_state->status();
    if (!m_state->isOpen() || note.notePath.isEmpty())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_noteNeedsSnapshot"))));
    if (status.isVisiting())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_returnToAddNote"))));
    if (status.needsDecisions())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_decideBeforeSaving"))));
    if (text && text->trimmed().isEmpty())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_noteEmpty"))));

    auto *operation = newOperation(description);
    const QString root = m_state->root();
    addIdentityCheckSteps(*operation, root);
    auto email = std::make_shared<QString>();
    operation->addCommand(GitCommand{{QStringLiteral("config"), QStringLiteral("--get"), QStringLiteral("user.email")}, root},
                          [email](ScriptedGitOperation &, const GitResult &result) {
                              if (result.succeeded())
                                  *email = QString::fromUtf8(result.standardOutput).trimmed();
                          });
    auto content = std::make_shared<std::optional<QByteArray>>();
    addReadSharedFileSteps(*operation, root, note.notePath, content);
    operation->addAction([this, root, note, text, mentions, email, content](ScriptedGitOperation &self) {
        std::optional<NoteFile> file = *content ? parseNoteFile(**content) : std::nullopt;
        if (!file) {
            self.failWith(blocked(QStringLiteral("guard_noteNotWritten")));
            return;
        }
        if (file->userId != noteUserId(*email)) {
            self.failWith(blocked(QStringLiteral("guard_notYourNote"), {{QStringLiteral("person"), file->author}}));
            return;
        }
        std::optional<NoteFile> changed = withEntryChanged(*file, note.entryId, text, QDateTime::currentDateTimeUtc());
        if (!changed) {
            self.failWith(blocked(QStringLiteral("guard_noteGone")));
            return;
        }
        if (text) {
            for (NoteEntry &entry : changed->entries) {
                if (entry.id == note.entryId)
                    entry.mentions = mentions;
            }
        }
        // A file whose entries are all deleted stays: an older note in the snapshots would show again without it.
        addWriteSharedSteps(self, root, {{SharedRecords::sharedPathOf(note.notePath), serializeNoteFile(*changed)}},
                            text ? L(QStringLiteral("notes.editedTitle")) : L(QStringLiteral("notes.deletedTitle")));
    });
    addStatusSteps(*operation);
    return enqueue(operation);
}

namespace ServiceSteps {

void addWriteNoteSteps(ScriptedGitOperation &operation, const QString &root, const std::optional<Snapshot> &target,
                       const QString &file, const QString &text, const QStringList &mentions,
                       std::function<void(ScriptedGitOperation &, const QString &path, const QByteArray &json)> written,
                       const QString &kind)
{
    auto name = std::make_shared<QString>();
    auto email = std::make_shared<QString>();
    for (const auto &[key, into] : {std::pair{QStringLiteral("user.name"), name}, std::pair{QStringLiteral("user.email"), email}}) {
        operation.addCommand(GitCommand{{QStringLiteral("config"), QStringLiteral("--get"), key}, root},
                             [into](ScriptedGitOperation &, const GitResult &result) {
                                 if (result.succeeded())
                                     *into = QString::fromUtf8(result.standardOutput).trimmed();
                             });
    }
    const QString noteId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    operation.addAction([root, target, file, text, mentions, name, email, noteId, written, kind](ScriptedGitOperation &self) {
        const QDateTime now = QDateTime::currentDateTimeUtc();
        NoteFile note;
        note.author = *name;
        note.userId = noteUserId(*email);
        note.createdAt = now;
        if (target) {
            note.targetCommit = target->id;
            note.targetSubject = target->subject;
            note.targetTime = target->when;
        }
        NoteEntry entry;
        entry.id = QStringLiteral("e1");
        entry.file = file;
        entry.text = text.trimmed();
        entry.createdAt = now;
        entry.mentions = mentions;
        entry.kind = kind;
        note.entries = {entry};

        const QString path = QString(kNotesFolder) + QLatin1Char('/') + note.userId + QLatin1Char('/') + noteId
            + QStringLiteral(".json");
        written(self, path, serializeNoteFile(note));
    });
}

} // namespace ServiceSteps
GitOperation *GitService::saveProducerTag(const QString &sourceFile)
{
    const QString description = L(QStringLiteral("operation.savingProducerTag"));
    const RepoStatus &status = m_state->status();
    if (!m_state->isOpen() || !status.hasFirstSnapshot())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_noteNeedsSnapshot"))));
    if (status.isVisiting())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_returnToAddNote"))));
    if (status.needsDecisions())
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_decideBeforeSaving"))));

    auto *operation = newOperation(description);
    const QString root = m_state->root();
    addIdentityCheckSteps(*operation, root);
    auto email = std::make_shared<QString>();
    operation->addCommand(GitCommand{{QStringLiteral("config"), QStringLiteral("--get"), QStringLiteral("user.email")}, root},
                          [email](ScriptedGitOperation &, const GitResult &result) {
                              *email = firstLine(result.standardOutput);
                          });
    operation->addAction([this, root, sourceFile, email](ScriptedGitOperation &self) {
        const QString userId = noteUserId(*email);
        const QDir tags(SharedRecords::settingsFile(root, QStringLiteral("tags")));
        SharedFiles files;
        for (const QString &old : tags.entryList({userId + QStringLiteral(".*")}, QDir::Files))
            files.append({QStringLiteral("tags/") + old, std::nullopt});
        if (!sourceFile.isEmpty()) {
            QFile sound(sourceFile);
            if (!sound.open(QIODevice::ReadOnly)) {
                self.failWith(problem(UserFacingError::Kind::Unknown, QStringLiteral("err_producerTagNotSaved"), {}, sourceFile));
                return;
            }
            files.append({QStringLiteral("tags/") + userId + QLatin1Char('.') + QFileInfo(sourceFile).suffix().toLower(), sound.readAll()});
        }
        if (files.isEmpty()) {
            self.finishEarly();
            return;
        }
        addWriteSharedSteps(self, root, files,
                            L(sourceFile.isEmpty() ? QStringLiteral("snapshotMessage.producerTagRemoved")
                                                   : QStringLiteral("snapshotMessage.producerTag")));
    });
    addStatusSteps(*operation);
    return enqueue(operation);
}

} // namespace gitease::core
