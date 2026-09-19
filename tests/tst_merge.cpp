#include "core/merge/MergeDocument.h"
#include "core/service/GitService.h"
#include "core/service/RepositoryState.h"
#include "platform/IPlatform.h"
#include "support/OperationTracker.h"
#include "support/TempRepo.h"

#include <QTemporaryDir>
#include <QTest>

#include <memory>

using namespace gitease;
using namespace gitease::core;
using gitease::test::TempRepo;
using gitease::test::track;

namespace {

QString marker(char c, const char *label = nullptr)
{
    QString line(MergeDocument::kMarkerSize, QLatin1Char(c));
    if (label)
        line += QLatin1Char(' ') + QString::fromLatin1(label);
    return line;
}

QByteArray diff3(const QStringList &lines)
{
    return (lines.join(QLatin1Char('\n')) + QLatin1Char('\n')).toUtf8();
}

} // namespace

class TestMerge : public QObject {
    Q_OBJECT
private slots:
    void initTestCase()
    {
        QVERIFY2(!TempRepo::gitPath().isEmpty(), "git must be installed to run these tests");
        QVERIFY(m_configDir.isValid());
        qputenv("GIT_CONFIG_GLOBAL", m_configDir.filePath(QStringLiteral("gitconfig")).toUtf8());
        qputenv("GIT_CONFIG_NOSYSTEM", "1");
        m_platform = platform::createPlatform();
    }

    // ---- Pure: reading git's three-way result and combining picked lines ----

    void parsesSettledPartsAndConflicts()
    {
        const QByteArray output = diff3({QStringLiteral("Title"), marker('<', "yours"), QStringLiteral("sea view"),
                                         marker('|', "base"), QStringLiteral("window"), marker('='),
                                         QStringLiteral("mountains"), QStringLiteral("and a lake"), marker('>', "theirs"),
                                         QStringLiteral("The end")});
        const std::optional<MergeDocument> document = MergeDocument::parse(output, "Title\nsea view\nThe end\n");
        QVERIFY(document);
        QCOMPARE(document->chunks.size(), 3);
        QCOMPARE(document->conflictCount(), 1);
        const MergeChunk &conflict = document->chunks[1];
        QCOMPARE(conflict.yours, QStringList{QStringLiteral("sea view")});
        QCOMPARE(conflict.base, QStringList{QStringLiteral("window")});
        QCOMPARE(conflict.theirs, (QStringList{QStringLiteral("mountains"), QStringLiteral("and a lake")}));
        QCOMPARE(document->chunks[2].lines, QStringList{QStringLiteral("The end")});
    }

    void shortMarkerLikeTextIsJustText()
    {
        // The file's own "<<<<<<< " lines (e.g. an article about git) must not be taken as markers.
        const QByteArray output = diff3({QStringLiteral("<<<<<<< not a marker"), QStringLiteral("======="),
                                         marker('=') + QStringLiteral("x")});
        const std::optional<MergeDocument> document = MergeDocument::parse(output, {});
        QVERIFY(document);
        QCOMPARE(document->conflictCount(), 0);
        QCOMPARE(document->chunks.first().lines.size(), 3);
    }

    void brokenOutputIsRejected()
    {
        QVERIFY(!MergeDocument::parse(diff3({marker('<', "yours"), QStringLiteral("a")}), {}));
        QVERIFY(!MergeDocument::parse(diff3({marker('>', "theirs")}), {}));
    }

    void combiningPickedLines()
    {
        MergeChunk chunk;
        chunk.kind = MergeChunk::Kind::Conflict;
        chunk.yours = {QStringLiteral("a"), QStringLiteral("shared"), QStringLiteral("b")};
        chunk.theirs = {QStringLiteral("shared"), QStringLiteral("c")};

        ChunkChoice choice;
        choice.yours = {true, true, false};
        choice.theirs = {true, true};
        QCOMPARE(MergeDocument::combine(chunk, choice), (QStringList{QStringLiteral("a"), QStringLiteral("shared"), QStringLiteral("c")}));

        choice.skipDuplicates = false;
        QCOMPARE(MergeDocument::combine(chunk, choice),
                 (QStringList{QStringLiteral("a"), QStringLiteral("shared"), QStringLiteral("shared"), QStringLiteral("c")}));

        choice.skipDuplicates = true;
        choice.theirsFirst = true;
        QCOMPARE(MergeDocument::combine(chunk, choice), (QStringList{QStringLiteral("shared"), QStringLiteral("c"), QStringLiteral("a")}));

        ChunkChoice nothing;
        nothing.yours = {false, false, false};
        nothing.theirs = {false, false};
        QVERIFY(!nothing.isDecided());
        nothing.keepNothing = true;
        QVERIFY(nothing.isDecided());
        QVERIFY(MergeDocument::combine(chunk, nothing).isEmpty());
    }

    void resultKeepsLineEndings()
    {
        const QByteArray output = QByteArray("one\r\n") + marker('<', "yours").toUtf8() + "\r\nmine\r\n" + marker('|', "base").toUtf8()
                                  + "\r\nold\r\n" + marker('=').toUtf8() + "\r\ntheirs\r\n" + marker('>', "theirs").toUtf8() + "\r\n";
        const std::optional<MergeDocument> document = MergeDocument::parse(output, "one\r\nmine\r\n");
        QVERIFY(document);
        QCOMPARE(document->lineEnding, QStringLiteral("\r\n"));
        QCOMPARE(document->result(document->allFrom(true)), QByteArray("one\r\nmine\r\n"));
        QCOMPARE(document->result(document->allFrom(false)), QByteArray("one\r\ntheirs\r\n"));

        const std::optional<MergeDocument> noFinalNewline = MergeDocument::parse(diff3({QStringLiteral("only")}), "only");
        QVERIFY(noFinalNewline);
        QCOMPARE(noFinalNewline->result(noFinalNewline->emptyChoices()), QByteArray("only"));
    }

    // ---- With git: both sides of a real conflict ----

    void init()
    {
        if (!QString::fromLatin1(QTest::currentTestFunction()).startsWith(QLatin1StringView("git")))
            return;
        m_repo = std::make_unique<TempRepo>(QStringLiteral("birleştirme"));
        QVERIFY(m_repo->isValid());
        m_repo->writeFile(QStringLiteral("story.txt"), "Title\nShe looked outside.\nThe end\n");
        m_repo->writeFile(QStringLiteral("art/cover.psd"), QByteArray("8BPS\0\1base", 10));
        m_repo->commitAll(QStringLiteral("First"));
        m_repo->git({QStringLiteral("checkout"), QStringLiteral("-q"), QStringLiteral("-b"), QStringLiteral("ada")});
        m_repo->writeFile(QStringLiteral("story.txt"), "Title\nShe looked at the sea.\nThe end\n");
        m_repo->writeFile(QStringLiteral("art/cover.psd"), QByteArray("8BPS\0\1ada", 9));
        m_repo->commitAll(QStringLiteral("Ada's changes"));
        m_repo->git({QStringLiteral("checkout"), QStringLiteral("-q"), QStringLiteral("main")});
        m_repo->writeFile(QStringLiteral("story.txt"), "Title\nShe looked at the mountains.\nThe end\n");
        m_repo->writeFile(QStringLiteral("art/cover.psd"), QByteArray("8BPS\0\1mine", 10));
        m_repo->commitAll(QStringLiteral("My changes"));
        m_service = std::make_unique<GitService>(GitExecutable{TempRepo::gitPath(), m_platform.get()});
        runOk(m_service->openRepository(m_repo->root()));
        runOk(m_service->bringInVersion(QStringLiteral("ada")));
        QVERIFY(m_service->state()->status().hasConflicts());
    }

    void cleanup()
    {
        m_service.reset();
        m_repo.reset();
    }

    void gitConflictCombinedLineByLine()
    {
        ConflictFile file;
        runOk(m_service->loadConflict(QStringLiteral("story.txt"), [&](const ConflictFile &loaded) { file = loaded; }));
        QVERIFY(!file.binary);
        const std::optional<MergeDocument> document = MergeDocument::parse(file.diff3, file.yours);
        QVERIFY(document);
        QCOMPARE(document->conflictCount(), 1);
        const int index = document->conflictIndexes().first();
        QCOMPARE(document->chunks[index].yours, QStringList{QStringLiteral("She looked at the mountains.")});
        QCOMPARE(document->chunks[index].theirs, QStringList{QStringLiteral("She looked at the sea.")});

        QList<ChunkChoice> choices = document->emptyChoices();
        choices[index].yours = {true};
        choices[index].theirs = {true};
        runOk(m_service->resolveConflictWithContent(QStringLiteral("story.txt"), document->result(choices)));
        QCOMPARE(m_repo->readFile(QStringLiteral("story.txt")),
                 QByteArray("Title\nShe looked at the mountains.\nShe looked at the sea.\nThe end\n"));

        runOk(m_service->resolveConflict(QStringLiteral("art/cover.psd"), ConflictChoice::Mine));
        runOk(m_service->finishDecisions());
        QVERIFY(!m_service->state()->status().needsDecisions());
    }

    void gitBinaryFilesKeepBothAsSeparateFiles()
    {
        ConflictFile file;
        runOk(m_service->loadConflict(QStringLiteral("art/cover.psd"), [&](const ConflictFile &loaded) { file = loaded; }));
        QVERIFY(file.binary);

        runOk(m_service->resolveConflict(QStringLiteral("art/cover.psd"), ConflictChoice::BothFiles));
        QCOMPARE(m_repo->readFile(QStringLiteral("art/cover.psd")), QByteArray("8BPS\0\1mine", 10));
        QCOMPARE(m_repo->readFile(QStringLiteral("art/cover (from ada).psd")), QByteArray("8BPS\0\1ada", 9));

        runOk(m_service->resolveConflict(QStringLiteral("story.txt"), ConflictChoice::Theirs));
        runOk(m_service->finishDecisions());
        QVERIFY(m_repo->git({QStringLiteral("ls-files")}).contains("art/cover (from ada).psd"));
    }

private:
    void runOk(GitOperation *operation)
    {
        const auto outcome = track(operation);
        QTRY_VERIFY_WITH_TIMEOUT(outcome->finished, 60000);
        QVERIFY2(outcome->succeeded(), qPrintable(outcome->error.title() + QLatin1Char('\n') + outcome->error.details));
    }

    QTemporaryDir m_configDir;
    std::unique_ptr<platform::IPlatform> m_platform;
    std::unique_ptr<TempRepo> m_repo;
    std::unique_ptr<GitService> m_service;
};

QTEST_GUILESS_MAIN(TestMerge)
#include "tst_merge.moc"
