#include "core/i18n/Localization.h"
#include "core/preview/EmbeddedPreview.h"
#include "core/preview/FileKinds.h"
#include "core/resources/ResourcePaths.h"

#include <QBuffer>
#include <QLocale>
#include <QtEndian>
#include <QSet>
#include <QTest>

using namespace gitease;

/// The Inspector's pure decisions (docs/ui/06): which viewer a file gets and what its kind is called.
class TestInspector : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void endingsIgnoreCaseAndDotfiles();
    void categoriesFollowTheEnding();
    void folderGridTakesTheBiggestPictures();
    void kindNamesPreferTheirOwnName();
    void viewerForEachKindOfFile();
    void deletedFilesKeepTheirContentWhenItIsWorthSeeing();
    void copiesAreNamedAfterTheirDay();
    void photoshopThumbnailIsReadFromItsResource();
    void blenderPreviewIsReadFromItsBlock();
    void unrealThumbnailIsReadFromItsHeader();
    void unrealAssetKindIsReadFromItsHeader();
};

namespace {

/// `value` as `size` big-endian bytes.
QByteArray big(quint32 value, int size)
{
    QByteArray bytes(size, '\0');
    for (int i = size - 1; i >= 0; --i, value >>= 8)
        bytes[i] = char(value & 0xff);
    return bytes;
}

/// `value` as four bytes in the given order.
QByteArray word(qint32 value, bool little)
{
    QByteArray bytes(4, '\0');
    if (little)
        qToLittleEndian<qint32>(value, bytes.data());
    else
        qToBigEndian<qint32>(value, bytes.data());
    return bytes;
}

/// One .blend block: code, length, an old pointer of `pointerSize` bytes, SDNA index and count.
QByteArray blendBlock(const QByteArray &code, const QByteArray &data, int pointerSize, bool little)
{
    return code + word(qint32(data.size()), little) + QByteArray(pointerSize, '\x7') + word(0, little) + word(1, little) + data;
}

} // namespace

void TestInspector::initTestCase()
{
    if (core::ResourcePaths::directory().isEmpty())
        QSKIP("no resources folder next to this build");
    QVERIFY(core::Localization::instance().load(QStringLiteral("en")));
}

void TestInspector::endingsIgnoreCaseAndDotfiles()
{
    QCOMPARE(core::fileEnding(QStringLiteral("Art/Cover.PSD")), QStringLiteral("psd"));
    QCOMPARE(core::fileEnding(QStringLiteral("a.b/c")), QString());
    QCOMPARE(core::fileEnding(QStringLiteral(".gitattributes")), QString());
    QCOMPARE(core::fileEnding(QStringLiteral("Karakterler/ağaç.tar.gz")), QStringLiteral("gz"));
    QCOMPARE(core::fileEnding(QStringLiteral("Makefile")), QString());
}

void TestInspector::categoriesFollowTheEnding()
{
    QCOMPARE(core::categoryFor(QStringLiteral("cover.psd")), core::FileCategory::Picture);
    QCOMPARE(core::categoryFor(QStringLiteral("belly.FBX")), core::FileCategory::Model);
    QCOMPARE(core::categoryFor(QStringLiteral("intro.mov")), core::FileCategory::Video);
    QCOMPARE(core::categoryFor(QStringLiteral("theme.wav")), core::FileCategory::Audio);
    QCOMPARE(core::categoryFor(QStringLiteral("notes.md")), core::FileCategory::Text);
    QCOMPARE(core::categoryFor(QStringLiteral("tool.py")), core::FileCategory::Code);
    QCOMPARE(core::categoryFor(QStringLiteral("assets.zip")), core::FileCategory::Archive);
    QCOMPARE(core::categoryFor(QStringLiteral("save.dat")), core::FileCategory::Other);
}

void TestInspector::kindNamesPreferTheirOwnName()
{
    QCOMPARE(core::kindName(QStringLiteral("cover.psd")), QStringLiteral("Photoshop document"));
    QCOMPARE(core::kindName(QStringLiteral("belly.fbx")), QStringLiteral("FBX 3D model"));
    QCOMPARE(core::kindName(QStringLiteral("cover.png")), QStringLiteral("PNG picture"));
    QCOMPARE(core::kindName(QStringLiteral("save.dat")), QStringLiteral("DAT file"));
    QCOMPARE(core::kindName(QStringLiteral("Makefile")), QStringLiteral("File"));
}

void TestInspector::viewerForEachKindOfFile()
{
    using Kind = core::FileDiff::Kind;
    using core::ViewerKind;
    core::FileDiff diff;
    diff.file.path = QStringLiteral("notes.md");
    diff.kind = Kind::Text;
    diff.hunks = {core::DiffHunk{}};
    diff.afterData = "# Notes";
    QCOMPARE(core::viewerFor(diff, true), ViewerKind::Markdown);
    QCOMPARE(core::viewerFor(diff, false), ViewerKind::TextDiff);
    diff.file.path = QStringLiteral("notes.txt");
    QCOMPARE(core::viewerFor(diff, true), ViewerKind::TextDiff);
    diff.hunks.clear();
    QCOMPARE(core::viewerFor(diff, false), ViewerKind::Message);

    const QList<std::pair<Kind, ViewerKind>> byKind{
        {Kind::Image, ViewerKind::ImageCompare}, {Kind::Video, ViewerKind::Video},
        {Kind::Model, ViewerKind::Model3D},      {Kind::Binary, ViewerKind::Binary},
        {Kind::Audio, ViewerKind::Audio},        {Kind::Midi, ViewerKind::Midi},
        {Kind::TooLarge, ViewerKind::TooBig},    {Kind::LineEndingsOnly, ViewerKind::Message},
        {Kind::PermissionsOnly, ViewerKind::Message}, {Kind::RenameOnly, ViewerKind::Message},
        {Kind::Conflicted, ViewerKind::Message}, {Kind::NoChanges, ViewerKind::Message},
    };
    for (const auto &[kind, viewer] : byKind) {
        core::FileDiff one;
        one.kind = kind;
        one.beforeSize = 10;
        one.afterSize = 12;
        QCOMPARE(core::viewerFor(one, true), viewer);
    }
}

void TestInspector::deletedFilesKeepTheirContentWhenItIsWorthSeeing()
{
    using Kind = core::FileDiff::Kind;
    core::FileDiff gone;
    gone.file.kind = core::ChangeKind::Deleted;
    gone.beforeSize = 100;
    for (const Kind kind : {Kind::Binary, Kind::TooLarge, Kind::Video, Kind::Model}) {
        gone.kind = kind;
        QCOMPARE(core::viewerFor(gone, true), core::ViewerKind::Missing);
    }
    gone.kind = Kind::Image;
    QCOMPARE(core::viewerFor(gone, true), core::ViewerKind::ImageCompare);
    gone.kind = Kind::Text;
    gone.hunks = {core::DiffHunk{}};
    QCOMPARE(core::viewerFor(gone, true), core::ViewerKind::TextDiff);
}

void TestInspector::copiesAreNamedAfterTheirDay()
{
    QLocale::setDefault(QLocale::c());
    const QDate day(QDate::currentDate().year(), 9, 3);
    QSet<QString> taken;
    const auto isTaken = [&taken](const QString &path) { return taken.contains(path); };

    QCOMPARE(core::copyNameFor(QStringLiteral("Karakterler/göbek.blend"), day, isTaken),
             QStringLiteral("Karakterler/göbek (from 3 Sep).blend"));
    taken.insert(QStringLiteral("Karakterler/göbek (from 3 Sep).blend"));
    QCOMPARE(core::copyNameFor(QStringLiteral("Karakterler/göbek.blend"), day, isTaken),
             QStringLiteral("Karakterler/göbek (from 3 Sep 2).blend"));

    QCOMPARE(core::copyNameFor(QStringLiteral(".gitattributes"), day, isTaken), QStringLiteral(".gitattributes (from 3 Sep)"));
    QCOMPARE(core::copyNameFor(QStringLiteral("assets.tar.gz"), day, isTaken), QStringLiteral("assets (from 3 Sep).tar.gz"));
    QCOMPARE(core::copyNameFor(QStringLiteral("art/v1.2 final.psd"), day, isTaken), QStringLiteral("art/v1.2 final (from 3 Sep).psd"));
    QCOMPARE(core::copyNameFor(QStringLiteral("README"), day, isTaken), QStringLiteral("README (from 3 Sep)"));
    QCOMPARE(core::copyNameFor(QStringLiteral("cover.psd"), QDate(2020, 9, 3), isTaken), QStringLiteral("cover (from 3 Sep 2020).psd"));
    QLocale::setDefault(QLocale::system());
}

void TestInspector::photoshopThumbnailIsReadFromItsResource()
{
    QByteArray psd = "8BPS" + big(1, 2) + QByteArray(6, '\0') + big(3, 2) + big(64, 4) + big(64, 4) + big(8, 2) + big(3, 2);
    psd += big(0, 4);
    QByteArray resources;
    resources += "8BIM" + big(1005, 2) + big(0, 1) + QByteArray(1, '\0') + big(4, 4) + QByteArray(4, 'x');
    const QByteArray jpeg = "JPEG!";
    resources += "8BIM" + big(1036, 2) + big(2, 1) + "ab" + QByteArray(1, '\0') + big(28 + jpeg.size(), 4)
                 + QByteArray(28, '\0') + jpeg + QByteArray(1, '\0');
    psd += big(quint32(resources.size()), 4) + resources + QByteArray(100, '\0');
    QBuffer file(&psd);
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(core::psdThumbnail(file).value_or(QByteArray()), jpeg);

    QByteArray none = psd;
    none.replace(none.indexOf(big(1036, 2)), 2, big(1050, 2));
    QBuffer without(&none);
    QVERIFY(without.open(QIODevice::ReadOnly));
    QVERIFY(!core::psdThumbnail(without));

    QByteArray broken = psd.left(40);
    QBuffer cut(&broken);
    QVERIFY(cut.open(QIODevice::ReadOnly));
    QVERIFY(!core::psdThumbnail(cut));
}

void TestInspector::blenderPreviewIsReadFromItsBlock()
{
    for (const bool little : {true, false}) {
        const int pointerSize = little ? 8 : 4;
        QByteArray blend = QByteArray("BLENDER") + (pointerSize == 8 ? '-' : '_') + (little ? 'v' : 'V') + "402";
        blend += blendBlock("REND", QByteArray(8, 'r'), pointerSize, little);
        QByteArray pixels;
        for (int i = 0; i < 16; ++i)
            pixels += char(i);
        blend += blendBlock("TEST", word(2, little) + word(2, little) + pixels, pointerSize, little);
        blend += blendBlock("ENDB", {}, pointerSize, little);
        QBuffer file(&blend);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const std::optional<core::RawPicture> picture = core::blendThumbnail(file);
        QVERIFY(picture);
        QCOMPARE(picture->width, 2);
        QCOMPARE(picture->height, 2);
        QCOMPARE(picture->rgba, pixels);
    }

    QByteArray compressed = QByteArray::fromHex("28b52ffd") + QByteArray(64, '\0');
    QBuffer zstd(&compressed);
    QVERIFY(zstd.open(QIODevice::ReadOnly));
    QVERIFY(!core::blendThumbnail(zstd));

    QByteArray noPreview = QByteArray("BLENDER-v402") + blendBlock("ENDB", {}, 8, true);
    QBuffer empty(&noPreview);
    QVERIFY(empty.open(QIODevice::ReadOnly));
    QVERIFY(!core::blendThumbnail(empty));
}

void TestInspector::unrealThumbnailIsReadFromItsHeader()
{
    const auto little = [](qint32 value) {
        QByteArray bytes(4, '\0');
        qToLittleEndian(value, bytes.data());
        return bytes;
    };
    const QByteArray jpeg = QByteArray("\xff\xd8\xff\xe0", 4) + "picture";
    QByteArray package = little(qint32(0x9E2A83C1)) + QByteArray(40, '\0');
    package += little(0) + little(0) + little(5) + QByteArray("\xff\xd8\xff", 3) + "xy";
    package += little(256) + little(-256) + little(qint32(jpeg.size())) + jpeg + QByteArray(64, '\0');
    QBuffer file(&package);
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(core::unrealThumbnail(file).value_or(QByteArray()), jpeg);

    QByteArray notPackage = package;
    notPackage[0] = 'X';
    QBuffer other(&notPackage);
    QVERIFY(other.open(QIODevice::ReadOnly));
    QVERIFY(!core::unrealThumbnail(other));

    QByteArray cut = package.left(package.indexOf("picture"));
    QBuffer shortFile(&cut);
    QVERIFY(shortFile.open(QIODevice::ReadOnly));
    QVERIFY(!core::unrealThumbnail(shortFile));
}

void TestInspector::unrealAssetKindIsReadFromItsHeader()
{
    const auto named = [](const QByteArray &text) {
        QByteArray bytes(4, '\0');
        qToLittleEndian(qint32(text.size() + 1), bytes.data());
        return bytes + text + '\0';
    };
    QByteArray package(4, '\0');
    qToLittleEndian(quint32(0x9E2A83C1), package.data());
    package += QByteArray(300 * 1024, 'x') + "/Script/Engine.Nope" + named("/Script/Engine.World")
               + named("/Script/Engine.Blueprint") + QByteArray(64, '\0');
    QBuffer file(&package);
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(core::unrealAssetClass(file).value_or(QString()), QStringLiteral("World"));

    QByteArray none(4, '\0');
    qToLittleEndian(quint32(0x9E2A83C1), none.data());
    none += QByteArray(1000, 'y');
    QBuffer empty(&none);
    QVERIFY(empty.open(QIODevice::ReadOnly));
    QVERIFY(!core::unrealAssetClass(empty));

    QCOMPARE(core::unrealKindOf(QStringLiteral("World")), QStringLiteral("level"));
    QCOMPARE(core::unrealKindOf(QStringLiteral("MaterialInstanceConstant")), QStringLiteral("material"));
    QCOMPARE(core::unrealKindOf(QStringLiteral("SoundAttenuation")), QStringLiteral("sound"));
    QCOMPARE(core::unrealKindOf(QStringLiteral("FMODBank")), QStringLiteral("other"));
    QVERIFY(core::mayHaveThumbnail(QStringLiteral("Content/Maps/Level.UMAP")));
    QVERIFY(!core::mayHaveThumbnail(QStringLiteral("notes.txt")));
}

void TestInspector::folderGridTakesTheBiggestPictures()
{
    const QList<std::pair<QString, qint64>> files{
        {QStringLiteral("notes.txt"), 9000}, {QStringLiteral("a.png"), 10}, {QStringLiteral("b.psd"), 500},
        {QStringLiteral("c.fbx"), 300},      {QStringLiteral("d.mp4"), 300}, {QStringLiteral("e.jpg"), 1}};
    QCOMPARE(core::largestWithThumbnails(files, 3),
             (QStringList{QStringLiteral("b.psd"), QStringLiteral("c.fbx"), QStringLiteral("d.mp4")}));
    QCOMPARE(core::largestWithThumbnails(files, 20).size(), 5);
    QVERIFY(core::largestWithThumbnails(files, 0).isEmpty());
}

QTEST_MAIN(TestInspector)
#include "tst_inspector.moc"
