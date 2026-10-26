#include "core/coordination/OtherVersionChanges.h"

#include "core/coordination/AutoReserve.h"
#include "core/i18n/Localization.h"
#include "core/notes/Notes.h"

#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>

namespace gitease::core::OtherVersionChanges {

QList<Source> toLookAt(const QList<Source> &candidates, const QString &current, const ProjectConfig::OtherVersions &settings,
                       const QDateTime &now)
{
    QList<Source> sources;
    if (!settings.enabled)
        return sources;
    const QDateTime since = now.addDays(-settings.days);
    for (const Source &source : candidates) {
        if (source.version.isEmpty() || source.version == current || AutoReserve::versionIsOff(source.version, settings.skippedVersions))
            continue;
        if (!source.tipTime.isValid() || source.tipTime < since)
            continue;
        if (std::any_of(sources.cbegin(), sources.cend(), [&source](const Source &kept) { return kept.ref == source.ref; }))
            continue;
        sources.append(source);
    }
    return sources;
}

QList<OtherVersionChange> parseLog(const QByteArray &output, const QString &version)
{
    // Each snapshot is "\x01<name>\0<time>\0\n<file>\0<file>\0…", newest first.
    QList<OtherVersionChange> changes;
    QSet<QString> seen;
    for (const QByteArray &snapshot : output.split('\x01')) {
        const QList<QByteArray> fields = snapshot.split('\0');
        if (fields.size() < 2)
            continue;
        const QString person = QString::fromUtf8(fields.at(0));
        bool ok = false;
        const qint64 seconds = fields.at(1).trimmed().toLongLong(&ok);
        if (!ok)
            continue;
        for (qsizetype i = 2; i < fields.size(); ++i) {
            QByteArray name = fields.at(i);
            if (i == 2 && name.startsWith('\n'))
                name.remove(0, 1);
            if (name.isEmpty())
                continue;
            const QString path = QString::fromUtf8(name);
            if (isNotePath(path) || seen.contains(path))
                continue;
            seen.insert(path);
            changes.append({path, version, person, QDateTime::fromSecsSinceEpoch(seconds), 0, false});
        }
    }
    return changes;
}

QList<OtherVersionChange> merged(const QList<OtherVersionChange> &changes)
{
    QHash<QString, qsizetype> at;
    QList<OtherVersionChange> kept;
    for (const OtherVersionChange &change : changes) {
        const QString key = dismissKey(change.version, change.path);
        const auto found = at.constFind(key);
        if (found == at.cend()) {
            at.insert(key, kept.size());
            kept.append(change);
        } else if (change.when > kept.at(*found).when || (change.when == kept.at(*found).when && change.online)) {
            kept[*found] = change;
        }
    }
    std::sort(kept.begin(), kept.end(), [](const OtherVersionChange &a, const OtherVersionChange &b) {
        if (a.path != b.path)
            return a.path < b.path;
        if (a.when != b.when)
            return a.when > b.when;
        return a.version < b.version;
    });
    return kept;
}

QList<OtherVersionChange> toWarn(const QList<OtherVersionChange> &changes, const QList<FileChange> &files,
                                 const QSet<QString> &dismissed)
{
    QSet<QString> changed;
    for (const FileChange &file : files) {
        changed.insert(file.path);
        if (!file.originalPath.isEmpty())
            changed.insert(file.originalPath);
    }
    QList<OtherVersionChange> warn;
    for (const OtherVersionChange &change : changes) {
        if (changed.contains(change.path) && !dismissed.contains(dismissKey(change.version, change.path)))
            warn.append(change);
    }
    return warn;
}

QString describe(const OtherVersionChange &change, const QDateTime &now)
{
    const QString person = change.person.isEmpty() ? L(QStringLiteral("common.someoneElse")) : change.person;
    return L(QStringLiteral("otherVersions.changedIn"), {{QStringLiteral("version"), change.version},
                                                          {QStringLiteral("person"), person},
                                                          {QStringLiteral("when"), howLongAgo(change.when, now)}});
}

QString howLongAgo(const QDateTime &when, const QDateTime &now)
{
    const qint64 seconds = std::max<qint64>(0, when.secsTo(now));
    constexpr qint64 kMinute = 60;
    constexpr qint64 kHour = 60 * kMinute;
    constexpr qint64 kDay = 24 * kHour;
    if (seconds < kMinute)
        return L(QStringLiteral("otherVersions.justNow"));
    if (seconds < kHour)
        return Ln(QStringLiteral("otherVersions.minutesAgo"), int(seconds / kMinute));
    if (seconds < kDay)
        return Ln(QStringLiteral("otherVersions.hoursAgo"), int(seconds / kHour));
    return Ln(QStringLiteral("otherVersions.daysAgo"), int(seconds / kDay));
}

QString dismissKey(const QString &version, const QString &path)
{
    return version + QLatin1Char('\n') + path;
}

QSet<QString> readDismissed(const QByteArray &json)
{
    QSet<QString> keys;
    for (const QJsonValue &item : QJsonDocument::fromJson(json).object().value(QStringLiteral("dismissed")).toArray()) {
        const QJsonObject entry = item.toObject();
        const QString version = entry.value(QStringLiteral("version")).toString();
        const QString path = entry.value(QStringLiteral("path")).toString();
        if (!version.isEmpty() && !path.isEmpty())
            keys.insert(dismissKey(version, path));
    }
    return keys;
}

QByteArray dismissedRecord(const QSet<QString> &keys)
{
    QStringList sorted(keys.cbegin(), keys.cend());
    sorted.sort();
    QJsonArray entries;
    for (const QString &key : std::as_const(sorted)) {
        const qsizetype split = key.indexOf(QLatin1Char('\n'));
        if (split <= 0)
            continue;
        entries.append(QJsonObject{{QStringLiteral("version"), key.left(split)}, {QStringLiteral("path"), key.mid(split + 1)}});
    }
    return QJsonDocument(QJsonObject{{QStringLiteral("dismissed"), entries}}).toJson(QJsonDocument::Indented);
}

} // namespace gitease::core::OtherVersionChanges
