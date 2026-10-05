#include "core/model/Coordination.h"

#include <QJsonDocument>
#include <QJsonObject>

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

QStringList fetchRefspecs()
{
    return {QStringLiteral("+refs/gitease/lock/*:refs/gitease/online/lock/*"),
            QStringLiteral("+refs/gitease/rewrites/*:refs/gitease/online/rewrites/*"),
            QStringLiteral("+refs/gitease/presence/*:refs/gitease/online/presence/*")};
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

} // namespace gitease::core::Coordination
