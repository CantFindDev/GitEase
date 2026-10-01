#include "core/notes/NoteRefs.h"

#include <QTest>

using namespace gitease::core;

// File references in notes, stored as #{path} (docs/ui/fixes/02 NT-2): what is a reference, what
// stays plain words, and that writing then reading gives the same path back.
class TestNoteRefs : public QObject
{
    Q_OBJECT

private slots:
    void plainWordsStayPlain()
    {
        QCOMPARE(parseNoteText(QStringLiteral("looks off #2 and #word")),
                 (QList<NoteRun>{{false, QStringLiteral("looks off #2 and #word")}}));
    }

    void referenceInTheMiddle()
    {
        QCOMPARE(parseNoteText(QStringLiteral("see #{Art/fountain.png} now")),
                 (QList<NoteRun>{{false, QStringLiteral("see ")}, {true, QStringLiteral("Art/fountain.png")},
                                 {false, QStringLiteral(" now")}}));
    }

    void referenceAtStartAndEnd()
    {
        QCOMPARE(parseNoteText(QStringLiteral("#{a.txt} and #{b.txt}")),
                 (QList<NoteRun>{{true, QStringLiteral("a.txt")}, {false, QStringLiteral(" and ")}, {true, QStringLiteral("b.txt")}}));
    }

    void roundTripKeepsAwkwardPaths_data()
    {
        QTest::addColumn<QString>("path");
        QTest::newRow("spaces") << QStringLiteral("My Art/big fountain.png");
        QTest::newRow("turkish") << QStringLiteral("Çizimler/şövalye ığdır.psd");
        QTest::newRow("dotfile") << QStringLiteral(".gitattributes");
        QTest::newRow("nested") << QStringLiteral("a/b/c/d/e.txt");
        QTest::newRow("braces") << QStringLiteral("odd {name}}.txt");
        QTest::newRow("backslash") << QStringLiteral("odd\\name.txt");
        QTest::newRow("hash") << QStringLiteral("#{already}.txt");
    }

    void roundTripKeepsAwkwardPaths()
    {
        QFETCH(QString, path);
        const QString stored = QStringLiteral("before ") + fileRef(path) + QStringLiteral(" after");
        QCOMPARE(filesInNote(stored), QStringList{path});
        QCOMPARE(readableNoteText(stored), QStringLiteral("before #") + path.section(QLatin1Char('/'), -1) + QStringLiteral(" after"));
    }

    void escapedOpeningIsLiteral()
    {
        const QString stored = escapeNoteWords(QStringLiteral("type #{x} by hand"));
        QCOMPARE(stored, QStringLiteral("type \\#{x} by hand"));
        QCOMPARE(parseNoteText(stored), (QList<NoteRun>{{false, QStringLiteral("type #{x} by hand")}}));
        QVERIFY(filesInNote(stored).isEmpty());
    }

    void unclosedOrEmptyIsPlain()
    {
        QCOMPARE(parseNoteText(QStringLiteral("open #{never")), (QList<NoteRun>{{false, QStringLiteral("open #{never")}}));
        QCOMPARE(parseNoteText(QStringLiteral("empty #{}")), (QList<NoteRun>{{false, QStringLiteral("empty #{}")}}));
    }

    void eachFileOnce()
    {
        QCOMPARE(filesInNote(fileRef(QStringLiteral("a")) + fileRef(QStringLiteral("a"))), QStringList{QStringLiteral("a")});
    }
};

QTEST_MAIN(TestNoteRefs)
#include "tst_noterefs.moc"
