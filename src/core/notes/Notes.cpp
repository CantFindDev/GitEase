#include "core/notes/Notes.h"

#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>

#include <algorithm>

namespace gitease::core {
namespace {

/// The line GitEase writes at the end of a note snapshot's description.
constexpr QLatin1StringView kNoteMarker{"GitEase-Kind: note"};

QDateTime readTime(const QJsonValue &value)
{
    return value.isString() ? QDateTime::fromString(value.toString(), Qt::ISODate) : QDateTime();
}

QJsonValue writeTime(const QDateTime &time)
{
    return time.isValid() ? QJsonValue(time.toUTC().toString(Qt::ISODate)) : QJsonValue(QJsonValue::Null);
}

} // namespace

bool isNotePath(const QString &path)
{
    return path.startsWith(kNotesFolder) && path.size() > kNotesFolder.size() && path.at(kNotesFolder.size()) == QLatin1Char('/');
}

QString noteUserId(const QString &email)
{
    const QByteArray digest = QCryptographicHash::hash(email.trimmed().toLower().toUtf8(), QCryptographicHash::Sha1);
    return QString::fromLatin1(digest.toHex().left(12));
}

std::optional<NoteFile> parseNoteFile(const QByteArray &json)
{
    QJsonParseError error;
    const QJsonDocument document = QJsonDocument::fromJson(json, &error);
    if (error.error != QJsonParseError::NoError || !document.isObject())
        return std::nullopt;
    const QJsonObject object = document.object();
    NoteFile file;
    file.schemaVersion = object.value(QStringLiteral("schemaVersion")).toInt(0);
    if (file.schemaVersion != 1)
        return std::nullopt;
    file.author = object.value(QStringLiteral("author")).toString();
    file.userId = object.value(QStringLiteral("userId")).toString();
    file.createdAt = readTime(object.value(QStringLiteral("createdAt")));
    file.targetCommit = object.value(QStringLiteral("targetCommit")).toString();
    file.targetSubject = object.value(QStringLiteral("targetSubject")).toString();
    file.targetTime = readTime(object.value(QStringLiteral("targetTime")));
    const QJsonArray entries = object.value(QStringLiteral("entries")).toArray();
    file.entries.reserve(entries.size());
    for (const QJsonValue &value : entries) {
        const QJsonObject entry = value.toObject();
        NoteEntry note;
        note.id = entry.value(QStringLiteral("id")).toString();
        note.file = entry.value(QStringLiteral("file")).toString();
        note.text = entry.value(QStringLiteral("text")).toString();
        note.createdAt = readTime(entry.value(QStringLiteral("createdAt")));
        note.editedAt = readTime(entry.value(QStringLiteral("editedAt")));
        note.deleted = entry.value(QStringLiteral("deleted")).toBool(false);
        file.entries.append(note);
    }
    return file;
}

QByteArray serializeNoteFile(const NoteFile &file)
{
    QJsonArray entries;
    for (const NoteEntry &note : file.entries) {
        entries.append(QJsonObject{
            {QStringLiteral("id"), note.id},
            {QStringLiteral("file"), note.file.isEmpty() ? QJsonValue(QJsonValue::Null) : QJsonValue(note.file)},
            {QStringLiteral("text"), note.text},
            {QStringLiteral("createdAt"), writeTime(note.createdAt)},
            {QStringLiteral("editedAt"), writeTime(note.editedAt)},
            {QStringLiteral("deleted"), note.deleted},
        });
    }
    const QJsonObject object{
        {QStringLiteral("schemaVersion"), file.schemaVersion},
        {QStringLiteral("author"), file.author},
        {QStringLiteral("userId"), file.userId},
        {QStringLiteral("createdAt"), writeTime(file.createdAt)},
        {QStringLiteral("targetCommit"), file.targetCommit.isEmpty() ? QJsonValue(QJsonValue::Null) : QJsonValue(file.targetCommit)},
        {QStringLiteral("targetSubject"), file.targetSubject},
        {QStringLiteral("targetTime"), writeTime(file.targetTime)},
        {QStringLiteral("entries"), entries},
    };
    return QJsonDocument(object).toJson(QJsonDocument::Indented);
}

QString noteSnapshotMessage(const QString &title)
{
    return title + QStringLiteral("\n\n") + kNoteMarker;
}

bool isNoteSnapshot(const Snapshot &snapshot)
{
    return snapshot.description.trimmed().endsWith(kNoteMarker);
}

NotesBySnapshot groupNotes(const QList<std::pair<QString, NoteFile>> &files, const QHash<QString, QString> &addedIn,
                           const QList<Snapshot> &history)
{
    QSet<QString> known;
    known.reserve(history.size());
    for (const Snapshot &snapshot : history)
        known.insert(snapshot.id);
    const auto replayedAs = [&history](const NoteFile &file) {
        for (const Snapshot &snapshot : history) {
            if (snapshot.subject == file.targetSubject && snapshot.when == file.targetTime)
                return snapshot.id;
        }
        return QString();
    };

    NotesBySnapshot grouped;
    for (const auto &[path, file] : files) {
        QString target = file.targetCommit.isEmpty() ? addedIn.value(path) : file.targetCommit;
        if (!known.contains(target) && !file.targetCommit.isEmpty() && file.targetTime.isValid())
            target = replayedAs(file);
        if (target.isEmpty())
            continue;
        for (const NoteEntry &entry : file.entries) {
            if (entry.deleted || entry.text.trimmed().isEmpty())
                continue;
            Note note;
            note.snapshotId = target;
            note.author = file.author;
            note.userId = file.userId;
            note.file = entry.file;
            note.text = entry.text;
            note.when = entry.createdAt.isValid() ? entry.createdAt : file.createdAt;
            note.edited = entry.editedAt.isValid();
            note.notePath = path;
            note.entryId = entry.id;
            grouped[target].append(note);
        }
    }
    for (QList<Note> &notes : grouped)
        std::stable_sort(notes.begin(), notes.end(), [](const Note &a, const Note &b) { return a.when < b.when; });
    return grouped;
}

} // namespace gitease::core
