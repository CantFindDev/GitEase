#include "core/local/GiteaseFolder.h"

#include "core/fs/PathUtils.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

namespace gitease::core {

namespace {

constexpr int kSchemaVersion = 1;

/// The record file inside `localFolder`.
QString recordPath(const QString &localFolder)
{
    return QDir(localFolder).filePath(QStringLiteral("own-files.json"));
}

/// The record as stored, or nullopt when the file is missing or not a JSON object.
std::optional<QJsonObject> readRecord(const QString &localFolder)
{
    QFile file(recordPath(localFolder));
    if (localFolder.isEmpty() || !file.open(QIODevice::ReadOnly))
        return std::nullopt;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll());
    if (!document.isObject())
        return std::nullopt;
    return document.object();
}

} // namespace

bool isGiteasePath(const QString &path)
{
    return path.startsWith(kGiteaseFolder) && path.size() > kGiteaseFolder.size()
        && path.at(kGiteaseFolder.size()) == QLatin1Char('/');
}

GiteaseRepair planGiteaseRepair(const QList<FileChange> &files, const QHash<QString, QString> &own,
                                const QHash<QString, QString> &onDisk)
{
    GiteaseRepair repair;
    for (const FileChange &file : files) {
        const bool inside = isGiteasePath(file.path) || isGiteasePath(file.originalPath);
        if (!inside || file.kind == ChangeKind::Conflicted)
            continue;
        if (file.kind == ChangeKind::New) {
            const QString hash = onDisk.value(file.path);
            if (!hash.isEmpty() && own.value(file.path) == hash)
                continue;
            (file.indexCode == '?' ? repair.remove : repair.restore).append(file.path);
            continue;
        }
        repair.restore.append(file.path);
        if (!file.originalPath.isEmpty())
            repair.restore.append(file.originalPath);
    }
    return repair;
}

namespace OwnFiles {

QString hashOf(const QByteArray &content)
{
    return QString::fromLatin1(QCryptographicHash::hash(content, QCryptographicHash::Sha256).toHex());
}

std::optional<QHash<QString, QString>> read(const QString &localFolder)
{
    const std::optional<QJsonObject> record = readRecord(localFolder);
    if (!record)
        return std::nullopt;
    QHash<QString, QString> files;
    const QJsonObject stored = record->value(QLatin1StringView("files")).toObject();
    for (auto it = stored.constBegin(); it != stored.constEnd(); ++it)
        files.insert(it.key(), it.value().toString());
    return files;
}

bool write(const QString &localFolder, const QHash<QString, QString> &files)
{
    if (localFolder.isEmpty() || !QDir().mkpath(localFolder))
        return false;
    QJsonObject record = readRecord(localFolder).value_or(QJsonObject());
    QJsonObject stored;
    for (auto it = files.constBegin(); it != files.constEnd(); ++it)
        stored.insert(it.key(), it.value());
    record.insert(QStringLiteral("schemaVersion"), kSchemaVersion);
    record.insert(QStringLiteral("files"), stored);

    QSaveFile file(recordPath(localFolder));
    if (!file.open(QIODevice::WriteOnly))
        return false;
    file.write(QJsonDocument(record).toJson(QJsonDocument::Indented));
    return file.commit();
}

bool remember(const QString &localFolder, const QString &root, const QString &path)
{
    QFile file(PathUtils::absolutePath(root, path));
    QHash<QString, QString> files = read(localFolder).value_or(QHash<QString, QString>());
    if (file.open(QIODevice::ReadOnly))
        files.insert(path, hashOf(file.readAll()));
    else
        files.remove(path);
    return write(localFolder, files);
}

} // namespace OwnFiles

} // namespace gitease::core
