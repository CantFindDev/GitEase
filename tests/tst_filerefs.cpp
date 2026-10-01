#include "ui/components/FileRefCompleter.h"

#include <QAbstractItemView>
#include <QCompleter>
#include <QLineEdit>
#include <QTest>

using namespace gitease::ui;

// The "#" file picker in a note box (docs/ui/fixes/02 NT-2): it offers files as you type, a pick
// reads "#name" in the box and is stored as #{path}, and a "#word" never picked stays plain words.
class TestFileRefs : public QObject
{
    Q_OBJECT

private slots:
    void pickingAFileStoresAReference()
    {
        QLineEdit box;
        FileRefCompleter refs(&box);
        refs.setSource([] { return QStringList{QStringLiteral("story.txt")}; },
                       [] { return QStringList{QStringLiteral("Art/fountain.png"), QStringLiteral("story.txt")}; });
        box.show();
        QVERIFY(QTest::qWaitForWindowExposed(&box));
        QTest::keyClicks(&box, QStringLiteral("see #foun"));
        auto *completer = box.findChild<QCompleter *>();
        QVERIFY(completer);
        QTRY_VERIFY(completer->popup()->isVisible());
        QCOMPARE(completer->completionCount(), 1);
        QTest::keyClick(completer->popup(), Qt::Key_Down);
        QTest::keyClick(completer->popup(), Qt::Key_Return);
        QCOMPARE(box.text(), QStringLiteral("see #fountain.png "));
        QTest::keyClicks(&box, QStringLiteral("and #word"));
        QCOMPARE(refs.storedText(), QStringLiteral("see #{Art/fountain.png} and #word"));
    }

    void storedNoteReadsBack()
    {
        QLineEdit box;
        FileRefCompleter refs(&box);
        refs.setStoredText(QStringLiteral("look at #{My Art/big fountain.png} please"));
        QCOMPARE(box.text(), QStringLiteral("look at #big fountain.png please"));
        QCOMPARE(refs.storedText(), QStringLiteral("look at #{My Art/big fountain.png} please"));
    }

    void typedBracesStayWords()
    {
        QLineEdit box;
        FileRefCompleter refs(&box);
        box.setText(QStringLiteral("a #{literal} brace"));
        QCOMPARE(refs.storedText(), QStringLiteral("a \\#{literal} brace"));
    }
};

QTEST_MAIN(TestFileRefs)
#include "tst_filerefs.moc"
