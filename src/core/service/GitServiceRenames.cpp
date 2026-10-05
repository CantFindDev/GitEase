#include "core/service/GitService.h"
// GitService: renaming a version for everyone (docs/14). The person renaming moves the name online in
// one upload and leaves a rename record; everyone else's copy follows the record on their next check.

#include "core/errors/GitErrorTranslator.h"
#include "core/errors/UserFacingError.h"
#include "core/model/Coordination.h"
#include "core/service/GitOperation.h"
#include "core/service/RepositoryState.h"
#include "core/service/ServiceSteps.h"

#include <QDateTime>

#include <memory>

namespace gitease::core {
namespace {

using namespace ServiceSteps;

const QString kRemote = QStringLiteral("origin");

/// What renaming needs to know after fetching: the tips of this person's copy, of the old and the
/// new name online, and which version the online copy opens on (its main version).
struct RenameTips {
    QString local;
    QString oldOnline;
    QString newOnline;
    QString mainOnline;
};

/// Stores the commit `ref` points at into `into`, or leaves it empty when there is no such ref.
void addTipSteps(ScriptedGitOperation &operation, const QString &root, const QString &ref, QString *into)
{
    operation.addCommand(GitCommand{{QStringLiteral("rev-parse"), QStringLiteral("-q"), QStringLiteral("--verify"),
                                     ref + QStringLiteral("^{commit}")},
                                    root},
                         [into](ScriptedGitOperation &, const GitResult &result) {
                             if (result.succeeded())
                                 *into = firstLine(result.standardOutput);
                         });
}

} // namespace

void GitService::addRenameSteps(ScriptedGitOperation &operation, const QString &root, const QString &name, const QString &clean)
{
    if (!m_state->status().hasOnlineCopy()) {
        addLocalRenameSteps(operation, root, name, clean);
        return;
    }
    addFetchRefspecSteps(operation, root);
    const GitCommand fetch = writeCommand(root, {QStringLiteral("fetch"), QStringLiteral("--prune"), QStringLiteral("--quiet"), kRemote});
    operation.addCommand(fetch, [fetch](ScriptedGitOperation &self, const GitResult &result) {
        if (!result.succeeded())
            self.failWith(GitErrorTranslator::translate(fetch, result));
    });
    auto tips = std::make_shared<RenameTips>();
    addTipSteps(operation, root, QStringLiteral("refs/heads/") + localBranch(name), &tips->local);
    addTipSteps(operation, root, QStringLiteral("refs/remotes/origin/") + name, &tips->oldOnline);
    addTipSteps(operation, root, QStringLiteral("refs/remotes/origin/") + clean, &tips->newOnline);
    operation.addCommand(GitCommand{{QStringLiteral("ls-remote"), QStringLiteral("--symref"), kRemote, QStringLiteral("HEAD")}, root},
                         [tips](ScriptedGitOperation &, const GitResult &result) {
                             // "ref: refs/heads/main\tHEAD" comes first when the online copy says.
                             const QString line = firstLine(result.standardOutput);
                             const QString prefix = QStringLiteral("ref: refs/heads/");
                             if (result.succeeded() && line.startsWith(prefix))
                                 tips->mainOnline = line.mid(prefix.size()).section(QLatin1Char('\t'), 0, 0);
                         });

    operation.addAction([this, root, name, clean, tips](ScriptedGitOperation &self) {
        if (tips->oldOnline.isEmpty() && tips->newOnline.isEmpty()) {
            addLocalRenameSteps(self, root, name, clean); // never uploaded: only this computer knows it
            return;
        }
        if (tips->oldOnline.isEmpty() && !tips->local.isEmpty() && tips->newOnline == tips->local) {
            // Already renamed online (on the host's website, or GitHub's own rename): follow it here
            // and leave the record so the others follow too.
            addRenameRecordSteps(self, root, name, clean, tips->local, false);
            addLocalRenameSteps(self, root, name, clean);
            return;
        }
        if (!tips->newOnline.isEmpty()) {
            self.failWith(blocked(QStringLiteral("guard_versionNameTakenOnline"), {{QStringLiteral("name"), clean}}));
            return;
        }
        if (!tips->local.isEmpty() && tips->local != tips->oldOnline) {
            self.failWith(blocked(QStringLiteral("guard_syncBeforeRenaming"), {{QStringLiteral("version"), name}}));
            return;
        }
        if (tips->mainOnline == name) {
            self.failWith(blocked(QStringLiteral("guard_renameMainOnline"), {{QStringLiteral("version"), name}}));
            return;
        }
        const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss-zzz"));
        self.addCommand(writeCommand(root, {QStringLiteral("update-ref"),
                                            QStringLiteral("refs/gitease/before-rename/%1-%2").arg(stamp, name), tips->oldOnline}));
        addRenameRecordSteps(self, root, name, clean, tips->oldOnline, true);
        if (!tips->local.isEmpty())
            addLocalRenameSteps(self, root, name, clean);
    });
}

void GitService::addRenameRecordSteps(ScriptedGitOperation &operation, const QString &root, const QString &name,
                                      const QString &clean, const QString &tip, bool moveName)
{
    auto byName = std::make_shared<QString>();
    operation.addCommand(GitCommand{{QStringLiteral("config"), QStringLiteral("--get"), QStringLiteral("user.name")}, root},
                         [byName](ScriptedGitOperation &, const GitResult &result) { *byName = firstLine(result.standardOutput); });
    operation.addAction([this, root, name, clean, tip, moveName, byName](ScriptedGitOperation &self) {
        RenameRecord record;
        record.at = QDateTime::currentDateTimeUtc();
        record.id = record.at.toString(QStringLiteral("yyyyMMdd-HHmmss-zzz-")) + m_state->personalId();
        record.from = name;
        record.to = clean;
        record.tip = tip;
        record.byName = *byName;
        auto commit = std::make_shared<QString>();
        addRecordCommitSteps(self, root, QStringLiteral("rename.json"), Coordination::serializeRename(record),
                             QStringLiteral("GitEase rename"), commit);
        self.addAction([root, name, clean, tip, moveName, record, commit](ScriptedGitOperation &step) {
            const QString recordSpec = *commit + QLatin1Char(':') + QString(Coordination::kRenamesRef) + record.id;
            QStringList arguments{QStringLiteral("push"), QStringLiteral("--quiet")};
            if (moveName) {
                // One upload, all or nothing: the new name appears, the old one goes only if nobody
                // moved it meanwhile, and the record comes with them.
                arguments << QStringLiteral("--atomic")
                          << QStringLiteral("--force-with-lease=refs/heads/%1:%2").arg(name, tip)
                          << QStringLiteral("--force-with-lease=refs/heads/%1:").arg(clean) << kRemote
                          << tip + QStringLiteral(":refs/heads/") + clean << QStringLiteral(":refs/heads/") + name << recordSpec;
            } else {
                arguments << kRemote << recordSpec;
            }
            const GitCommand push = writeCommand(root, arguments);
            step.addCommand(push, [push](ScriptedGitOperation &last, const GitResult &result) {
                if (!result.succeeded())
                    last.failWith(GitErrorTranslator::translate(push, result));
            });
            step.addCommand(writeCommand(root, {QStringLiteral("config"), QStringLiteral("--local"), QStringLiteral("--add"),
                                                QStringLiteral("gitease.renameapplied"), record.id}));
        });
    });
}

void GitService::addLocalRenameSteps(ScriptedGitOperation &operation, const QString &root, const QString &name, const QString &clean)
{
    const QString copy = localBranch(clean);
    operation.addCommand(writeCommand(root, {QStringLiteral("branch"), QStringLiteral("-m"), localBranch(name), copy}));
    // The copy's online partner moved with the name (branch -m kept the old one in its settings).
    operation.addCommand(GitCommand{{QStringLiteral("rev-parse"), QStringLiteral("-q"), QStringLiteral("--verify"),
                                     QStringLiteral("refs/remotes/origin/") + clean},
                                    root},
                         [root, clean, copy](ScriptedGitOperation &self, const GitResult &result) {
                             if (result.succeeded())
                                 self.addCommand(writeCommand(root, {QStringLiteral("branch"), QStringLiteral("--set-upstream-to=origin/") + clean, copy}),
                                                 [](ScriptedGitOperation &, const GitResult &) {});
                         });
    if (m_state->status().visitReturnVersion == name)
        addSetConfigSteps(operation, root, QStringLiteral("visitreturn"), clean);
}

// Records already followed are remembered in local config (gitease.renameapplied), like rewrites. A
// record is skipped when this computer has no copy of the old name, or already has one of the new.
void GitService::addFollowRenamesSteps(ScriptedGitOperation &operation, const QString &root)
{
    auto applied = std::make_shared<QStringList>();
    auto records = std::make_shared<QList<RenameRecord>>();
    operation.addCommand(GitCommand{{QStringLiteral("config"), QStringLiteral("--local"), QStringLiteral("--get-all"),
                                     QStringLiteral("gitease.renameapplied")},
                                    root},
                         [applied](ScriptedGitOperation &, const GitResult &result) {
                             if (result.succeeded())
                                 *applied = QString::fromUtf8(result.standardOutput).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
                         });
    const GitCommand list{{QStringLiteral("for-each-ref"), QStringLiteral("--format=%(objectname)"), QString(Coordination::kRenamesCopy)}, root};
    operation.addCommand(list, [root, records](ScriptedGitOperation &self, const GitResult &result) {
        if (!result.succeeded())
            return;
        for (const QString &commit : QString::fromUtf8(result.standardOutput).split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
            self.addCommand(GitCommand{{QStringLiteral("cat-file"), QStringLiteral("-p"), commit + QStringLiteral(":rename.json")}, root},
                            [records](ScriptedGitOperation &, const GitResult &answer) {
                                if (!answer.succeeded())
                                    return;
                                if (std::optional<RenameRecord> record = Coordination::parseRename(answer.standardOutput))
                                    records->append(*record);
                            });
        }
    });
    operation.addAction([this, root, applied, records](ScriptedGitOperation &self) {
        auto followed = std::make_shared<QList<RenameRecord>>();
        for (const RenameRecord &record : Coordination::renamesToFollow(*records, *applied)) {
            self.addCommand(writeCommand(root, {QStringLiteral("config"), QStringLiteral("--local"), QStringLiteral("--add"),
                                                QStringLiteral("gitease.renameapplied"), record.id}));
            const GitCommand from{{QStringLiteral("rev-parse"), QStringLiteral("-q"), QStringLiteral("--verify"),
                                   QStringLiteral("refs/heads/") + localBranch(record.from)},
                                  root};
            self.addCommand(from, [this, root, record, followed](ScriptedGitOperation &step, const GitResult &result) {
                if (!result.succeeded())
                    return;
                const GitCommand to{{QStringLiteral("rev-parse"), QStringLiteral("-q"), QStringLiteral("--verify"),
                                     QStringLiteral("refs/heads/") + localBranch(record.to)},
                                    root};
                step.addCommand(to, [this, root, record, followed](ScriptedGitOperation &next, const GitResult &taken) {
                    if (taken.succeeded())
                        return;
                    addLocalRenameSteps(next, root, record.from, record.to);
                    next.addAction([record, followed](ScriptedGitOperation &) { followed->append(record); });
                });
            });
        }
        self.addAction([this, followed](ScriptedGitOperation &) {
            if (!followed->isEmpty())
                m_state->setFollowedRenames(m_state->followedRenames() + *followed);
        });
    });
}

} // namespace gitease::core
