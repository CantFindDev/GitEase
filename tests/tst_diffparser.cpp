#include "core/parsing/DiffParser.h"

#include <QTest>

using namespace gitease::core;
using Type = DiffLine::Type;

class TestDiffParser : public QObject {
    Q_OBJECT
private slots:
    void textHunksWithLineNumbers()
    {
        const QByteArray output = "diff --git a/story.txt b/story.txt\n"
                                  "index 1111111..2222222 100644\n"
                                  "--- a/story.txt\n"
                                  "+++ b/story.txt\n"
                                  "@@ -1,3 +1,3 @@ Chapter 1\n"
                                  " Once upon a time\n"
                                  "-there was a cat.\n"
                                  "+there was a dragon.\n"
                                  " The end.\n"
                                  "@@ -10,2 +10,3 @@\n"
                                  " line ten\n"
                                  "+new line\n"
                                  " line eleven\n";
        const auto diff = parseDiff(output);
        QVERIFY(diff.has_value());
        QVERIFY(!diff->binary);
        QCOMPARE(diff->hunks.size(), 2);

        const DiffHunk &first = diff->hunks.at(0);
        QCOMPARE(first.header, QStringLiteral("Chapter 1"));
        QCOMPARE(first.lines.size(), 4);
        QCOMPARE(first.lines.at(0), (DiffLine{Type::Context, QStringLiteral("Once upon a time"), 1, 1}));
        QCOMPARE(first.lines.at(1), (DiffLine{Type::Removed, QStringLiteral("there was a cat."), 2, 0}));
        QCOMPARE(first.lines.at(2), (DiffLine{Type::Added, QStringLiteral("there was a dragon."), 0, 2}));
        QCOMPARE(first.lines.at(3), (DiffLine{Type::Context, QStringLiteral("The end."), 3, 3}));

        const DiffHunk &second = diff->hunks.at(1);
        QCOMPARE(second.lines.at(1), (DiffLine{Type::Added, QStringLiteral("new line"), 0, 11}));
        QCOMPARE(second.lines.at(2), (DiffLine{Type::Context, QStringLiteral("line eleven"), 11, 12}));
    }

    void nonAsciiCarriageReturnsAndNoNewlineMarker()
    {
        const QByteArray output = "diff --git a/notlar.txt b/notlar.txt\n"
                                  "--- a/notlar.txt\n"
                                  "+++ b/notlar.txt\n"
                                  "@@ -1 +1 @@\n"
                                  "-eski satır\r\n"
                                  "\\ No newline at end of file\n"
                                  "+yeni satır ğüşıöç\r\n"
                                  "\\ No newline at end of file\n";
        const auto diff = parseDiff(output);
        QVERIFY(diff.has_value());
        QCOMPARE(diff->hunks.size(), 1);
        QCOMPARE(diff->hunks.first().lines.size(), 2);
        QCOMPARE(diff->hunks.first().lines.at(0).text, QStringLiteral("eski satır"));
        QCOMPARE(diff->hunks.first().lines.at(1).text, QStringLiteral("yeni satır ğüşıöç"));
    }

    void emptyLineInsideHunkIsContext()
    {
        const QByteArray output = "--- a/x\n+++ b/x\n@@ -1,3 +1,3 @@\n a\n\n-b\n+c\n";
        const auto diff = parseDiff(output);
        QVERIFY(diff.has_value());
        QCOMPARE(diff->hunks.first().lines.at(1), (DiffLine{Type::Context, QString(), 2, 2}));
    }

    void binaryFiles()
    {
        const auto diff = parseDiff("diff --git a/cover.psd b/cover.psd\n"
                                    "index 1111111..2222222 100644\n"
                                    "Binary files a/cover.psd and b/cover.psd differ\n");
        QVERIFY(diff.has_value());
        QVERIFY(diff->binary);
        QVERIFY(diff->hunks.isEmpty());
    }

    void modeChangeOnly()
    {
        const auto diff = parseDiff("diff --git a/run.sh b/run.sh\nold mode 100644\nnew mode 100755\n");
        QVERIFY(diff.has_value());
        QVERIFY(diff->modeChanged);
        QVERIFY(diff->hunks.isEmpty());
    }

    void pureRename()
    {
        const auto diff = parseDiff("diff --git a/old name.txt b/new name.txt\nsimilarity index 100%\n"
                                    "rename from old name.txt\nrename to new name.txt\n");
        QVERIFY(diff.has_value());
        QVERIFY(diff->renamed);
        QVERIFY(diff->hunks.isEmpty());
    }

    void emptyOutputMeansNoDifferences()
    {
        const auto diff = parseDiff(QByteArray());
        QVERIFY(diff.has_value());
        QVERIFY(diff->hunks.isEmpty());
    }

    void garbageIsRejected()
    {
        QVERIFY(!parseDiff("fatal: bad revision 'HEAD'\n").has_value());
        QVERIFY(!parseDiff("--- a/x\n+++ b/x\n@@ nonsense @@\n").has_value());
    }

    void addedFileHunk()
    {
        const DiffHunk hunk = gitease::core::addedFileHunk(QStringLiteral("bir\r\niki\n\nüç\n"));
        QCOMPARE(hunk.lines.size(), 4);
        QCOMPARE(hunk.lines.at(0), (DiffLine{Type::Added, QStringLiteral("bir"), 0, 1}));
        QCOMPARE(hunk.lines.at(2), (DiffLine{Type::Added, QString(), 0, 3}));
        QCOMPARE(hunk.lines.at(3), (DiffLine{Type::Added, QStringLiteral("üç"), 0, 4}));
    }

    void binaryDetection()
    {
        QVERIFY(!looksBinary("plain text\nwith lines\n"));
        QVERIFY(!looksBinary(QStringLiteral("Türkçe metin").toUtf8()));
        QVERIFY(looksBinary(QByteArray("PNG\0\0header", 11)));
        QByteArray lateNul(9000, 'a');
        lateNul[8500] = '\0';
        QVERIFY(!looksBinary(lateNul)); // git only looks at the first 8000 bytes
    }

    void imageExtensions()
    {
        QVERIFY(isPreviewableImagePath(QStringLiteral("art/Logo.PNG")));
        QVERIFY(isPreviewableImagePath(QStringLiteral("çizim.jpeg")));
        // Photoshop files are pictures now: GitEase reads their flattened copy (ui/imageformats).
        QVERIFY(isPreviewableImagePath(QStringLiteral("cover.psd")));
        QVERIFY(isPreviewableImagePath(QStringLiteral("poster.PSB")));
        QVERIFY(!isPreviewableImagePath(QStringLiteral("scene.blend")));
        QVERIFY(!isPreviewableImagePath(QStringLiteral("notes.txt")));
    }

    void videoAndModelExtensions()
    {
        QVERIFY(isVideoPath(QStringLiteral("clips/Intro.MP4")));
        QVERIFY(isVideoPath(QStringLiteral("trailer.webm")));
        QVERIFY(!isVideoPath(QStringLiteral("song.mp3")));
        QVERIFY(isModelPath(QStringLiteral("props/chair.fbx")));
        QVERIFY(isModelPath(QStringLiteral("level.GLB")));
        QVERIFY(isModelPath(QStringLiteral("print.stl")));
        // Only what the importer shipped with Qt Quick 3D can open.
        QVERIFY(!isModelPath(QStringLiteral("scene.blend")));
        QVERIFY(!isModelPath(QStringLiteral("cover.psd")));
    }
};

QTEST_GUILESS_MAIN(TestDiffParser)
#include "tst_diffparser.moc"
