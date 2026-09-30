#include "core/parsing/StatusParser.h"

#include <QTest>

using namespace gitease::core;

namespace {

// Joins records the way `git status -z` does: each one terminated by NUL.
QByteArray records(std::initializer_list<QByteArray> parts)
{
    QByteArray out;
    for (const QByteArray &part : parts) {
        out += part;
        out += '\0';
    }
    return out;
}

const QByteArray kHash = "0123456789abcdef0123456789abcdef01234567";

QByteArray ordinary(const char *xy, const QByteArray &path)
{
    return QByteArray("1 ") + xy + " N... 100644 100644 100644 " + kHash + ' ' + kHash + ' ' + path;
}

} // namespace

class TestStatusParser : public QObject {
    Q_OBJECT
private slots:
    void ignoreListsAreKeptOutOfChangedFiles()
    {
        RepoStatus status;
        status.files = {{QStringLiteral(".gitignore"), {}, ChangeKind::Modified, '.', 'M'},
                        {QStringLiteral("Art/.gitignore"), {}, ChangeKind::New, '?', '?'},
                        {QStringLiteral("story.gitignore.txt"), {}, ChangeKind::Modified, '.', 'M'},
                        {QStringLiteral("cover.png"), {}, ChangeKind::Modified, '.', 'M'}};
        QCOMPARE(status.shownFiles().size(), 2);
        QCOMPARE(status.ignoreListChanges().size(), 2);
        QVERIFY(status.hasUnsavedChanges());

        status.files.first().kind = ChangeKind::Conflicted;
        QCOMPARE(status.shownFiles().size(), 3);
        QCOMPARE(status.ignoreListChanges().size(), 1);
    }

    void emptyOutputIsCleanRepository()
    {
        const auto status = parseStatus(QByteArray());
        QVERIFY(status.has_value());
        QVERIFY(status->files.isEmpty());
    }

    void branchHeaders()
    {
        const auto status = parseStatus(records({"# branch.oid " + kHash, "# branch.head main",
                                                 "# branch.upstream origin/main", "# branch.ab +3 -2"}));
        QVERIFY(status.has_value());
        QCOMPARE(status->headCommit, QString::fromLatin1(kHash));
        QCOMPARE(status->versionName, QStringLiteral("main"));
        QVERIFY(!status->detached);
        QCOMPARE(status->upstream, QStringLiteral("origin/main"));
        QCOMPARE(status->aheadCount, 3);
        QCOMPARE(status->behindCount, 2);
    }

    void freshRepositoryWithoutSnapshotsOrUpstream()
    {
        const auto status = parseStatus(records({"# branch.oid (initial)", "# branch.head main"}));
        QVERIFY(status.has_value());
        QVERIFY(!status->hasFirstSnapshot());
        QVERIFY(!status->hasUpstream());
    }

    void detachedHead()
    {
        const auto status = parseStatus(records({"# branch.oid " + kHash, "# branch.head (detached)"}));
        QVERIFY(status.has_value());
        QVERIFY(status->detached);
        QVERIFY(status->versionName.isEmpty());
    }

    void unicodeBranchName()
    {
        const auto status = parseStatus(records({"# branch.oid (initial)", "# branch.head " + QStringLiteral("çizimler-ğ").toUtf8()}));
        QVERIFY(status.has_value());
        QCOMPARE(status->versionName, QStringLiteral("çizimler-ğ"));
    }

    void changeKinds_data()
    {
        QTest::addColumn<QByteArray>("record");
        QTest::addColumn<int>("kind");

        QTest::newRow("modified in worktree") << ordinary(".M", "a.txt") << int(ChangeKind::Modified);
        QTest::newRow("modified in index") << ordinary("M.", "a.txt") << int(ChangeKind::Modified);
        QTest::newRow("type change") << ordinary(".T", "a.txt") << int(ChangeKind::Modified);
        QTest::newRow("added") << ordinary("A.", "a.txt") << int(ChangeKind::New);
        QTest::newRow("deleted in worktree") << ordinary(".D", "a.txt") << int(ChangeKind::Deleted);
        QTest::newRow("deleted in index") << ordinary("D.", "a.txt") << int(ChangeKind::Deleted);
        QTest::newRow("untracked") << QByteArray("? a.txt") << int(ChangeKind::New);
        QTest::newRow("conflict")
            << QByteArray("u UU N... 100644 100644 100644 100644 " + kHash + ' ' + kHash + ' ' + kHash + " a.txt")
            << int(ChangeKind::Conflicted);
    }

    void changeKinds()
    {
        QFETCH(QByteArray, record);
        QFETCH(int, kind);
        const auto status = parseStatus(records({record}));
        QVERIFY(status.has_value());
        QCOMPARE(status->files.size(), 1);
        QCOMPARE(status->files.first().path, QStringLiteral("a.txt"));
        QCOMPARE(int(status->files.first().kind), kind);
    }

    void pathsWithSpacesAndNonAscii()
    {
        const QString tracked = QStringLiteral("Çizimler/ana karakter taslağı.psd");
        const QString untracked = QStringLiteral("notlar/yeni dosya ğüşıöç.txt");
        const auto status = parseStatus(records({ordinary(".M", tracked.toUtf8()), "? " + untracked.toUtf8()}));
        QVERIFY(status.has_value());
        QCOMPARE(status->files.size(), 2);
        QCOMPARE(status->files.at(0).path, tracked);
        QCOMPARE(status->files.at(1).path, untracked);
    }

    void renameReadsOriginalPathFromNextRecord()
    {
        const QByteArray rename = "2 R. N... 100644 100644 100644 " + kHash + ' ' + kHash + " R100 new name.txt";
        const auto status = parseStatus(records({rename, "old name.txt", "? after.txt"}));
        QVERIFY(status.has_value());
        QCOMPARE(status->files.size(), 2);
        QCOMPARE(status->files.at(0).kind, ChangeKind::Renamed);
        QCOMPARE(status->files.at(0).path, QStringLiteral("new name.txt"));
        QCOMPARE(status->files.at(0).originalPath, QStringLiteral("old name.txt"));
        QCOMPARE(status->files.at(1).path, QStringLiteral("after.txt"));
    }

    void ignoredFilesAreSkipped()
    {
        const auto status = parseStatus(records({"! build/output.bin"}));
        QVERIFY(status.has_value());
        QVERIFY(status->files.isEmpty());
    }

    void malformedOutputIsRejected_data()
    {
        QTest::addColumn<QByteArray>("output");
        QTest::newRow("unknown record type") << records({"X something"});
        QTest::newRow("truncated ordinary") << records({"1 .M N... 100644"});
        QTest::newRow("rename without original") << records({"2 R. N... 100644 100644 100644 " + kHash + ' ' + kHash + " R100 new.txt"});
        QTest::newRow("bad ahead/behind") << records({"# branch.ab 3 2"});
        QTest::newRow("plain text") << QByteArray("On branch main\nnothing to commit\n");
    }

    void malformedOutputIsRejected()
    {
        QFETCH(QByteArray, output);
        QVERIFY(!parseStatus(output).has_value());
    }
};

QTEST_GUILESS_MAIN(TestStatusParser)
#include "tst_statusparser.moc"
