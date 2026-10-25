#include "core/service/GitService.h"
// GitService: the tutorial's practice project (docs/07, Tutorial). Its made-up history is built in a
// folder of its own, uploaded to an online copy kept on this computer and downloaded from there, so the
// practice project is an ordinary online project; the pretend teammate saves into the same copy.

#include "core/errors/UserFacingError.h"
#include "core/i18n/Localization.h"
#include "core/service/GitOperation.h"
#include "core/service/RepositoryState.h"
#include "core/service/ServiceSteps.h"
#include "core/tutorial/PracticeProject.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSet>
#include <QTemporaryDir>

#include <memory>

namespace gitease::core {
namespace {

using namespace ServiceSteps;

/// The file in the online copy that says GitEase made it, so making the practice project again may replace it.
const QString kOnlineMark = QStringLiteral("gitease-practice");

/// `git commit` as `person`, `daysAgo` days ago, with nothing of this computer's settings in the way.
GitCommand commitAs(const QString &root, const PracticePerson &person, const QString &title, int daysAgo)
{
    GitCommand command = writeCommand(root, {QStringLiteral("-c"), QStringLiteral("user.name=") + person.name,
                                             QStringLiteral("-c"), QStringLiteral("user.email=") + person.email,
                                             QStringLiteral("-c"), QStringLiteral("commit.gpgsign=false"),
                                             QStringLiteral("commit"), QStringLiteral("-q"), QStringLiteral("--no-verify"),
                                             QStringLiteral("-m"), title});
    const QString when = QDateTime::currentDateTime().addDays(-daysAgo).toOffsetFromUtc(QDateTime::currentDateTime().offsetFromUtc())
                             .toString(Qt::ISODate);
    command.extraEnvironment.insert(QStringLiteral("GIT_AUTHOR_DATE"), when);
    command.extraEnvironment.insert(QStringLiteral("GIT_COMMITTER_DATE"), when);
    return command;
}

/// Writes `content` to `path` inside `root`, making its folders; an empty `content` removes the file.
bool writeFile(const QString &root, const QString &path, const QByteArray &content)
{
    const QString target = QDir(root).filePath(path);
    if (content.isEmpty())
        return !QFileInfo::exists(target) || QFile::remove(target);
    if (!QDir().mkpath(QFileInfo(target).absolutePath()))
        return false;
    QFile file(target);
    return file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(content) == content.size();
}

/// Writes `change` into the folder `root`: its contents, or its line added to the file's end.
bool writeChange(const QString &root, const PracticeChange &change)
{
    QByteArray content = change.content;
    if (change.adds) {
        QFile existing(QDir(root).filePath(change.path));
        const QByteArray before = existing.open(QIODevice::ReadOnly) ? existing.readAll() : QByteArray();
        content = PracticeProject::withLineAdded(before, change.content);
    }
    return writeFile(root, change.path, content);
}

} // namespace

GitOperation *GitService::makePracticeProject(const PracticeProject &project, const QString &folder, const QString &onlineFolder,
                                              bool practice)
{
    const QString description = L(practice ? QStringLiteral("operation.makingPracticeProject") : QStringLiteral("operation.makingSampleProject"));
    const QFileInfo target(folder);
    if (target.exists() && (!target.isDir() || !QDir(folder).isEmpty(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden)))
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_downloadFolderNotEmpty"))));
    const QFileInfo online(onlineFolder);
    if (online.exists() && !QFileInfo::exists(QDir(onlineFolder).filePath(kOnlineMark)))
        return enqueue(blockedOperation(description, blocked(QStringLiteral("guard_practiceOnlineInUse"))));

    auto *operation = newOperation(description);
    auto build = std::make_shared<QTemporaryDir>();
    const QString builder = build->path();
    operation->addAction([build, onlineFolder, target](ScriptedGitOperation &self) {
        if (!build->isValid() || !QDir().mkpath(target.absolutePath())
            || (QFileInfo::exists(onlineFolder) && !QDir(onlineFolder).removeRecursively())
            || !QDir().mkpath(QFileInfo(onlineFolder).absolutePath())) {
            self.failWith(blocked(QStringLiteral("guard_downloadFolderNotCreated")));
        }
    });
    operation->addCommand(writeCommand(builder, {QStringLiteral("init"), QStringLiteral("-q"), QStringLiteral("--initial-branch=main")}));

    // The history, snapshot by snapshot; a version starts from wherever the last snapshot left off.
    QSet<QString> versions{QStringLiteral("main")};
    QString current = QStringLiteral("main");
    for (const PracticeSnapshot &snapshot : project.history) {
        if (snapshot.version != current) {
            QStringList switchTo{QStringLiteral("switch"), QStringLiteral("-q")};
            if (!versions.contains(snapshot.version))
                switchTo << QStringLiteral("-c");
            operation->addCommand(writeCommand(builder, switchTo << snapshot.version));
            versions.insert(snapshot.version);
            current = snapshot.version;
        }
        operation->addAction([builder, files = snapshot.files](ScriptedGitOperation &self) {
            for (auto file = files.constBegin(); file != files.constEnd(); ++file) {
                if (!writeFile(builder, file.key(), file.value())) {
                    self.failWith(blocked(QStringLiteral("guard_downloadFolderNotCreated")));
                    return;
                }
            }
        });
        operation->addCommand(writeCommand(builder, {QStringLiteral("add"), QStringLiteral("-A")}));
        operation->addCommand(commitAs(builder, snapshot.author, snapshot.title, snapshot.daysAgo));
    }
    if (current != QLatin1String("main"))
        operation->addCommand(writeCommand(builder, {QStringLiteral("switch"), QStringLiteral("-q"), QStringLiteral("main")}));

    // The online copy, then the download, marked as the practice project.
    operation->addCommand(writeCommand(QFileInfo(onlineFolder).absolutePath(),
                                       {QStringLiteral("init"), QStringLiteral("-q"), QStringLiteral("--bare"),
                                        QStringLiteral("--initial-branch=main"), onlineFolder}));
    operation->addAction([onlineFolder](ScriptedGitOperation &self) {
        if (!writeFile(onlineFolder, kOnlineMark, QByteArrayLiteral("GitEase practice project\n")))
            self.failWith(blocked(QStringLiteral("guard_downloadFolderNotCreated")));
    });
    operation->addCommand(writeCommand(builder, {QStringLiteral("push"), QStringLiteral("-q"), onlineFolder,
                                                 QStringLiteral("refs/heads/*:refs/heads/*")}));
    operation->addCommand(writeCommand(target.absolutePath(), {QStringLiteral("clone"), QStringLiteral("-q"), QStringLiteral("--"),
                                                               onlineFolder, target.absoluteFilePath()}));
    operation->addAction([folder, practice](ScriptedGitOperation &self) {
        if (practice && !writeFile(folder, QStringLiteral(".git/gitease/practice"), QByteArrayLiteral("1\n")))
            self.failWith(blocked(QStringLiteral("guard_downloadFolderNotCreated")));
    });
    // Holds the building folder until the end; it goes with its last owner.
    operation->addAction([build](ScriptedGitOperation &) { build->remove(); });
    return enqueue(operation);
}

GitOperation *GitService::saveAsPracticeTeammate(const PracticeProject &project, const PracticeChange &change,
                                                 const QString &onlineFolder)
{
    auto *operation = newOperation(L(QStringLiteral("operation.practiceTeammate")));
    operation->setBackground(true);
    auto scratch = std::make_shared<QTemporaryDir>();
    const QString work = QDir(scratch->path()).filePath(QStringLiteral("teammate"));
    operation->addCommand(writeCommand(scratch->path(), {QStringLiteral("clone"), QStringLiteral("-q"), QStringLiteral("--"), onlineFolder, work}));
    operation->addAction([scratch, work, change](ScriptedGitOperation &self) {
        if (!writeChange(work, change))
            self.failWith(blocked(QStringLiteral("guard_downloadFolderNotCreated")));
    });
    operation->addCommand(writeCommand(work, {QStringLiteral("add"), QStringLiteral("-A")}));
    operation->addCommand(commitAs(work, project.teammate, change.title, 0));
    operation->addCommand(writeCommand(work, {QStringLiteral("push"), QStringLiteral("-q"), QStringLiteral("origin"), QStringLiteral("HEAD:main")}));
    operation->addAction([scratch](ScriptedGitOperation &) { scratch->remove(); });
    return enqueue(operation);
}

GitOperation *GitService::changePracticeFile(const PracticeChange &change)
{
    auto *operation = newOperation(L(QStringLiteral("operation.practiceChange")));
    const QString root = m_state->root();
    operation->addAction([root, change](ScriptedGitOperation &self) {
        if (root.isEmpty() || !PracticeProject::isPractice(root) || !writeChange(root, change))
            self.failWith(blocked(QStringLiteral("guard_downloadFolderNotCreated")));
    });
    addStatusSteps(*operation);
    return enqueue(operation);
}

} // namespace gitease::core
