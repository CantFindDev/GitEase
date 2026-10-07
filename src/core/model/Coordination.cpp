#include "core/model/Coordination.h"

#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>

namespace gitease::core::Coordination {
namespace {

/// A time as the records write it: UTC, ISO 8601 with milliseconds.
QString writeTime(const QDateTime &time)
{
    return time.toUTC().toString(Qt::ISODateWithMs);
}

/// A time written by writeTime, or invalid.
QDateTime readTime(const QJsonValue &value)
{
    return QDateTime::fromString(value.toString(), Qt::ISODateWithMs);
}

} // namespace

QString copyRoot(const QString &remote)
{
    return remote.isEmpty() || remote == QLatin1StringView("origin") ? QStringLiteral("refs/gitease/online/")
                                                                     : QStringLiteral("refs/gitease/servers/%1/").arg(remote);
}

QString lockCopy(const QString &remote)
{
    return copyRoot(remote) + QStringLiteral("lock/history");
}

QString rewritesCopy(const QString &remote)
{
    return copyRoot(remote) + QStringLiteral("rewrites/");
}

QString renamesCopy(const QString &remote)
{
    return copyRoot(remote) + QStringLiteral("renames/");
}

QString presenceCopy(const QString &remote)
{
    return copyRoot(remote) + QStringLiteral("presence/");
}

QStringList fetchRefspecs(const QString &remote)
{
    const QString root = copyRoot(remote);
    return {QStringLiteral("+refs/gitease/lock/*:") + root + QStringLiteral("lock/*"),
            QStringLiteral("+refs/gitease/rewrites/*:") + root + QStringLiteral("rewrites/*"),
            QStringLiteral("+refs/gitease/renames/*:") + root + QStringLiteral("renames/*"),
            QStringLiteral("+refs/gitease/presence/*:") + root + QStringLiteral("presence/*"),
            QStringLiteral("+refs/gitease/shared/*:") + root + QStringLiteral("shared/*")};
}

QByteArray serializeLock(const HistoryLock &lock)
{
    const QJsonObject object{
        {QStringLiteral("schemaVersion"), 1},
        {QStringLiteral("kind"), QStringLiteral("historyRewrite")},
        {QStringLiteral("owner"), QJsonObject{{QStringLiteral("userId"), lock.ownerId}, {QStringLiteral("name"), lock.ownerName}}},
        {QStringLiteral("targetBranch"), lock.version},
        {QStringLiteral("acquiredAt"), writeTime(lock.acquiredAt)},
        {QStringLiteral("expiresAt"), writeTime(lock.expiresAt)},
        {QStringLiteral("reason"), lock.reason},
    };
    return QJsonDocument(object).toJson(QJsonDocument::Indented);
}

std::optional<HistoryLock> parseLock(const QByteArray &json)
{
    const QJsonObject object = QJsonDocument::fromJson(json).object();
    if (object.value(QStringLiteral("schemaVersion")).toInt() != 1
        || object.value(QStringLiteral("kind")).toString() != QLatin1StringView("historyRewrite"))
        return std::nullopt;
    HistoryLock lock;
    const QJsonObject owner = object.value(QStringLiteral("owner")).toObject();
    lock.ownerId = owner.value(QStringLiteral("userId")).toString();
    lock.ownerName = owner.value(QStringLiteral("name")).toString();
    lock.version = object.value(QStringLiteral("targetBranch")).toString();
    lock.acquiredAt = readTime(object.value(QStringLiteral("acquiredAt")));
    lock.expiresAt = readTime(object.value(QStringLiteral("expiresAt")));
    lock.reason = object.value(QStringLiteral("reason")).toString();
    return lock;
}

QByteArray serializeRewrite(const RewriteRecord &record)
{
    QJsonObject map;
    for (auto it = record.map.cbegin(); it != record.map.cend(); ++it)
        map.insert(it.key(), it.value());
    const QJsonObject object{
        {QStringLiteral("schemaVersion"), 1},
        {QStringLiteral("id"), record.id},
        {QStringLiteral("branch"), record.version},
        {QStringLiteral("oldTip"), record.oldTip},
        {QStringLiteral("newTip"), record.newTip},
        {QStringLiteral("map"), map},
        {QStringLiteral("by"), record.byName},
        {QStringLiteral("at"), writeTime(record.at)},
    };
    return QJsonDocument(object).toJson(QJsonDocument::Indented);
}

std::optional<RewriteRecord> parseRewrite(const QByteArray &json)
{
    const QJsonObject object = QJsonDocument::fromJson(json).object();
    if (object.value(QStringLiteral("schemaVersion")).toInt() != 1)
        return std::nullopt;
    RewriteRecord record;
    record.id = object.value(QStringLiteral("id")).toString();
    record.version = object.value(QStringLiteral("branch")).toString();
    record.oldTip = object.value(QStringLiteral("oldTip")).toString();
    record.newTip = object.value(QStringLiteral("newTip")).toString();
    const QJsonObject map = object.value(QStringLiteral("map")).toObject();
    for (auto it = map.constBegin(); it != map.constEnd(); ++it)
        record.map.insert(it.key(), it.value().toString());
    record.byName = object.value(QStringLiteral("by")).toString();
    record.at = readTime(object.value(QStringLiteral("at")));
    if (record.id.isEmpty() || record.version.isEmpty() || record.oldTip.isEmpty() || record.newTip.isEmpty())
        return std::nullopt;
    return record;
}

QByteArray serializeRename(const RenameRecord &record)
{
    const QJsonObject object{
        {QStringLiteral("schemaVersion"), 1},
        {QStringLiteral("kind"), QStringLiteral("versionRename")},
        {QStringLiteral("id"), record.id},
        {QStringLiteral("from"), record.from},
        {QStringLiteral("to"), record.to},
        {QStringLiteral("tip"), record.tip},
        {QStringLiteral("by"), record.byName},
        {QStringLiteral("at"), writeTime(record.at)},
    };
    return QJsonDocument(object).toJson(QJsonDocument::Indented);
}

std::optional<RenameRecord> parseRename(const QByteArray &json)
{
    const QJsonObject object = QJsonDocument::fromJson(json).object();
    if (object.value(QStringLiteral("schemaVersion")).toInt() != 1
        || object.value(QStringLiteral("kind")).toString() != QLatin1StringView("versionRename"))
        return std::nullopt;
    RenameRecord record;
    record.id = object.value(QStringLiteral("id")).toString();
    record.from = object.value(QStringLiteral("from")).toString();
    record.to = object.value(QStringLiteral("to")).toString();
    record.tip = object.value(QStringLiteral("tip")).toString();
    record.byName = object.value(QStringLiteral("by")).toString();
    record.at = readTime(object.value(QStringLiteral("at")));
    if (record.id.isEmpty() || record.from.isEmpty() || record.to.isEmpty() || record.from == record.to || !record.at.isValid())
        return std::nullopt;
    return record;
}

QList<RenameRecord> renamesToFollow(QList<RenameRecord> records, const QStringList &applied)
{
    records.removeIf([&applied](const RenameRecord &record) { return applied.contains(record.id); });
    std::stable_sort(records.begin(), records.end(), [](const RenameRecord &a, const RenameRecord &b) { return a.at < b.at; });
    return records;
}

} // namespace gitease::core::Coordination
