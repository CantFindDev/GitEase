#include "core/service/GitService.h"
// GitService: the shared history of notes, snapshot tags and project settings (docs/06), at
// refs/gitease/shared/main. Changing one adds a commit there, never to a version; Sync and the
// background check put this computer's and the online copy together and upload the result.

#include "core/i18n/Localization.h"
#include "core/local/ProjectConfig.h"
#include "core/local/SharedRecords.h"
#include "core/model/Coordination.h"
#include "core/notes/Notes.h"
#include "core/service/GitOperation.h"
#include "core/service/RepositoryState.h"
#include "core/service/ServiceSteps.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>

#include <array>
#include <iterator>
#include <memory>

namespace gitease::core {

using namespace ServiceSteps;

namespace {

/// The shared history's name, as a QString for building commands.
QString sharedRef()
{
    return QString(SharedRecords::kRef);
}

/// The settings files of the project's last snapshot that seed the shared history's first commit,
/// so nothing chosen before the move is lost.
QStringList seededPaths()
{
    return {SharedRecords::projectPathOf(QStringLiteral("config.json")), SharedRecords::projectPathOf(QStringLiteral("project-picture.png")),
            SharedRecords::projectPathOf(QStringLiteral("tags"))};
}

/// Writes `content` to `path`, making its folder; false when it could not.
bool writeWhole(const QString &path, const QByteArray &content)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(content) == content.size() && file.commit();
}

} // namespace

void GitService::addWriteSharedSteps(ScriptedGitOperation &operation, const QString &root, const SharedFiles &files,
                                     const QString &message)
{
    addWriteSharedSteps(operation, root, std::make_shared<SharedFiles>(files), message);
}

void GitService::addWriteSharedSteps(ScriptedGitOperation &operation, const QString &root, std::shared_ptr<SharedFiles> files,
                                     const QString &message)
{
    auto parent = std::make_shared<QString>();
    const GitCommand current{{QStringLiteral("rev-parse"), QStringLiteral("-q"), QStringLiteral("--verify"),
                              sharedRef() + QStringLiteral("^{commit}")},
                             root};
    operation.addCommand(current, [this, root, files, message, parent](ScriptedGitOperation &self, const GitResult &result) {
        *parent = result.succeeded() ? firstLine(result.standardOutput) : QString();
        const GitCommand list = parent->isEmpty()
            ? GitCommand{QStringList{QStringLiteral("ls-tree"), QStringLiteral("-r"), QStringLiteral("-z"), QStringLiteral("HEAD"),
                                     QStringLiteral("--")} + seededPaths(),
                         root}
            : GitCommand{{QStringLiteral("ls-tree"), QStringLiteral("-r"), QStringLiteral("-z"), *parent}, root};
        auto tree = std::make_shared<QHash<QString, QString>>();
        auto before = std::make_shared<QHash<QString, QString>>();
        self.addCommand(list, [this, root, files, message, parent, list, tree, before](ScriptedGitOperation &step, const GitResult &listed) {
            if (!listed.succeeded() && !parent->isEmpty()) {
                step.failWith(list, listed);
                return;
            }
            const QHash<QString, QString> found = SharedRecords::parseTree(listed.standardOutput); // no snapshot yet: nothing
            if (parent->isEmpty()) {
                for (auto it = found.cbegin(); it != found.cend(); ++it) {
                    const QString shared = SharedRecords::sharedPathOf(it.key());
                    if (!shared.isEmpty())
                        tree->insert(shared, it.value());
                }
            } else {
                *tree = found;
            }
            *before = *tree;
            for (const auto &[path, content] : std::as_const(*files)) {
                if (!content) {
                    tree->remove(path);
                    continue;
                }
                GitCommand store = writeCommand(root, {QStringLiteral("hash-object"), QStringLiteral("-w"), QStringLiteral("--stdin")});
                store.standardInput = *content;
                step.addCommand(store, [store, tree, path](ScriptedGitOperation &stored, const GitResult &answer) {
                    if (!answer.succeeded())
                        stored.failWith(store, answer);
                    else
                        tree->insert(path, firstLine(answer.standardOutput));
                });
            }
            step.addAction([this, root, message, parent, tree, before](ScriptedGitOperation &last) {
                if (!parent->isEmpty() && *tree == *before)
                    return; // nothing changed
                const QStringList parents = parent->isEmpty() ? QStringList() : QStringList{*parent};
                addCommitSharedSteps(last, root, *tree, parents, message, *parent, false,
                                     [this, root](ScriptedGitOperation &done, const QString &) {
                                         addMirrorSharedSteps(done, root);
                                         done.addAction([this](ScriptedGitOperation &) { shareInBackground(); });
                                     });
            });
        });
    });
}

void GitService::addCommitSharedSteps(ScriptedGitOperation &operation, const QString &root, const QHash<QString, QString> &tree,
                                      const QStringList &parents, const QString &message, const QString &expected, bool quiet,
                                      std::function<void(ScriptedGitOperation &, const QString &commit)> then)
{
    const QString localFolder = m_state->localFolder();
    const QString indexPath = localFolder.isEmpty() ? QString() : QDir(localFolder).filePath(QStringLiteral("shared.index"));
    const auto failed = [quiet](ScriptedGitOperation &self, const GitCommand &command, const GitResult &result) {
        if (!quiet)
            self.failWith(command, result);
    };
    operation.addAction([indexPath](ScriptedGitOperation &) {
        if (!indexPath.isEmpty()) {
            QDir().mkpath(QFileInfo(indexPath).absolutePath());
            QFile::remove(indexPath);
        }
    });
    // A separate list of staged files, so the project's own is never touched.
    GitCommand fill = writeCommand(root, {QStringLiteral("update-index"), QStringLiteral("-z"), QStringLiteral("--index-info")});
    fill.standardInput = SharedRecords::indexInfo(tree);
    if (!indexPath.isEmpty())
        fill.extraEnvironment.insert(QStringLiteral("GIT_INDEX_FILE"), indexPath);
    operation.addCommand(fill, [=](ScriptedGitOperation &self, const GitResult &filled) {
        if (!filled.succeeded()) {
            failed(self, fill, filled);
            return;
        }
        GitCommand writeTree = writeCommand(root, {QStringLiteral("write-tree")});
        writeTree.extraEnvironment = fill.extraEnvironment;
        self.addCommand(writeTree, [=](ScriptedGitOperation &step, const GitResult &written) {
            QFile::remove(indexPath);
            if (!written.succeeded()) {
                failed(step, writeTree, written);
                return;
            }
            QStringList arguments{QStringLiteral("commit-tree"), QStringLiteral("--no-gpg-sign"), firstLine(written.standardOutput)};
            for (const QString &parent : parents)
                arguments << QStringLiteral("-p") << parent;
            arguments << QStringLiteral("-F") << QStringLiteral("-");
            GitCommand make = writeCommand(root, arguments);
            make.standardInput = message.toUtf8() + '\n';
            step.addCommand(make, [=](ScriptedGitOperation &made, const GitResult &commit) {
                if (!commit.succeeded()) {
                    failed(made, make, commit);
                    return;
                }
                const QString id = firstLine(commit.standardOutput);
                // Only over the commit read at the start: an empty one means "must not exist yet".
                const GitCommand move = writeCommand(root, {QStringLiteral("update-ref"), QStringLiteral("-m"), QStringLiteral("GitEase: shared"),
                                                            sharedRef(), id, expected});
                made.addCommand(move, [=](ScriptedGitOperation &moved, const GitResult &result) {
                    if (!result.succeeded()) {
                        failed(moved, move, result);
                        return;
                    }
                    then(moved, id);
                });
            });
        });
    });
}

void GitService::addMirrorSharedSteps(ScriptedGitOperation &operation, const QString &root)
{
    const QString mirror = SharedRecords::mirrorFolder(m_state->localFolder());
    if (mirror.isEmpty())
        return;
    const GitCommand current{{QStringLiteral("rev-parse"), QStringLiteral("-q"), QStringLiteral("--verify"),
                              sharedRef() + QStringLiteral("^{commit}")},
                             root};
    operation.addCommand(current, [root, mirror](ScriptedGitOperation &self, const GitResult &result) {
        const QString commit = result.succeeded() ? firstLine(result.standardOutput) : QString();
        const QString marker = QDir(mirror).filePath(QStringLiteral(".commit"));
        if (commit.isEmpty())
            return; // no shared history yet: settings are still read from the project's `.gitease/`
        QFile was(marker);
        if (was.open(QIODevice::ReadOnly) && QString::fromLatin1(was.readAll()).trimmed() == commit)
            return; // already a copy of this commit
        was.close();
        const GitCommand list{{QStringLiteral("ls-tree"), QStringLiteral("-r"), QStringLiteral("-z"), commit}, root};
        self.addCommand(list, [root, mirror, marker, commit](ScriptedGitOperation &step, const GitResult &listed) {
            if (!listed.succeeded())
                return;
            QHash<QString, QString> tree = SharedRecords::parseTree(listed.standardOutput);
            for (auto it = tree.begin(); it != tree.end();)
                it = SharedRecords::isMirrored(it.key()) ? std::next(it) : tree.erase(it);
            QDir().mkpath(mirror);
            // A copy that can't go yet (open in a player on Windows) is tried again on the next refresh:
            // the marker is only written once the copy matches the shared history.
            auto complete = std::make_shared<bool>(true);
            QDirIterator files(mirror, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
            while (files.hasNext()) {
                const QString path = files.next();
                const QString relative = QDir(mirror).relativeFilePath(path);
                if (relative != QLatin1StringView(".commit") && !tree.contains(relative) && !QFile::remove(path))
                    *complete = false;
            }
            for (auto it = tree.cbegin(); it != tree.cend(); ++it) {
                const QString target = QDir(mirror).filePath(it.key());
                step.addCommand(GitCommand{{QStringLiteral("cat-file"), QStringLiteral("blob"), it.value()}, root},
                                [target, complete](ScriptedGitOperation &, const GitResult &blob) {
                                    if (!blob.succeeded() || !writeWhole(target, blob.standardOutput))
                                        *complete = false;
                                });
            }
            step.addAction([marker, commit, complete](ScriptedGitOperation &) {
                if (*complete)
                    writeWhole(marker, commit.toLatin1() + '\n');
            });
        });
    });
}

void GitService::addShareSteps(ScriptedGitOperation &operation, const QString &root)
{
    const QString remote = server();
    auto mine = std::make_shared<QString>();
    auto theirs = std::make_shared<QString>();
    for (const auto &[ref, into] : {std::pair{sharedRef(), mine}, std::pair{SharedRecords::onlineCopy(remote), theirs}}) {
        operation.addCommand(GitCommand{{QStringLiteral("rev-parse"), QStringLiteral("-q"), QStringLiteral("--verify"),
                                         ref + QStringLiteral("^{commit}")},
                                        root},
                             [into](ScriptedGitOperation &, const GitResult &result) {
                                 if (result.succeeded())
                                     *into = firstLine(result.standardOutput);
                             });
    }
    operation.addAction([this, root, remote, mine, theirs](ScriptedGitOperation &self) {
        const auto upload = [root, remote](ScriptedGitOperation &step) {
            step.addCommand(writeCommand(root, {QStringLiteral("push"), QStringLiteral("--quiet"), remote,
                                                sharedRef() + QLatin1Char(':') + sharedRef()}),
                            [](ScriptedGitOperation &, const GitResult &) {}); // refused: the next check puts it together
        };
        const auto takeTheirs = [this, root, mine, theirs](ScriptedGitOperation &step) {
            step.addCommand(writeCommand(root, {QStringLiteral("update-ref"), sharedRef(), *theirs, *mine}),
                            [this, root](ScriptedGitOperation &moved, const GitResult &result) {
                                if (result.succeeded())
                                    addMirrorSharedSteps(moved, root);
                            });
        };
        if (theirs->isEmpty()) {
            if (!mine->isEmpty())
                upload(self);
            return;
        }
        if (mine->isEmpty()) {
            takeTheirs(self);
            return;
        }
        if (*mine == *theirs)
            return;
        const GitCommand mineIsOlder{{QStringLiteral("merge-base"), QStringLiteral("--is-ancestor"), *mine, *theirs}, root};
        self.addCommand(mineIsOlder, [=, this](ScriptedGitOperation &step, const GitResult &older) {
            if (older.succeeded()) {
                takeTheirs(step);
                return;
            }
            const GitCommand theirsIsOlder{{QStringLiteral("merge-base"), QStringLiteral("--is-ancestor"), *theirs, *mine}, root};
            step.addCommand(theirsIsOlder, [=, this](ScriptedGitOperation &next, const GitResult &behind) {
                if (behind.succeeded()) {
                    upload(next);
                    return;
                }
                addMergeSharedSteps(next, root, *mine, *theirs, [this, root, upload](ScriptedGitOperation &merged, const QString &) {
                    addMirrorSharedSteps(merged, root);
                    upload(merged);
                });
            });
        });
    });
}

void GitService::addMergeSharedSteps(ScriptedGitOperation &operation, const QString &root, const QString &mine, const QString &theirs,
                                     std::function<void(ScriptedGitOperation &, const QString &commit)> then)
{
    auto base = std::make_shared<QString>();
    auto trees = std::make_shared<std::array<QHash<QString, QString>, 3>>(); // base, mine, theirs
    operation.addCommand(GitCommand{{QStringLiteral("merge-base"), mine, theirs}, root},
                         [base](ScriptedGitOperation &, const GitResult &result) {
                             if (result.succeeded())
                                 *base = firstLine(result.standardOutput); // none: two histories started apart
                         });
    operation.addAction([=, this](ScriptedGitOperation &self) {
        const QStringList commits{*base, mine, theirs};
        for (int i = 0; i < 3; ++i) {
            if (commits.at(i).isEmpty())
                continue;
            self.addCommand(GitCommand{{QStringLiteral("ls-tree"), QStringLiteral("-r"), QStringLiteral("-z"), commits.at(i)}, root},
                            [trees, i](ScriptedGitOperation &, const GitResult &result) {
                                if (result.succeeded())
                                    (*trees)[i] = SharedRecords::parseTree(result.standardOutput);
                            });
        }
        self.addAction([=, this](ScriptedGitOperation &step) {
            auto plan = std::make_shared<SharedRecords::MergePlan>(SharedRecords::planMerge(trees->at(0), trees->at(1), trees->at(2)));
            for (const QString &path : std::as_const(plan->bothChanged)) {
                const bool config = path == QLatin1StringView("config.json");
                const bool note = path.startsWith(QLatin1StringView("notes/")) && path.endsWith(QLatin1StringView(".json"));
                if (!config && !note)
                    continue; // pictures and sounds: ours
                auto contents = std::make_shared<std::array<QByteArray, 3>>();
                for (int i = 0; i < 3; ++i) {
                    const QString blob = trees->at(i).value(path);
                    if (blob.isEmpty())
                        continue;
                    step.addCommand(GitCommand{{QStringLiteral("cat-file"), QStringLiteral("blob"), blob}, root},
                                    [contents, i](ScriptedGitOperation &, const GitResult &result) {
                                        if (result.succeeded())
                                            (*contents)[i] = result.standardOutput;
                                    });
                }
                step.addAction([root, path, config, contents, plan](ScriptedGitOperation &combine) {
                    QByteArray together;
                    if (config) {
                        together = ProjectConfig::merged(contents->at(0), contents->at(1), contents->at(2));
                    } else {
                        const std::optional<NoteFile> ours = parseNoteFile(contents->at(1));
                        const std::optional<NoteFile> other = parseNoteFile(contents->at(2));
                        if (!ours || !other)
                            return;
                        together = serializeNoteFile(mergedNoteFile(*ours, *other));
                    }
                    GitCommand store = writeCommand(root, {QStringLiteral("hash-object"), QStringLiteral("-w"), QStringLiteral("--stdin")});
                    store.standardInput = together;
                    combine.addCommand(store, [plan, path](ScriptedGitOperation &, const GitResult &stored) {
                        if (stored.succeeded())
                            plan->tree.insert(path, firstLine(stored.standardOutput));
                    });
                });
            }
            step.addAction([=, this](ScriptedGitOperation &commit) {
                addCommitSharedSteps(commit, root, plan->tree, {mine, theirs}, QStringLiteral("GitEase: put notes and settings together"),
                                     mine, true, then);
            });
        });
    });
}

void GitService::addReadSharedFileSteps(ScriptedGitOperation &operation, const QString &root, const QString &notePath,
                                        std::shared_ptr<std::optional<QByteArray>> content)
{
    const QString shared = SharedRecords::sharedPathOf(notePath);
    operation.addCommand(GitCommand{{QStringLiteral("cat-file"), QStringLiteral("blob"), sharedRef() + QLatin1Char(':') + shared}, root},
                         [root, notePath, content](ScriptedGitOperation &self, const GitResult &result) {
                             if (result.succeeded()) {
                                 *content = result.standardOutput;
                                 return;
                             }
                             // A note from before the shared history, saved in the project's snapshots.
                             self.addCommand(GitCommand{{QStringLiteral("cat-file"), QStringLiteral("blob"),
                                                         QStringLiteral("HEAD:") + notePath},
                                                        root},
                                             [content](ScriptedGitOperation &, const GitResult &old) {
                                                 if (old.succeeded())
                                                     *content = old.standardOutput;
                                             });
                         });
}

void GitService::shareInBackground()
{
    if (!m_state->isOpen() || !m_state->status().hasOnlineCopy())
        return;
    auto *operation = newOperation(L(QStringLiteral("operation.sharingNotes")));
    operation->setBackground(true);
    const QString root = m_state->root();
    addFetchRefspecSteps(*operation, root);
    operation->addCommand(writeCommand(root, {QStringLiteral("fetch"), QStringLiteral("--quiet"), server(),
                                              QStringLiteral("+refs/gitease/shared/*:") + Coordination::copyRoot(server())
                                                  + QStringLiteral("shared/*")}),
                          [](ScriptedGitOperation &, const GitResult &) {});
    addShareSteps(*operation, root);
    addStatusSteps(*operation);
    enqueue(operation);
}

} // namespace gitease::core
