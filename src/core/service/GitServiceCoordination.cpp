#include "core/service/GitService.h"
// GitService: coordinating history rewrites through the online copy alone (docs/13): the history
// lock, rewrite records, and repairing this computer's copy after someone else's rewrite.

#include "core/coordination/OtherVersionChanges.h"
#include "core/errors/UserFacingError.h"
#include "core/history/TimelineLayout.h"
#include "core/local/SharedRecords.h"
#include "core/i18n/Localization.h"
#include "core/model/Coordination.h"
#include "core/model/Presence.h"
#include "core/notes/Notes.h"
#include "core/service/GitOperation.h"
#include "core/service/RepositoryState.h"
#include "core/service/ServiceSteps.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <algorithm>
#include <memory>

namespace gitease::core {

using namespace ServiceSteps;

// The server is read when the steps run (switching server changes it on the way), and a remote with
// no address is left alone: fetch rules alone would make git list it as a remote nothing can reach.
void GitService::addFetchRefspecSteps(ScriptedGitOperation &operation, const QString &root)
{
    operation.addAction([this, root](ScriptedGitOperation &self) {
        const QString remote = server();
        const QString key = QStringLiteral("remote.%1.fetch").arg(remote);
        self.addCommand(GitCommand{{QStringLiteral("config"), QStringLiteral("--get"), QStringLiteral("remote.%1.url").arg(remote)}, root},
                        [root, remote, key](ScriptedGitOperation &step, const GitResult &address) {
                            if (!address.succeeded() || firstLine(address.standardOutput).isEmpty())
                                return;
                            step.addCommand(GitCommand{{QStringLiteral("config"), QStringLiteral("--get-all"), key}, root},
                                            [root, remote, key](ScriptedGitOperation &next, const GitResult &result) {
                                                const QStringList present = result.succeeded()
                                                    ? QString::fromUtf8(result.standardOutput).split(QLatin1Char('\n'), Qt::SkipEmptyParts)
                                                    : QStringList();
                                                for (const QString &spec : Coordination::fetchRefspecs(remote)) {
                                                    if (!present.contains(spec))
                                                        next.addCommand(writeCommand(root, {QStringLiteral("config"), QStringLiteral("--local"),
                                                                                            QStringLiteral("--add"), key, spec}));
                                                }
                                            });
                        });
    });
}

void GitService::addReadLockSteps(ScriptedGitOperation &operation, const QString &root, std::shared_ptr<LockState> lock)
{
    operation.addCommand(GitCommand{{QStringLiteral("rev-parse"), QStringLiteral("-q"), QStringLiteral("--verify"),
                                     Coordination::lockCopy(server())},
                                    root},
                         [root, lock](ScriptedGitOperation &self, const GitResult &result) {
                             lock->commit.clear();
                             lock->record.reset();
                             if (!result.succeeded())
                                 return;
                             lock->commit = firstLine(result.standardOutput);
                             self.addCommand(GitCommand{{QStringLiteral("cat-file"), QStringLiteral("-p"), lock->commit + QStringLiteral(":lock.json")}, root},
                                             [lock](ScriptedGitOperation &, const GitResult &answer) {
                                                 if (answer.succeeded())
                                                     lock->record = Coordination::parseLock(answer.standardOutput);
                                             });
                         });
    operation.addAction([this, lock](ScriptedGitOperation &) {
        const bool heldByOther = lock->record && lock->record->ownerId != m_state->personalId()
                                 && !lock->record->isExpired(QDateTime::currentDateTimeUtc());
        m_state->setHistoryLock(heldByOther ? lock->record : std::nullopt);
    });
}

void GitService::addRecordCommitSteps(ScriptedGitOperation &operation, const QString &root, const QString &fileName,
                                      const QByteArray &json, const QString &message, std::shared_ptr<QString> commit)
{
    addRecordCommitSteps(operation, root, {{fileName, json}}, message, std::move(commit));
}

void GitService::addRecordCommitSteps(ScriptedGitOperation &operation, const QString &root,
                                      const QList<std::pair<QString, QByteArray>> &files, const QString &message,
                                      std::shared_ptr<QString> commit)
{
    auto entries = std::make_shared<QByteArray>();
    auto tree = std::make_shared<QString>();
    for (const auto &[fileName, contents] : files) {
        GitCommand store = writeCommand(root, {QStringLiteral("hash-object"), QStringLiteral("-w"), QStringLiteral("--stdin")});
        store.standardInput = contents;
        operation.addCommand(store, [store, entries, fileName](ScriptedGitOperation &self, const GitResult &result) {
            if (!result.succeeded())
                self.failWith(store, result);
            entries->append(QStringLiteral("100644 blob %1\t%2\n").arg(firstLine(result.standardOutput), fileName).toUtf8());
        });
    }
    operation.addAction([root, message, entries, tree, commit](ScriptedGitOperation &self) {
        GitCommand mktree = writeCommand(root, {QStringLiteral("mktree")});
        mktree.standardInput = *entries;
        self.addCommand(mktree, [mktree, tree](ScriptedGitOperation &step, const GitResult &result) {
            if (!result.succeeded())
                step.failWith(mktree, result);
            *tree = firstLine(result.standardOutput);
        });
        self.addAction([root, message, tree, commit](ScriptedGitOperation &step) {
            GitCommand make = writeCommand(root, {QStringLiteral("commit-tree"), *tree, QStringLiteral("-F"), QStringLiteral("-")});
            make.standardInput = message.toUtf8() + '\n';
            step.addCommand(make, [make, commit](ScriptedGitOperation &last, const GitResult &result) {
                if (!result.succeeded())
                    last.failWith(make, result);
                *commit = firstLine(result.standardOutput);
            });
        });
    });
}

void GitService::addReleaseLockSteps(ScriptedGitOperation &operation, const QString &root, std::shared_ptr<QString> lockCommit)
{
    operation.addAction([root, remote = server(), lockCommit](ScriptedGitOperation &self) {
        if (lockCommit->isEmpty())
            return;
        self.addCommand(writeCommand(root, {QStringLiteral("push"), QStringLiteral("--force-with-lease=") + QString(Coordination::kLockRef)
                                                + QLatin1Char(':') + *lockCommit,
                                            remote, QLatin1Char(':') + QString(Coordination::kLockRef)}),
                        [](ScriptedGitOperation &, const GitResult &) {});
        self.addCommand(writeCommand(root, {QStringLiteral("update-ref"), QStringLiteral("-d"), Coordination::lockCopy(remote)}),
                        [](ScriptedGitOperation &, const GitResult &) {});
        self.addAction([lockCommit](ScriptedGitOperation &) { lockCommit->clear(); });
    });
}

// Records already applied here are remembered in local config (gitease.rewriteapplied), so a
// repair never runs twice; the person's own rewrites are marked when they are made.
void GitService::addRepairSteps(ScriptedGitOperation &operation, const QString &root, const QString &version,
                                std::function<void(ScriptedGitOperation &, const UserFacingError &)> onFail)
{
    auto applied = std::make_shared<QStringList>();
    auto records = std::make_shared<QList<RewriteRecord>>();
    operation.addCommand(GitCommand{{QStringLiteral("config"), QStringLiteral("--local"), QStringLiteral("--get-all"),
                                     QStringLiteral("gitease.rewriteapplied")},
                                    root},
                         [applied](ScriptedGitOperation &, const GitResult &result) {
                             if (result.succeeded())
                                 *applied = QString::fromUtf8(result.standardOutput).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
                         });
    const GitCommand list{{QStringLiteral("for-each-ref"), QStringLiteral("--format=%(objectname)"), Coordination::rewritesCopy(server())}, root};
    operation.addCommand(list, [root, records](ScriptedGitOperation &self, const GitResult &result) {
        if (!result.succeeded())
            return;
        for (const QString &commit : QString::fromUtf8(result.standardOutput).split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
            self.addCommand(GitCommand{{QStringLiteral("cat-file"), QStringLiteral("-p"), commit + QStringLiteral(":rewrite.json")}, root},
                            [records](ScriptedGitOperation &, const GitResult &answer) {
                                if (!answer.succeeded())
                                    return;
                                if (std::optional<RewriteRecord> record = Coordination::parseRewrite(answer.standardOutput))
                                    records->append(*record);
                            });
        }
    });
    operation.addAction([this, root, version, applied, records, onFail](ScriptedGitOperation &self) {
        std::sort(records->begin(), records->end(), [](const RewriteRecord &a, const RewriteRecord &b) { return a.at < b.at; });
        const QString branch = localBranch(version);
        for (const RewriteRecord &record : std::as_const(*records)) {
            if (record.version != version || applied->contains(record.id))
                continue;
            const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss-zzz"));
            // What this copy shares with the old history. When the new history has that too (this
            // copy never got what was rewritten), there is nothing to repair.
            const GitCommand shares{{QStringLiteral("merge-base"), QStringLiteral("HEAD"), record.oldTip}, root};
            self.addCommand(shares, [root, branch, version, record, stamp, onFail](ScriptedGitOperation &step, const GitResult &result) {
                const QString shared = result.succeeded() ? firstLine(result.standardOutput) : QString();
                step.addCommand(writeCommand(root, {QStringLiteral("config"), QStringLiteral("--local"), QStringLiteral("--add"),
                                                    QStringLiteral("gitease.rewriteapplied"), record.id}));
                if (shared.isEmpty())
                    return;
                const GitCommand kept{{QStringLiteral("merge-base"), QStringLiteral("--is-ancestor"), shared, record.newTip}, root};
                step.addCommand(kept, [root, branch, version, record, stamp, shared, onFail](ScriptedGitOperation &act, const GitResult &answer) {
                    if (answer.exitCode != 1)
                        return;
                    act.addCommand(writeCommand(root, {QStringLiteral("update-ref"),
                                                       QStringLiteral("refs/gitease/before-repair/%1-%2").arg(stamp, version),
                                                       QStringLiteral("HEAD")}));
                    const GitCommand same{{QStringLiteral("rev-parse"), QStringLiteral("HEAD")}, root};
                    act.addCommand(same, [root, branch, record, shared, onFail](ScriptedGitOperation &next, const GitResult &head) {
                        if (firstLine(head.standardOutput) == shared) {
                            // Nothing of this person's own: the copy and its files move to the new tip.
                            // A changed file in the way leaves the files alone and moves only the copy.
                            const GitCommand move = writeCommand(root, {QStringLiteral("reset"), QStringLiteral("--keep"), QStringLiteral("-q"), record.newTip});
                            next.addCommand(move, [root, branch, record, shared](ScriptedGitOperation &last, const GitResult &moved) {
                                if (moved.succeeded())
                                    return;
                                last.addCommand(writeCommand(root, {QStringLiteral("update-ref"), QStringLiteral("refs/heads/") + branch,
                                                                    record.newTip, shared}));
                                last.addCommand(writeCommand(root, {QStringLiteral("reset"), QStringLiteral("-q"), QStringLiteral("--mixed")}),
                                                [](ScriptedGitOperation &, const GitResult &) {});
                            });
                            return;
                        }
                        const GitCommand replay = writeCommand(root, {QStringLiteral("-c"), QStringLiteral("rebase.autoStash=false"),
                                                                      QStringLiteral("rebase"), QStringLiteral("--onto"), record.newTip,
                                                                      shared, branch});
                        next.addCommand(replay, [root, onFail](ScriptedGitOperation &last, const GitResult &replayed) {
                            if (replayed.succeeded())
                                return;
                            last.addCommand(writeCommand(root, {QStringLiteral("rebase"), QStringLiteral("--abort")}),
                                            [](ScriptedGitOperation &, const GitResult &) {});
                            onFail(last, blocked(QStringLiteral("guard_repairFailed")));
                        });
                    });
                });
            });
        }
    });
}

void GitService::addReadPresenceSteps(ScriptedGitOperation &operation, const QString &root)
{
    auto records = std::make_shared<QList<PresenceRecord>>();
    const GitCommand list{{QStringLiteral("for-each-ref"), QStringLiteral("--format=%(objectname)"), Coordination::presenceCopy(server())}, root};
    operation.addCommand(list, [this, root, records](ScriptedGitOperation &self, const GitResult &result) {
        if (!result.succeeded())
            return;
        for (const QString &commit : QString::fromUtf8(result.standardOutput).split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
            const GitCommand status{{QStringLiteral("cat-file"), QStringLiteral("-p"), commit + QLatin1Char(':') + QString(Presence::kRecordFile)}, root};
            self.addCommand(status, [this, root, commit, records](ScriptedGitOperation &step, const GitResult &answer) {
                if (!answer.succeeded())
                    return;
                std::optional<PresenceRecord> record = Presence::parse(answer.standardOutput);
                if (!record)
                    return;
                records->append(*record);
                const qsizetype at = records->size() - 1;
                const GitCommand picture{{QStringLiteral("cat-file"), QStringLiteral("blob"),
                                          commit + QLatin1Char(':') + QString(Presence::kPictureFile)},
                                         root};
                step.addCommand(picture, [records, at](ScriptedGitOperation &, const GitResult &image) {
                    if (image.succeeded() && image.standardOutput.size() <= Presence::kPictureMaxBytes)
                        (*records)[at].picture = image.standardOutput;
                });
                if (!record->sound.isEmpty() && !m_state->localFolder().isEmpty())
                    addReadSoundSteps(step, root, commit, records, at);
            });
        }
    });
    operation.addAction([this, records](ScriptedGitOperation &) {
        records->removeIf([this](const PresenceRecord &record) { return record.personalId == m_state->personalId(); });
        if (!m_state->localFolder().isEmpty()) {
            QDir sounds(QDir(m_state->localFolder()).filePath(QStringLiteral("sounds")));
            for (const QFileInfo &kept : sounds.entryInfoList(QDir::Files)) {
                const bool used = std::any_of(records->cbegin(), records->cend(), [&kept](const PresenceRecord &record) {
                    return QFileInfo(record.soundPath) == kept;
                });
                if (!used)
                    QFile::remove(kept.absoluteFilePath());
            }
        }
        m_state->setPresence(*records);
    });
}

// The copy is named by the sound's blob id, so a changed sound is read once and an unchanged one
// never again; copies of sounds nobody uses any more are removed.
void GitService::addReadSoundSteps(ScriptedGitOperation &operation, const QString &root, const QString &commit,
                                   std::shared_ptr<QList<PresenceRecord>> records, qsizetype at)
{
    const QString sound = records->at(at).sound;
    const GitCommand blob{{QStringLiteral("rev-parse"), QStringLiteral("-q"), QStringLiteral("--verify"),
                           commit + QLatin1Char(':') + sound},
                          root};
    operation.addCommand(blob, [this, root, sound, records, at](ScriptedGitOperation &self, const GitResult &result) {
        const QString id = firstLine(result.standardOutput);
        if (!result.succeeded() || id.isEmpty())
            return;
        const QDir folder(QDir(m_state->localFolder()).filePath(QStringLiteral("sounds")));
        const QString path = folder.filePath(id + QLatin1Char('.') + QFileInfo(sound).suffix());
        if (QFileInfo::exists(path)) {
            (*records)[at].soundPath = path;
            return;
        }
        self.addCommand(GitCommand{{QStringLiteral("cat-file"), QStringLiteral("blob"), id}, root},
                        [folder, path, records, at](ScriptedGitOperation &, const GitResult &answer) {
                            if (!answer.succeeded() || answer.standardOutput.size() > Presence::kSoundMaxBytes
                                || !QDir().mkpath(folder.path()))
                                return;
                            QFile file(path);
                            if (file.open(QIODevice::WriteOnly) && file.write(answer.standardOutput) == answer.standardOutput.size())
                                (*records)[at].soundPath = path;
                        });
    });
}

GitOperation *GitService::publishPresence(PresenceStatus status, const QByteArray &picture, const QString &soundFile)
{
    auto *operation = newOperation(L(QStringLiteral("operation.sharingStatus")));
    operation->setBackground(true);
    const RepoStatus &repo = m_state->status();
    if (!m_state->isOpen() || !repo.hasOnlineCopy() || m_state->personalId().isEmpty()) {
        operation->addAction([](ScriptedGitOperation &self) { self.finishEarly(); });
        return enqueue(operation);
    }
    const QString root = m_state->root();
    const QString ref = QString(Presence::kRef) + m_state->personalId();
    if (status == PresenceStatus::Invisible || status == PresenceStatus::Offline) {
        operation->addCommand(writeCommand(root, {QStringLiteral("push"), QStringLiteral("--quiet"), server(), QLatin1Char(':') + ref}),
                              [](ScriptedGitOperation &, const GitResult &) {});
        return enqueue(operation);
    }
    auto name = std::make_shared<QString>();
    auto email = std::make_shared<QString>();
    operation->addCommand(GitCommand{{QStringLiteral("config"), QStringLiteral("--get"), QStringLiteral("user.name")}, root},
                          [name](ScriptedGitOperation &, const GitResult &result) { *name = firstLine(result.standardOutput); });
    operation->addCommand(GitCommand{{QStringLiteral("config"), QStringLiteral("--get"), QStringLiteral("user.email")}, root},
                          [email](ScriptedGitOperation &, const GitResult &result) { *email = firstLine(result.standardOutput); });
    operation->addAction([this, root, ref, status, name, email, picture, soundFile](ScriptedGitOperation &self) {
        QByteArray sound;
        QString soundName = soundFile.isEmpty() ? QString() : Presence::soundFileName(QFileInfo(soundFile).suffix());
        if (!soundName.isEmpty()) {
            QFile file(soundFile);
            if (file.open(QIODevice::ReadOnly) && file.size() <= Presence::kSoundMaxBytes)
                sound = file.readAll();
            if (sound.isEmpty())
                soundName.clear();
        }
        PresenceRecord record;
        record.sound = soundName;
        record.personalId = m_state->personalId();
        record.userId = noteUserId(*email);
        record.name = *name;
        record.status = status;
        record.updatedAt = QDateTime::currentDateTimeUtc();
        auto commit = std::make_shared<QString>();
        QList<std::pair<QString, QByteArray>> files{{QString(Presence::kRecordFile), Presence::serialize(record)}};
        if (!picture.isEmpty() && picture.size() <= Presence::kPictureMaxBytes)
            files.emplaceBack(QString(Presence::kPictureFile), picture);
        if (!soundName.isEmpty())
            files.emplaceBack(soundName, sound);
        addRecordCommitSteps(self, root, files, QStringLiteral("GitEase presence"), commit);
        self.addAction([root, remote = server(), ref, commit](ScriptedGitOperation &step) {
            step.addCommand(writeCommand(root, {QStringLiteral("push"), QStringLiteral("--quiet"), remote,
                                                QLatin1Char('+') + *commit + QLatin1Char(':') + ref}),
                            [](ScriptedGitOperation &, const GitResult &) {});
        });
    });
    return enqueue(operation);
}

// Read-only: for-each-ref, merge-base and log, never a fetch of its own (the check and Sync fetch).
// What it saw is kept in m_otherVersionsKey, so a status refresh that moved nothing reads no history.
GitOperation *GitService::findOtherVersionChanges()
{
    auto *operation = newOperation(L(QStringLiteral("operation.lookingAtOtherVersions")));
    operation->setBackground(true);
    const RepoStatus &status = m_state->status();
    if (!m_state->isOpen() || m_otherVersionsLook) {
        operation->addAction([](ScriptedGitOperation &self) { self.finishEarly(); });
        return enqueue(operation);
    }
    if (!status.hasFirstSnapshot() || status.isVisiting() || status.needsDecisions() || status.versionName.isEmpty()) {
        operation->addAction([this](ScriptedGitOperation &self) {
            m_otherVersionsKey.clear();
            m_state->setOtherVersionChanges({});
            self.finishEarly();
        });
        return enqueue(operation);
    }
    const QString root = m_state->root();
    QFile config(SharedRecords::settingsFile(root, QStringLiteral("config.json")));
    const ProjectConfig::OtherVersions settings = ProjectConfig::otherVersions(config.open(QIODevice::ReadOnly) ? config.readAll() : QByteArray());

    auto sources = std::make_shared<QList<OtherVersionChanges::Source>>();
    auto names = std::make_shared<QStringList>();
    auto head = std::make_shared<QString>();
    const QString remote = server();
    const QString remotePrefix = QStringLiteral("refs/remotes/") + remote + QLatin1Char('/');
    const GitCommand refs{{QStringLiteral("for-each-ref"), QStringLiteral("--format=%(refname)%00%(objectname)%00%(committerdate:unix)"),
                           QStringLiteral("refs/heads"), QStringLiteral("refs/remotes/") + remote},
                          root};
    auto seen = std::make_shared<QString>();
    operation->addCommand(refs, [this, sources, names, seen, head, remotePrefix, settings](ScriptedGitOperation &self, const GitResult &result) {
        // Read when it runs: a switch or a save may have come between asking and running.
        const QString current = m_state->status().versionName;
        *head = m_state->status().headCommit;
        if (!result.succeeded() || current.isEmpty() || head->isEmpty()) {
            self.finishEarly();
            return;
        }
        names->append(current);
        QList<OtherVersionChanges::Source> candidates;
        QStringList tips;
        for (const QByteArray &line : result.standardOutput.split('\n')) {
            const QList<QByteArray> fields = line.split('\0');
            if (fields.size() < 3 || fields[0].isEmpty())
                continue;
            const QString ref = QString::fromUtf8(fields[0]);
            QString version;
            if (ref.startsWith(QLatin1StringView("refs/heads/")))
                version = versionOfBranch(ref.mid(11)); // someone else's copy, or another server's, has no name here
            else if (ref.startsWith(remotePrefix) && !ref.endsWith(QLatin1StringView("/HEAD")))
                version = ref.mid(remotePrefix.size());
            if (version.isEmpty())
                continue;
            if (!names->contains(version))
                names->append(version);
            tips.append(ref + QLatin1Char(' ') + QString::fromLatin1(fields[1]));
            candidates.append({version, ref, QDateTime::fromSecsSinceEpoch(fields[2].trimmed().toLongLong())});
        }
        const QDateTime now = QDateTime::currentDateTimeUtc();
        *sources = OtherVersionChanges::toLookAt(candidates, current, settings, now);
        const QString key = QStringList{QString::fromUtf8(ProjectConfig::withOtherVersions({}, settings)), current, *head,
                                        now.date().toString(Qt::ISODate), tips.join(QLatin1Char('\n'))}
                                .join(QLatin1Char('\n'));
        if (key == m_otherVersionsKey) {
            self.finishEarly();
            return;
        }
        *seen = key;
        if (sources->isEmpty()) {
            m_otherVersionsKey = key;
            m_state->setOtherVersionChanges({});
            self.finishEarly();
        }
    });

    auto found = std::make_shared<QList<OtherVersionChange>>();
    operation->addAction([root, head, sources, found, settings](ScriptedGitOperation &self) {
        for (const OtherVersionChanges::Source &source : std::as_const(*sources)) {
            const GitCommand base{{QStringLiteral("merge-base"), *head, source.ref}, root};
            self.addCommand(base, [root, source, found, settings](ScriptedGitOperation &step, const GitResult &result) {
                const QString parted = firstLine(result.standardOutput);
                if (!result.succeeded() || parted.isEmpty())
                    return; // no shared past: nothing to clash over yet
                // At most this many snapshots per version: older ones say nothing about "lately".
                constexpr int kSnapshotsAtMost = 500;
                const GitCommand log{{QStringLiteral("log"), QStringLiteral("-z"), QStringLiteral("--name-only"),
                                      QStringLiteral("--no-renames"), QStringLiteral("--format=%x01%aN%x00%at"),
                                      QStringLiteral("--max-count=%1").arg(kSnapshotsAtMost),
                                      QStringLiteral("--since=%1.days.ago").arg(settings.days),
                                      parted + QStringLiteral("..") + source.ref, QStringLiteral("--")},
                                     root};
                step.addCommand(log, [found, source](ScriptedGitOperation &, const GitResult &listed) {
                    if (!listed.succeeded())
                        return;
                    QList<OtherVersionChange> changes = OtherVersionChanges::parseLog(listed.standardOutput, source.version);
                    for (OtherVersionChange &change : changes)
                        change.online = source.ref.startsWith(QLatin1StringView("refs/remotes/"));
                    found->append(changes);
                });
            });
        }
    });
    operation->addAction([this, found, names, seen](ScriptedGitOperation &) {
        QList<OtherVersionChange> changes = OtherVersionChanges::merged(*found);
        // The same colour as in the versions menu and the rail.
        const QHash<QString, int> colors = versionColors(*names);
        for (OtherVersionChange &change : changes)
            change.colorIndex = colors.value(change.version);
        m_state->setOtherVersionChanges(std::move(changes));
        m_otherVersionsKey = *seen; // only once finished: a look stopped half way is done again
    });
    m_otherVersionsLook = operation;
    connect(operation, &GitOperation::finished, this, [this, operation] {
        if (m_otherVersionsLook == operation)
            m_otherVersionsLook = nullptr;
    });
    return enqueue(operation);
}

} // namespace gitease::core
