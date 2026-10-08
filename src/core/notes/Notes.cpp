#include "core/notes/Notes.h"

#include "core/i18n/Localization.h"

#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMutex>
#include <QRegularExpression>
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
    return time.isValid() ? QJsonValue(time.toUTC().toString(Qt::ISODateWithMs)) : QJsonValue(QJsonValue::Null);
}

/// What older GitEase called the settings snapshots it made, as one pattern; {version} matches any name.
QRegularExpression buildSettingsTitles()
{
    const QString name = QStringLiteral("VERSIONNAMEPLACEHOLDER");
    const QVariantMap anyVersion{{QStringLiteral("version"), name}};
    QStringList titles;
    for (const char *key : {"snapshotMessage.teamTags", "snapshotMessage.projectLook", "snapshotMessage.producerTag",
                            "snapshotMessage.producerTagRemoved", "snapshotMessage.versionColor"}) {
        titles.append(QRegularExpression::escape(L(QString::fromLatin1(key), anyVersion))
                          .replace(name, QStringLiteral(".+")));
    }
    return QRegularExpression(QStringLiteral("^(?:") + titles.join(QLatin1Char('|')) + QStringLiteral(")$"));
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
        note.kind = entry.value(QStringLiteral("kind")).toString();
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
        if (!note.kind.isEmpty())
            entry.insert(QStringLiteral("kind"), note.kind);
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

QList<MentionSpan> mentionSpans(const QString &text, const QStringList &names)
{
    QStringList byLength = names;
    std::sort(byLength.begin(), byLength.end(), [](const QString &a, const QString &b) { return a.size() > b.size(); });
    const auto endsWord = [&text](qsizetype at) { return at >= text.size() || !text.at(at).isLetterOrNumber(); };
    const auto wordChar = [](QChar c) { return c.isLetterOrNumber() || c == QLatin1Char('_') || c == QLatin1Char('.') || c == QLatin1Char('-'); };
    QList<MentionSpan> spans;
    for (qsizetype at = text.indexOf(QLatin1Char('@')); at >= 0; at = text.indexOf(QLatin1Char('@'), at + 1)) {
        if (at > 0 && text.at(at - 1).isLetterOrNumber())
            continue;
        const QStringView rest = QStringView(text).mid(at + 1);
        MentionSpan span;
        span.start = at;
        for (const QLatin1StringView everyone : {QLatin1StringView("everyone"), QLatin1StringView("all")}) {
            if (span.length == 0 && rest.startsWith(everyone, Qt::CaseInsensitive) && endsWord(at + 1 + everyone.size())) {
                span.length = 1 + everyone.size();
                span.everyone = true;
            }
        }
        for (const QString &name : std::as_const(byLength)) {
            if (span.length == 0 && !name.isEmpty() && rest.startsWith(name, Qt::CaseInsensitive) && endsWord(at + 1 + name.size())) {
                span.length = 1 + name.size();
                span.name = name;
            }
        }
        if (span.length == 0) {
            qsizetype end = at + 1;
            while (end < text.size() && wordChar(text.at(end)))
                ++end;
            // A trailing full stop ends the sentence, not the name.
            while (end > at + 1 && (text.at(end - 1) == QLatin1Char('.') || text.at(end - 1) == QLatin1Char('-')))
                --end;
            span.length = end - at;
        }
        if (span.length > 1) {
            spans.append(span);
            at += span.length - 1;
        }
    }
    return spans;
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

NoteFile mergedNoteFile(const NoteFile &ours, const NoteFile &theirs)
{
    NoteFile result = ours;
    const auto changedAt = [](const NoteEntry &entry) { return entry.editedAt.isValid() ? entry.editedAt : entry.createdAt; };
    for (const NoteEntry &other : theirs.entries) {
        const auto mine = std::find_if(result.entries.begin(), result.entries.end(),
                                       [&other](const NoteEntry &entry) { return entry.id == other.id; });
        if (mine == result.entries.end()) {
            result.entries.append(other);
            continue;
        }
        const QDateTime mineAt = changedAt(*mine);
        const QDateTime otherAt = changedAt(other);
        if (otherAt > mineAt || (otherAt == mineAt && other.deleted && !mine->deleted))
            *mine = other;
    }
    return result;
}

bool isNoteSnapshot(const Snapshot &snapshot)
{
    return snapshot.description.trimmed().endsWith(kNoteMarker);
}

bool isOldSettingsTitle(const QString &subject)
{
    // Built again only when the wording changes (it may be read after the first snapshots are shown).
    static QMutex guard;
    static QString builtFor;
    static QRegularExpression titles;
    const QMutexLocker locked(&guard);
    const QString probe = L(QStringLiteral("snapshotMessage.teamTags"));
    if (probe != builtFor) {
        builtFor = probe;
        titles = buildSettingsTitles();
    }
    return titles.match(subject).hasMatch();
}

void markAsNoteSnapshot(Snapshot &snapshot)
{
    if (!isNoteSnapshot(snapshot))
        snapshot.description = noteSnapshotMessage(snapshot.description.trimmed());
}

void hideNoteSnapshots(QList<Snapshot> &snapshots, QList<VersionTip> &versions, QList<VersionTip> &onlineTips, QString &headId)
{
    QHash<QString, QString> under;
    for (const Snapshot &snapshot : std::as_const(snapshots)) {
        if (isNoteSnapshot(snapshot) && !snapshot.isMerge())
            under.insert(snapshot.id, snapshot.parents.value(0));
    }
    if (under.isEmpty())
        return;
    const auto resolve = [&under](QString id) {
        for (int guard = 0; under.contains(id) && guard < 100000; ++guard)
            id = under.value(id);
        return id;
    };
    snapshots.removeIf([&under](const Snapshot &snapshot) { return under.contains(snapshot.id); });
    for (Snapshot &snapshot : snapshots) {
        QStringList parents;
        for (const QString &parent : std::as_const(snapshot.parents)) {
            const QString shown = resolve(parent);
            if (!shown.isEmpty() && !parents.contains(shown))
                parents.append(shown);
        }
        snapshot.parents = parents;
    }
    for (QList<VersionTip> *tips : {&versions, &onlineTips}) {
        for (VersionTip &tip : *tips)
            tip.snapshotId = resolve(tip.snapshotId);
    }
    headId = resolve(headId);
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
            note.kind = entry.kind;
            grouped[target].append(note);
        }
    }
    for (QList<Note> &notes : grouped)
        std::stable_sort(notes.begin(), notes.end(), [](const Note &a, const Note &b) { return a.when < b.when; });
    return grouped;
}

QString tagsNoteText(const QStringList &ids)
{
    return ids.isEmpty() ? QStringLiteral("-") : ids.join(QLatin1Char('\n'));
}

QHash<QString, QStringList> takeTagSets(NotesBySnapshot &grouped)
{
    QHash<QString, QStringList> sets;
    QHash<QString, QDateTime> newest;
    for (auto it = grouped.begin(); it != grouped.end();) {
        QList<Note> &notes = it.value();
        for (const Note &note : std::as_const(notes)) {
            if (note.kind != kTagsKind)
                continue;
            if (!newest.contains(it.key()) || note.when >= newest.value(it.key())) {
                newest.insert(it.key(), note.when);
                QStringList ids = note.text.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
                ids.removeAll(QStringLiteral("-"));
                sets.insert(it.key(), ids);
            }
        }
        notes.removeIf([](const Note &note) { return note.kind == kTagsKind; });
        it = notes.isEmpty() ? grouped.erase(it) : std::next(it);
    }
    return sets;
}

QHash<QString, QString> takeCorrections(NotesBySnapshot &grouped)
{
    QHash<QString, QString> corrections;
    QHash<QString, QDateTime> newest;
    for (auto it = grouped.begin(); it != grouped.end();) {
        QList<Note> &notes = it.value();
        for (const Note &note : std::as_const(notes)) {
            if (note.kind != kCorrectionKind)
                continue;
            if (!newest.contains(it.key()) || note.when >= newest.value(it.key())) {
                newest.insert(it.key(), note.when);
                corrections.insert(it.key(), note.text.trimmed());
            }
        }
        notes.removeIf([](const Note &note) { return note.kind == kCorrectionKind; });
        it = notes.isEmpty() ? grouped.erase(it) : std::next(it);
    }
    return corrections;
}

} // namespace gitease::core
