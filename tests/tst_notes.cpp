#include "core/notes/Notes.h"

#include <QTest>
#include <QTimeZone>

using namespace gitease::core;

/// Notes on snapshots (docs/06): the file format both ways, which paths and snapshots are notes,
/// and grouping entries under the snapshot they are about, including one Sync replayed.
class TestNotes : public QObject
{
    Q_OBJECT

private slots:
    void aNoteFileSurvivesARoundTrip();
    void brokenOrUnknownFilesAreRefused();
    void notePathsAndSnapshotsAreRecognised();
    void userIdsAreStableAndIgnoreCase();
    void notesGroupUnderTheirSnapshotOldestFirst();
    void aReplayedTargetIsFoundByTitleAndTime();

private:
    static NoteFile sample();
    static Snapshot snapshot(const QString &id, const QString &subject, const QDateTime &when);
};

NoteFile TestNotes::sample()
{
    NoteFile file;
    file.author = QStringLiteral("Ada");
    file.userId = noteUserId(QStringLiteral("ada@example.com"));
    file.createdAt = QDateTime(QDate(2026, 9, 29), QTime(14, 3), QTimeZone::UTC);
    file.targetCommit = QStringLiteral("abc");
    file.targetSubject = QStringLiteral("Chapter 3");
    file.targetTime = QDateTime(QDate(2026, 9, 28), QTime(9, 0), QTimeZone::UTC);
    NoteEntry entry;
    entry.id = QStringLiteral("e1");
    entry.file = QStringLiteral("Assets/Ağaç.png");
    entry.text = QStringLiteral("this file is broken\nsecond line");
    entry.createdAt = file.createdAt;
    file.entries = {entry};
    return file;
}

Snapshot TestNotes::snapshot(const QString &id, const QString &subject, const QDateTime &when)
{
    Snapshot result;
    result.id = id;
    result.subject = subject;
    result.when = when;
    return result;
}

void TestNotes::aNoteFileSurvivesARoundTrip()
{
    const NoteFile original = sample();
    const std::optional<NoteFile> read = parseNoteFile(serializeNoteFile(original));
    QVERIFY(read);
    QCOMPARE(read->author, original.author);
    QCOMPARE(read->userId, original.userId);
    QCOMPARE(read->createdAt, original.createdAt);
    QCOMPARE(read->targetCommit, original.targetCommit);
    QCOMPARE(read->targetSubject, original.targetSubject);
    QCOMPARE(read->targetTime, original.targetTime);
    QCOMPARE(read->entries.size(), 1);
    QCOMPARE(read->entries.first().file, original.entries.first().file);
    QCOMPARE(read->entries.first().text, original.entries.first().text);
    QVERIFY(!read->entries.first().editedAt.isValid());
    QVERIFY(!read->entries.first().deleted);
}

void TestNotes::brokenOrUnknownFilesAreRefused()
{
    QVERIFY(!parseNoteFile("{ not json"));
    QVERIFY(!parseNoteFile("[]"));
    QVERIFY(!parseNoteFile("{\"schemaVersion\": 2, \"entries\": []}"));
    QVERIFY(parseNoteFile("{\"schemaVersion\": 1, \"entries\": []}"));
}

void TestNotes::notePathsAndSnapshotsAreRecognised()
{
    QVERIFY(isNotePath(QStringLiteral(".gitease/notes/abc/1.json")));
    QVERIFY(!isNotePath(QStringLiteral(".gitease/notes")));
    QVERIFY(!isNotePath(QStringLiteral(".gitease/notesy/1.json")));
    QVERIFY(!isNotePath(QStringLiteral("art/.gitease/notes/1.json")));

    Snapshot note;
    note.description = noteSnapshotMessage(QStringLiteral("Note on \"Chapter 3\""));
    QVERIFY(isNoteSnapshot(note));
    Snapshot ordinary;
    ordinary.description = QStringLiteral("Chapter 3\n\nMentions GitEase-Kind somewhere");
    QVERIFY(!isNoteSnapshot(ordinary));
}

void TestNotes::userIdsAreStableAndIgnoreCase()
{
    QCOMPARE(noteUserId(QStringLiteral("Ada@Example.com ")), noteUserId(QStringLiteral("ada@example.com")));
    QCOMPARE(noteUserId(QStringLiteral("ada@example.com")).size(), 12);
    QVERIFY(noteUserId(QStringLiteral("ada@example.com")) != noteUserId(QStringLiteral("mat@example.com")));
}

void TestNotes::notesGroupUnderTheirSnapshotOldestFirst()
{
    const QDateTime base(QDate(2026, 9, 29), QTime(12, 0), QTimeZone::UTC);
    NoteFile later = sample();
    later.targetCommit.clear();
    later.entries.first().createdAt = base.addSecs(60);
    NoteFile earlier = sample();
    earlier.entries.first().createdAt = base;
    earlier.entries.first().text = QStringLiteral("first");
    NoteEntry gone = earlier.entries.first();
    gone.id = QStringLiteral("e2");
    gone.deleted = true;
    earlier.entries.append(gone);

    const QList<Snapshot> history{snapshot(QStringLiteral("abc"), QStringLiteral("Chapter 3"), base)};
    const NotesBySnapshot grouped = groupNotes({{QStringLiteral(".gitease/notes/u/2.json"), later},
                                                {QStringLiteral(".gitease/notes/u/1.json"), earlier}},
                                               {{QStringLiteral(".gitease/notes/u/2.json"), QStringLiteral("abc")}}, history);
    QCOMPARE(grouped.size(), 1);
    const QList<Note> notes = grouped.value(QStringLiteral("abc"));
    QCOMPARE(notes.size(), 2);
    QCOMPARE(notes.at(0).text, QStringLiteral("first"));
    QCOMPARE(notes.at(1).notePath, QStringLiteral(".gitease/notes/u/2.json"));
    QCOMPARE(notes.at(1).file, QStringLiteral("Assets/Ağaç.png"));
}

void TestNotes::aReplayedTargetIsFoundByTitleAndTime()
{
    const NoteFile file = sample();
    const QList<Snapshot> history{snapshot(QStringLiteral("new-id"), file.targetSubject, file.targetTime),
                                  snapshot(QStringLiteral("other"), QStringLiteral("Chapter 3"), file.targetTime.addSecs(5))};
    const NotesBySnapshot grouped = groupNotes({{QStringLiteral(".gitease/notes/u/1.json"), file}}, {}, history);
    QCOMPARE(grouped.value(QStringLiteral("new-id")).size(), 1);
    QVERIFY(!grouped.contains(QStringLiteral("abc")));
}

QTEST_GUILESS_MAIN(TestNotes)
#include "tst_notes.moc"
