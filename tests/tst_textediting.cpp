#include "core/preview/TextEditing.h"

#include <QTest>

using namespace gitease::core;

class TestTextEditing : public QObject {
    Q_OBJECT
private slots:
    void decidesWhatCanBeEdited()
    {
        QCOMPARE(TextEditing::check(-1, {}, false), EditBlock::Missing);
        QCOMPARE(TextEditing::check(10, "hello", true), EditBlock::ReservedByOther);
        QCOMPARE(TextEditing::check(TextEditing::kMaxBytes + 1, {}, false), EditBlock::TooBig);
        // A Unity font asset keeps its atlas on one line of millions of characters.
        const QByteArray atlas = "m_Name: Exo2\n" + QByteArray(TextEditing::kMaxLineBytes + 1, 'a') + "\n";
        QCOMPARE(TextEditing::check(atlas.size(), atlas, false), EditBlock::LongLines);
        QCOMPARE(TextEditing::check(12, "short\nlines\n", false), EditBlock::None);
        QCOMPARE(TextEditing::check(4, QByteArray("PK\0\3", 4), false), EditBlock::NotText);
        QCOMPARE(TextEditing::check(5, "hello", false), EditBlock::None);
        QCOMPARE(TextEditing::check(0, {}, false), EditBlock::None);
    }

    void keepsLineEndsAndTheMarkAsTheyWere()
    {
        const QList<QByteArray> files{
            "one\ntwo\n",
            "one\r\ntwo\r\n",
            "\xEF\xBB\xBFşarkı\r\nsöz",
            "no newline at the end",
            "",
            "\n",
            "\r\n\r\n",
        };
        for (const QByteArray &bytes : files) {
            const std::optional<TextFile> file = TextEditing::decode(bytes);
            QVERIFY2(file, bytes.constData());
            QVERIFY(!file->text.contains(QLatin1Char('\r')));
            QCOMPARE(TextEditing::encode(*file), bytes);
        }
    }

    void editsKeepTheFilesLineEnds()
    {
        std::optional<TextFile> file = TextEditing::decode("a\r\nb\r\n");
        QVERIFY(file);
        QVERIFY(file->crlf);
        QCOMPARE(file->text, QStringLiteral("a\nb"));
        file->text = QStringLiteral("a\nnew\nb");
        QCOMPARE(TextEditing::encode(*file), QByteArray("a\r\nnew\r\nb\r\n"));
    }

    void refusesWhatIsNotUtf8Text()
    {
        QVERIFY(!TextEditing::decode(QByteArray("a\0b", 3)));
        QVERIFY(!TextEditing::decode("caf\xE9"));
    }

    void choosesColouringByEnding()
    {
        QCOMPARE(TextEditing::syntaxFor(QStringLiteral("Assets/Scripts/Player.cs")), Syntax::CLike);
        QCOMPARE(TextEditing::syntaxFor(QStringLiteral("player.gd")), Syntax::Python);
        QCOMPARE(TextEditing::syntaxFor(QStringLiteral("README.MD")), Syntax::Markdown);
        QCOMPARE(TextEditing::syntaxFor(QStringLiteral(".gitignore")), Syntax::Shell);
        QCOMPARE(TextEditing::syntaxFor(QStringLiteral("notes.txt")), Syntax::Plain);
        QCOMPARE(TextEditing::syntaxFor(QStringLiteral("Makefile")), Syntax::Plain);
    }
};

QTEST_GUILESS_MAIN(TestTextEditing)
#include "tst_textediting.moc"
