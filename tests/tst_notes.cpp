#include "core/notes/Notes.h"

#include "core/i18n/Localization.h"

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
    void anEntryIsEditedOrDeletedInPlace();
    void mentionsFindPeopleAndEveryone();
    void mentionSpansCoverWholeNames();
    void pendingNotesBelongToNoSnapshotYet();
    void correctionsKeepTheirKindAndTheNewestWins();
    void aNoteChangedOnTwoComputersKeepsTheLastChange();
    void oldSettingsSnapshotsAreHiddenToo();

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

void TestNotes::anEntryIsEditedOrDeletedInPlace()
{
    const QDateTime now(QDate(2026, 9, 30), QTime(10, 0), QTimeZone::UTC);
    const std::optional<NoteFile> edited = withEntryChanged(sample(), QStringLiteral("e1"), QStringLiteral("  fixed now  "), now);
    QVERIFY(edited.has_value());
    QCOMPARE(edited->entries.first().text, QStringLiteral("fixed now"));
    QCOMPARE(edited->entries.first().editedAt, now);
    QVERIFY(!allEntriesDeleted(*edited));

    const std::optional<NoteFile> deleted = withEntryChanged(*edited, QStringLiteral("e1"), std::nullopt, now);
    QVERIFY(deleted.has_value());
    QVERIFY(deleted->entries.first().deleted);
    QVERIFY(deleted->entries.first().text.isEmpty());
    QVERIFY(allEntriesDeleted(*deleted));

    QVERIFY(!withEntryChanged(*deleted, QStringLiteral("e1"), QStringLiteral("again"), now).has_value());
    QVERIFY(!withEntryChanged(sample(), QStringLiteral("nope"), QStringLiteral("x"), now).has_value());
}

void TestNotes::mentionSpansCoverWholeNames()
{
    const QString text = QStringLiteral("@everyone look, @ada moreno and @Ada fixed it. Mail ada@x.org, ping @lin.");
    const QList<MentionSpan> spans = mentionSpans(text, {QStringLiteral("Ada"), QStringLiteral("Ada Moreno")});
    QCOMPARE(spans.size(), 4);
    QVERIFY(spans.at(0).everyone);
    QCOMPARE(text.mid(spans.at(0).start, spans.at(0).length), QStringLiteral("@everyone"));
    // The longest name wins, compared without case; the name keeps its own spelling.
    QCOMPARE(text.mid(spans.at(1).start, spans.at(1).length), QStringLiteral("@ada moreno"));
    QCOMPARE(spans.at(1).name, QStringLiteral("Ada Moreno"));
    QCOMPARE(spans.at(2).name, QStringLiteral("Ada"));
    // An email address isn't a tag; an unknown "@word" is, without its full stop.
    QCOMPARE(text.mid(spans.at(3).start, spans.at(3).length), QStringLiteral("@lin"));
    QVERIFY(spans.at(3).name.isEmpty() && !spans.at(3).everyone);
    QVERIFY(mentionSpans(QStringLiteral("@ alone, @@"), {}).isEmpty());
}

void TestNotes::mentionsFindPeopleAndEveryone()
{
    const QList<NotePerson> people{{QStringLiteral("Ada"), QStringLiteral("ada1")},
                                   {QStringLiteral("Ada Lovelace"), QStringLiteral("ada2")},
                                   {QStringLiteral("Çağrı"), QStringLiteral("cagri")}};
    QCOMPARE(mentionsIn(QStringLiteral("@ada lovelace can you look? cc @Çağrı"), people),
             (QStringList{QStringLiteral("ada2"), QStringLiteral("cagri")}));
    QCOMPARE(mentionsIn(QStringLiteral("@Ada, then @Ada again"), people), QStringList{QStringLiteral("ada1")});
    QCOMPARE(mentionsIn(QStringLiteral("heads up @everyone and @all"), people), QStringList{QString(kEveryoneMention)});
    QVERIFY(mentionsIn(QStringLiteral("mail me at me@Ada.com or @Adam"), people).isEmpty());

    Note note;
    note.mentions = {QStringLiteral("ada2")};
    QVERIFY(mentionsPerson(note, QStringLiteral("ada2")));
    QVERIFY(!mentionsPerson(note, QStringLiteral("cagri")));
    note.mentions = {QString(kEveryoneMention)};
    QVERIFY(mentionsPerson(note, QStringLiteral("cagri")));

    NoteFile file = sample();
    file.entries.first().mentions = {QStringLiteral("ada2")};
    QCOMPARE(parseNoteFile(serializeNoteFile(file))->entries.first().mentions, QStringList{QStringLiteral("ada2")});
}

void TestNotes::pendingNotesBelongToNoSnapshotYet()
{
    NoteFile waiting = sample();
    waiting.targetCommit.clear();
    NoteFile gone = sample();
    gone.targetCommit.clear();
    gone.entries.first().deleted = true;
    const QList<Note> notes = pendingNotes({{QStringLiteral(".gitease/notes/u/w.json"), waiting},
                                            {QStringLiteral(".gitease/notes/u/g.json"), gone}});
    QCOMPARE(notes.size(), 1);
    QVERIFY(notes.first().snapshotId.isEmpty());
    QCOMPARE(notes.first().file, QStringLiteral("Assets/Ağaç.png"));
    QCOMPARE(notes.first().notePath, QStringLiteral(".gitease/notes/u/w.json"));
}

QTEST_GUILESS_MAIN(TestNotes)
void TestNotes::correctionsKeepTheirKindAndTheNewestWins()
{
    const QDateTime base(QDate(2026, 10, 4), QTime(9, 0), QTimeZone::UTC);
    NoteFile first = sample();
    first.entries.first().file.clear();
    first.entries.first().kind = QString(kCorrectionKind);
    first.entries.first().text = QStringLiteral("Chapter three");
    first.entries.first().createdAt = base;
    const std::optional<NoteFile> read = parseNoteFile(serializeNoteFile(first));
    QVERIFY(read);
    QCOMPARE(read->entries.first().kind, QString(kCorrectionKind));

    NoteFile second = first;
    second.entries.first().text = QStringLiteral("Chapter 3: the storm");
    second.entries.first().createdAt = base.addSecs(60);
    NoteFile message = sample();
    message.entries.first().createdAt = base.addSecs(30);

    const QList<Snapshot> history{snapshot(QStringLiteral("abc"), QStringLiteral("Chapter 3"), base)};
    NotesBySnapshot grouped = groupNotes({{QStringLiteral(".gitease/notes/u/2.json"), second},
                                          {QStringLiteral(".gitease/notes/u/1.json"), first},
                                          {QStringLiteral(".gitease/notes/u/3.json"), message}},
                                         {}, history);
    const QHash<QString, QString> corrections = takeCorrections(grouped);
    QCOMPARE(corrections.value(QStringLiteral("abc")), QStringLiteral("Chapter 3: the storm"));
    QCOMPARE(grouped.value(QStringLiteral("abc")).size(), 1);
    QCOMPARE(grouped.value(QStringLiteral("abc")).first().text, message.entries.first().text);

    NotesBySnapshot onlyCorrections = groupNotes({{QStringLiteral(".gitease/notes/u/1.json"), first}}, {}, history);
    QCOMPARE(takeCorrections(onlyCorrections).size(), 1);
    QVERIFY(onlyCorrections.isEmpty());
}

void TestNotes::aNoteChangedOnTwoComputersKeepsTheLastChange()
{
    const QDateTime base(QDate(2026, 10, 7), QTime(9, 0), QTimeZone::UTC);
    NoteFile ours = sample();
    ours.entries.first().createdAt = base;
    NoteEntry second = ours.entries.first();
    second.id = QStringLiteral("e2");
    second.text = QStringLiteral("only here");
    NoteFile theirs = ours;
    ours.entries.append(second);
    theirs.entries.first().text = QStringLiteral("edited there");
    theirs.entries.first().editedAt = base.addSecs(60);

    NoteFile together = mergedNoteFile(ours, theirs);
    QCOMPARE(together.entries.size(), 2);
    QCOMPARE(together.entries.first().text, QStringLiteral("edited there"));
    QCOMPARE(together.entries.at(1).text, QStringLiteral("only here"));

    NoteFile deleted = ours;
    deleted.entries.first().deleted = true;
    deleted.entries.first().text.clear();
    deleted.entries.first().editedAt = base.addSecs(60);
    together = mergedNoteFile(theirs, deleted); // edited and deleted at the same moment: deleted
    QVERIFY(together.entries.first().deleted);
}

void TestNotes::oldSettingsSnapshotsAreHiddenToo()
{
    QVERIFY(Localization::instance().load(QStringLiteral("en")));
    const QDateTime when(QDate(2026, 10, 7), QTime(9, 0), QTimeZone::UTC);
    for (const QString &title : {L(QStringLiteral("snapshotMessage.teamTags")),
                                 L(QStringLiteral("snapshotMessage.versionColor"), {{QStringLiteral("version"), QStringLiteral("çizimler 2")}}),
                                 L(QStringLiteral("snapshotMessage.projectLook")), L(QStringLiteral("snapshotMessage.producerTag"))}) {
        QVERIFY2(isOldSettingsTitle(title), qPrintable(title));
    }
    for (const QString &title : {L(QStringLiteral("snapshotMessage.leftOutKind"), {{QStringLiteral("kind"), QStringLiteral("video")}}),
                                 QStringLiteral("Update the tags and conventions in chapter 2")}) {
        QVERIFY2(!isOldSettingsTitle(title), qPrintable(title));
    }
    Snapshot marked = snapshot(QStringLiteral("a"), L(QStringLiteral("snapshotMessage.teamTags")), when);
    QVERIFY(!isNoteSnapshot(marked)); // the title alone is not enough: the timeline checks its files
    markAsNoteSnapshot(marked);
    QVERIFY(isNoteSnapshot(marked));
    QCOMPARE(marked.subject, L(QStringLiteral("snapshotMessage.teamTags")));
}

#include "tst_notes.moc"
