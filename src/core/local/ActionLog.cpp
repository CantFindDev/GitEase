#include "core/local/ActionLog.h"

#include <QDir>
#include <QFileInfo>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

#include <algorithm>
#include <optional>

namespace gitease::core::ActionLog {
namespace {

/// The log's file inside `localFolder`.
QString pathIn(const QString &localFolder)
{
    return QDir(localFolder).filePath(QStringLiteral("actions.jsonl"));
}

/// One record as a single line of compact JSON, without the newline.
QByteArray toLine(const ActionRecord &record)
{
    QJsonObject object{
        {QStringLiteral("when"), record.when.toUTC().toString(Qt::ISODateWithMs)},
        {QStringLiteral("what"), record.what},
        {QStringLiteral("ok"), record.succeeded},
    };
    if (!record.errorCode.isEmpty())
        object.insert(QStringLiteral("error"), record.errorCode);
    if (!record.version.isEmpty())
        object.insert(QStringLiteral("version"), record.version);
    if (!record.before.isEmpty())
        object.insert(QStringLiteral("before"), record.before);
    if (!record.after.isEmpty())
        object.insert(QStringLiteral("after"), record.after);
    if (!record.backups.isEmpty())
        object.insert(QStringLiteral("backups"), QJsonArray::fromStringList(record.backups));
    return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

/// The record a line holds, or nothing when it isn't one.
std::optional<ActionRecord> fromLine(const QByteArray &line)
{
    const QJsonDocument document = QJsonDocument::fromJson(line);
    if (!document.isObject())
        return std::nullopt;
    const QJsonObject object = document.object();
    ActionRecord record;
    record.when = QDateTime::fromString(object.value(QStringLiteral("when")).toString(), Qt::ISODateWithMs);
    record.what = object.value(QStringLiteral("what")).toString();
    if (!record.when.isValid() || record.what.isEmpty())
        return std::nullopt;
    record.when = record.when.toLocalTime();
    record.succeeded = object.value(QStringLiteral("ok")).toBool(true);
    record.errorCode = object.value(QStringLiteral("error")).toString();
    record.version = object.value(QStringLiteral("version")).toString();
    record.before = object.value(QStringLiteral("before")).toString();
    record.after = object.value(QStringLiteral("after")).toString();
    for (const QJsonValue &backup : object.value(QStringLiteral("backups")).toArray())
        record.backups.append(backup.toString());
    return record;
}

/// The file's non-empty lines, oldest first.
QList<QByteArray> linesOf(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    QList<QByteArray> lines = file.readAll().split('\n');
    lines.removeIf([](const QByteArray &line) { return line.trimmed().isEmpty(); });
    return lines;
}

} // namespace

bool append(const QString &localFolder, const ActionRecord &record)
{
    if (localFolder.isEmpty() || !QDir().mkpath(localFolder))
        return false;
    const QString path = pathIn(localFolder);
    {
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Append))
            return false;
        if (file.write(toLine(record) + '\n') < 0)
            return false;
    }

    constexpr qint64 kTrimAbove = 512 * 1024;
    if (QFileInfo(path).size() < kTrimAbove)
        return true;
    QList<QByteArray> lines = linesOf(path);
    if (lines.size() <= kKept)
        return true;
    lines = lines.mid(lines.size() - kKept);
    QSaveFile trimmed(path);
    if (!trimmed.open(QIODevice::WriteOnly))
        return false;
    for (const QByteArray &line : lines)
        trimmed.write(line + '\n');
    return trimmed.commit();
}

QList<ActionRecord> read(const QString &localFolder, int limit)
{
    QList<ActionRecord> records;
    if (localFolder.isEmpty())
        return records;
    const QList<QByteArray> lines = linesOf(pathIn(localFolder));
    for (auto line = lines.crbegin(); line != lines.crend() && records.size() < limit; ++line) {
        if (std::optional<ActionRecord> record = fromLine(*line))
            records.append(std::move(*record));
    }
    return records;
}

} // namespace gitease::core::ActionLog
