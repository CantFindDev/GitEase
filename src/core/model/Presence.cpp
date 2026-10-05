#include "core/model/Presence.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QStringList>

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
    QJsonObject object{
        {QStringLiteral("schemaVersion"), 1},
        {QStringLiteral("personalId"), record.personalId},
        {QStringLiteral("userId"), record.userId},
        {QStringLiteral("name"), record.name},
        {QStringLiteral("status"), statusKey(record.status)},
        {QStringLiteral("updatedAt"), record.updatedAt.toUTC().toString(Qt::ISODateWithMs)},
    };
    if (!record.sound.isEmpty())
        object.insert(QStringLiteral("sound"), record.sound);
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
    const QString sound = object.value(QStringLiteral("sound")).toString();
    if (sound.startsWith(QLatin1StringView("sound.")) && soundFileName(sound.mid(6)) == sound)
        record.sound = sound;
    if (record.personalId.isEmpty() || !record.updatedAt.isValid())
        return std::nullopt;
    return record;
}

QString soundFileName(const QString &suffix)
{
    static const QStringList kinds{QStringLiteral("wav"), QStringLiteral("mp3"), QStringLiteral("ogg"),
                                   QStringLiteral("m4a"), QStringLiteral("flac")};
    const QString lower = suffix.toLower();
    return kinds.contains(lower) ? QStringLiteral("sound.") + lower : QString();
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
