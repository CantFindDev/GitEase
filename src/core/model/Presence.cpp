#include "core/model/Presence.h"

#include <QJsonDocument>
#include <QJsonObject>

namespace gitease::core::Presence {

QString statusKey(PresenceStatus status)
{
    switch (status) {
    case PresenceStatus::Online: return QStringLiteral("online");
    case PresenceStatus::Idle: return QStringLiteral("idle");
    case PresenceStatus::DoNotDisturb: return QStringLiteral("dnd");
    case PresenceStatus::Invisible: return QStringLiteral("invisible");
    case PresenceStatus::Offline: return QStringLiteral("offline");
    }
    return QStringLiteral("online");
}

PresenceStatus statusFromKey(const QString &key)
{
    for (PresenceStatus status : {PresenceStatus::Online, PresenceStatus::Idle, PresenceStatus::DoNotDisturb,
                                  PresenceStatus::Invisible, PresenceStatus::Offline}) {
        if (statusKey(status) == key)
            return status;
    }
    return PresenceStatus::Online;
}

QByteArray serialize(const PresenceRecord &record)
{
    const QJsonObject object{
        {QStringLiteral("schemaVersion"), 1},
        {QStringLiteral("personalId"), record.personalId},
        {QStringLiteral("userId"), record.userId},
        {QStringLiteral("name"), record.name},
        {QStringLiteral("status"), statusKey(record.status)},
        {QStringLiteral("updatedAt"), record.updatedAt.toUTC().toString(Qt::ISODateWithMs)},
    };
    return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

std::optional<PresenceRecord> parse(const QByteArray &json)
{
    const QJsonObject object = QJsonDocument::fromJson(json).object();
    if (object.value(QStringLiteral("schemaVersion")).toInt() != 1)
        return std::nullopt;
    PresenceRecord record;
    record.personalId = object.value(QStringLiteral("personalId")).toString();
    record.userId = object.value(QStringLiteral("userId")).toString();
    record.name = object.value(QStringLiteral("name")).toString();
    record.status = statusFromKey(object.value(QStringLiteral("status")).toString());
    record.updatedAt = QDateTime::fromString(object.value(QStringLiteral("updatedAt")).toString(), Qt::ISODateWithMs);
    if (record.personalId.isEmpty() || !record.updatedAt.isValid())
        return std::nullopt;
    return record;
}

PresenceStatus effective(const PresenceRecord &record, const QDateTime &now)
{
    if (record.status == PresenceStatus::Invisible || record.updatedAt.secsTo(now) > qint64(kStaleMinutes) * 60)
        return PresenceStatus::Offline;
    return record.status;
}

bool allowsNotifications(PresenceStatus status)
{
    return status != PresenceStatus::DoNotDisturb;
}

} // namespace gitease::core::Presence
