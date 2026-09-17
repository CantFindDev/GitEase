#include "core/parsing/LockParser.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>

namespace gitease::core {
namespace {

std::optional<FileLock> parseLock(const QJsonValue &value, bool mine)
{
    if (!value.isObject())
        return std::nullopt;
    const QJsonObject object = value.toObject();
    const QString path = object.value(QLatin1StringView("path")).toString();
    if (path.isEmpty())
        return std::nullopt;

    FileLock lock;
    lock.path = path;
    lock.mine = mine;
    // git-lfs writes the id as a string, but older servers have been seen sending a number.
    const QJsonValue id = object.value(QLatin1StringView("id"));
    lock.id = id.isDouble() ? QString::number(qint64(id.toDouble())) : id.toString();
    lock.owner = object.value(QLatin1StringView("owner")).toObject().value(QLatin1StringView("name")).toString();
    lock.lockedAt = QDateTime::fromString(object.value(QLatin1StringView("locked_at")).toString(), Qt::ISODate);
    return lock;
}

bool appendAll(const QJsonValue &value, bool mine, QList<FileLock> &locks)
{
    if (value.isUndefined() || value.isNull())
        return true; // the server sent no locks of this kind
    if (!value.isArray())
        return false;
    for (const QJsonValue &entry : value.toArray()) {
        const std::optional<FileLock> lock = parseLock(entry, mine);
        if (!lock)
            return false;
        locks.append(*lock);
    }
    return true;
}

} // namespace

std::optional<QList<FileLock>> parseLocks(const QByteArray &json)
{
    const QByteArray trimmed = json.trimmed();
    if (trimmed.isEmpty())
        return QList<FileLock>{}; // nothing is locked

    const QJsonDocument document = QJsonDocument::fromJson(trimmed);
    QList<FileLock> locks;
    if (document.isArray()) {
        if (!appendAll(document.array(), false, locks))
            return std::nullopt;
        return locks;
    }
    if (document.isObject()) {
        const QJsonObject object = document.object();
        if (!appendAll(object.value(QLatin1StringView("ours")), true, locks)
            || !appendAll(object.value(QLatin1StringView("theirs")), false, locks)) {
            return std::nullopt;
        }
        return locks;
    }
    return std::nullopt;
}

} // namespace gitease::core
