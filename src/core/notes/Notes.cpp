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
        for (const QJsonValue &mention : entry.value(QStringLiteral("mentions")).toArray())
            note.mentions.append(mention.toString());
        file.entries.append(note);
    }
    return file;
}

QByteArray serializeNoteFile(const NoteFile &file)
{
    QJsonArray entries;
    for (const NoteEntry &note : file.entries) {
        QJsonObject entry{
            {QStringLiteral("id"), note.id},
            {QStringLiteral("file"), note.file.isEmpty() ? QJsonValue(QJsonValue::Null) : QJsonValue(note.file)},
            {QStringLiteral("text"), note.text},
            {QStringLiteral("createdAt"), writeTime(note.createdAt)},
            {QStringLiteral("editedAt"), writeTime(note.editedAt)},
            {QStringLiteral("deleted"), note.deleted},
        };
        if (!note.mentions.isEmpty())
            entry.insert(QStringLiteral("mentions"), QJsonArray::fromStringList(note.mentions));
        entries.append(entry);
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

std::optional<NoteFile> withEntryChanged(NoteFile file, const QString &entryId, const std::optional<QString> &text,
                                         const QDateTime &now)
{
    const auto entry = std::find_if(file.entries.begin(), file.entries.end(),
                                    [&entryId](const NoteEntry &candidate) { return candidate.id == entryId && !candidate.deleted; });
    if (entry == file.entries.end())
        return std::nullopt;
    if (text) {
        entry->text = text->trimmed();
        entry->editedAt = now;
    } else {
        entry->text.clear();
        entry->mentions.clear();
        entry->deleted = true;
        entry->editedAt = now;
    }
    return file;
}

QStringList mentionsIn(const QString &text, const QList<NotePerson> &people)
{
    QList<NotePerson> byLength = people;
    std::sort(byLength.begin(), byLength.end(), [](const NotePerson &a, const NotePerson &b) { return a.name.size() > b.name.size(); });
    const auto endsWord = [&text](qsizetype at) { return at >= text.size() || !text.at(at).isLetterOrNumber(); };
    QStringList found;
    for (qsizetype at = text.indexOf(QLatin1Char('@')); at >= 0; at = text.indexOf(QLatin1Char('@'), at + 1)) {
        if (at > 0 && text.at(at - 1).isLetterOrNumber())
            continue;
        const QStringView rest = QStringView(text).mid(at + 1);
        for (const QLatin1StringView everyone : {QLatin1StringView("everyone"), QLatin1StringView("all")}) {
            if (rest.startsWith(everyone, Qt::CaseInsensitive) && endsWord(at + 1 + everyone.size())
                && !found.contains(kEveryoneMention))
                found.append(QString(kEveryoneMention));
        }
        for (const NotePerson &person : std::as_const(byLength)) {
            if (!person.name.isEmpty() && rest.startsWith(person.name, Qt::CaseInsensitive) && endsWord(at + 1 + person.name.size())) {
                if (!found.contains(person.userId))
                    found.append(person.userId);
                break;
            }
        }
    }
    return found;
}

QHash<QString, QList<Note>> notesByFile(const NotesBySnapshot &grouped)
{
    QHash<QString, QList<Note>> byFile;
    for (const QList<Note> &notes : grouped) {
        for (const Note &note : notes) {
            if (!note.file.isEmpty())
                byFile[note.file].append(note);
        }
    }
    for (QList<Note> &notes : byFile)
        std::stable_sort(notes.begin(), notes.end(), [](const Note &a, const Note &b) { return a.when < b.when; });
    return byFile;
}

QList<Note> pendingNotes(const QList<std::pair<QString, NoteFile>> &files)
{
    const QString waiting = QStringLiteral("pending");
    QHash<QString, QString> addedIn;
    for (const auto &[path, file] : files)
        addedIn.insert(path, waiting);
    QList<Note> notes = groupNotes(files, addedIn, {}).value(waiting);
    for (Note &note : notes)
        note.snapshotId.clear();
    return notes;
}

bool mentionsPerson(const Note &note, const QString &userId)
{
    return note.mentions.contains(kEveryoneMention) || (!userId.isEmpty() && note.mentions.contains(userId));
}

bool allEntriesDeleted(const NoteFile &file)
{
    return std::all_of(file.entries.cbegin(), file.entries.cend(), [](const NoteEntry &entry) { return entry.deleted; });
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
            note.mentions = entry.mentions;
            note.entryId = entry.id;
            grouped[target].append(note);
        }
    }
    for (QList<Note> &notes : grouped)
        std::stable_sort(notes.begin(), notes.end(), [](const Note &a, const Note &b) { return a.when < b.when; });
    return grouped;
}

} // namespace gitease::core
