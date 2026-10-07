#include "core/local/SharedRecords.h"

#include "core/local/GiteaseFolder.h"
#include "core/model/Coordination.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSet>

#include <algorithm>

namespace gitease::core::SharedRecords {

namespace {

/// The git folder of the project at `root`: `.git` itself, or where a `.git` file points.
QString gitDirOf(const QString &root)
{
    const QString dotGit = QDir(root).filePath(QStringLiteral(".git"));
    const QFileInfo info(dotGit);
    if (info.isDir())
        return dotGit;
    QFile file(dotGit);
    if (!info.isFile() || !file.open(QIODevice::ReadOnly))
        return QString();
    const QString line = QString::fromUtf8(file.readLine()).trimmed();
    if (!line.startsWith(QLatin1StringView("gitdir:")))
        return QString();
    return QDir(root).absoluteFilePath(line.mid(7).trimmed());
}

} // namespace

QString onlineCopy(const QString &remote)
{
    return Coordination::copyRoot(remote) + QStringLiteral("shared/main");
}

QString sharedPathOf(const QString &projectPath)
{
    return isGiteasePath(projectPath) ? projectPath.mid(kGiteaseFolder.size() + 1) : QString();
}

QString projectPathOf(const QString &sharedPath)
{
    return QString(kGiteaseFolder) + QLatin1Char('/') + sharedPath;
}

QHash<QString, QString> parseTree(const QByteArray &output)
{
    QHash<QString, QString> tree;
    for (const QByteArray &record : output.split('\0')) {
        const qsizetype tab = record.indexOf('\t');
        if (tab < 0)
            continue;
        const QList<QByteArray> fields = record.left(tab).split(' ');
        if (fields.size() < 3 || fields.at(1) != "blob")
            continue;
        tree.insert(QString::fromUtf8(record.mid(tab + 1)), QString::fromLatin1(fields.at(2)));
    }
    return tree;
}

QByteArray indexInfo(const QHash<QString, QString> &tree)
{
    QStringList paths = tree.keys();
    std::sort(paths.begin(), paths.end());
    QByteArray info;
    for (const QString &path : std::as_const(paths))
        info += "100644 " + tree.value(path).toLatin1() + '\t' + path.toUtf8() + '\0';
    return info;
}

MergePlan planMerge(const QHash<QString, QString> &base, const QHash<QString, QString> &ours,
                    const QHash<QString, QString> &theirs)
{
    QSet<QString> paths;
    for (const QHash<QString, QString> *side : {&base, &ours, &theirs}) {
        for (auto it = side->cbegin(); it != side->cend(); ++it)
            paths.insert(it.key());
    }
    MergePlan plan;
    for (const QString &path : std::as_const(paths)) {
        const QString was = base.value(path);
        const QString mine = ours.value(path);
        const QString other = theirs.value(path);
        QString taken;
        if (mine == other || other == was) {
            taken = mine;
        } else if (mine == was) {
            taken = other;
        } else {
            taken = mine.isEmpty() ? other : mine; // a change beats a removal
            if (!mine.isEmpty() && !other.isEmpty())
                plan.bothChanged.append(path);
        }
        if (!taken.isEmpty())
            plan.tree.insert(path, taken);
    }
    std::sort(plan.bothChanged.begin(), plan.bothChanged.end());
    return plan;
}

bool isMirrored(const QString &sharedPath)
{
    return !sharedPath.isEmpty() && !sharedPath.startsWith(QLatin1StringView("notes/"));
}

QString mirrorFolder(const QString &localFolder)
{
    return localFolder.isEmpty() ? QString() : QDir(localFolder).filePath(QStringLiteral("shared"));
}

QString settingsFile(const QString &root, const QString &name)
{
    const QString gitDir = gitDirOf(root);
    if (!gitDir.isEmpty()) {
        const QString mirror = mirrorFolder(QDir(gitDir).filePath(QStringLiteral("gitease")));
        if (QFileInfo(mirror).isDir())
            return QDir(mirror).filePath(name);
    }
    return QDir(root).filePath(projectPathOf(name));
}

QString heldFolder(const QString &localFolder)
{
    return localFolder.isEmpty() ? QString() : QDir(localFolder).filePath(QStringLiteral("held"));
}

QString heldFile(const QString &localFolder, const QString &notePath)
{
    const QString shared = sharedPathOf(notePath);
    return localFolder.isEmpty() || shared.isEmpty() ? QString() : QDir(heldFolder(localFolder)).filePath(shared);
}

QString heldLocation(const QString &root, const QString &localFolder, const QString &notePath)
{
    const QString local = heldFile(localFolder, notePath);
    const QString old = QDir(root).filePath(notePath);
    return !local.isEmpty() && (QFileInfo::exists(local) || !QFileInfo::exists(old)) ? local : old;
}

} // namespace gitease::core::SharedRecords
