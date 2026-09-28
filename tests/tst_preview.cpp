#include "app/settings/AppSettings.h"
#include "core/model/FileDiff.h"
#include "core/resources/ResourcePaths.h"
#include "ui/theme/Theme.h"
#include "ui/widgets/DiffView.h"
#include "ui/widgets/ImageCompareView.h"

#include <QBuffer>
#include <QImage>
#include <QImageReader>
#include <QtEndian>
#include <QPainter>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QTextBrowser>
#include <QToolButton>

using namespace gitease;

// The Content Viewer: a Markdown file offered rendered rather than as a list of changed lines, and
// two pictures compared side by side, one sliding over the other, or one faded through the other
// (docs/07).
class TestPreview : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();

    void markdownIsOfferedRenderedAndRemembered();
    void picturesCompareThreeWays();
    void photoshopFlattenedCopyIsRead();
    void photoshopPackedAndCmyk();

private:
    // A minimal Photoshop document: header, empty sections, then one plane of `width` x `height`
    // samples per channel. With `packed`, every row is run-length packed the way Photoshop does it.
    static QByteArray psd(int width, int height, quint16 mode, const QList<QByteArray> &planes, bool packed);
    // A solid PNG of one colour, as the bytes a diff would carry.
    static QByteArray solidPng(const QColor &color, int size = 64);
    // What the widget draws, at its own size.
    static QImage painted(QWidget &widget);
};

void TestPreview::initTestCase()
{
    if (core::ResourcePaths::directory().isEmpty())
        QSKIP("no resources folder next to this build");
    QVERIFY(ui::Theme::instance().load(QStringLiteral("dark")));
}

QByteArray TestPreview::solidPng(const QColor &color, int size)
{
    QImage image(size, size, QImage::Format_RGB32);
    image.fill(color);
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    return bytes;
}

QImage TestPreview::painted(QWidget &widget)
{
    QImage canvas(widget.size(), QImage::Format_ARGB32_Premultiplied);
    canvas.fill(Qt::transparent);
    QPainter painter(&canvas);
    widget.render(&painter);
    return canvas;
}

void TestPreview::markdownIsOfferedRenderedAndRemembered()
{
    QTemporaryDir settingsDir;
    QVERIFY(settingsDir.isValid());
    QSettings store(settingsDir.filePath(QStringLiteral("settings.ini")), QSettings::IniFormat);
    app::AppSettings settings(store);

    ui::DiffView view(&settings);
    view.resize(600, 400);

    core::FileDiff diff;
    diff.kind = core::FileDiff::Kind::Text;
    diff.file.path = QStringLiteral("notes.md");
    diff.file.kind = core::ChangeKind::Modified;
    diff.afterData = "# Notes\n\nSomething **important**.\n";
    core::DiffHunk hunk;
    hunk.lines.append({core::DiffLine::Type::Added, QStringLiteral("# Notes"), 0, 1});
    diff.hunks.append(hunk);
    view.showDiff(diff);

    auto *rendered = view.findChild<QTextBrowser *>();
    QVERIFY(rendered);
    // Rendered by default: the heading is text on the page, not a line beginning with a hash.
    QVERIFY(rendered->isVisible() || rendered->toPlainText().contains(QStringLiteral("Notes")));
    QVERIFY(rendered->toPlainText().contains(QStringLiteral("important")));
    QVERIFY(!rendered->toPlainText().contains(QStringLiteral("**")));

    // The pair of buttons is there for a Markdown file...
    const QList<QToolButton *> buttons = view.findChildren<QToolButton *>();
    QToolButton *source = nullptr;
    for (QToolButton *button : buttons) {
        if (button->text() == QStringLiteral("Changes"))
            source = button;
    }
    QVERIFY(source);
    source->click();
    QVERIFY(!settings.showsRendered(QStringLiteral("md"), true));

    // ...and the choice is about the kind of file, so the next Markdown file opens the same way.
    ui::DiffView second(&settings);
    second.resize(600, 400);
    second.showDiff(diff);
    auto *secondRendered = second.findChild<QTextBrowser *>();
    QVERIFY(secondRendered);
    QVERIFY(!secondRendered->isVisibleTo(&second));

    // A file GitEase cannot render is not offered the choice at all.
    core::FileDiff plain = diff;
    plain.file.path = QStringLiteral("chapter-1.txt");
    plain.afterData.clear();
    view.showDiff(plain);
    for (QToolButton *button : buttons)
        QVERIFY(!button->isVisibleTo(&view));
}

void TestPreview::picturesCompareThreeWays()
{
    ui::ImageCompareView view;
    view.resize(640, 480);
    const QByteArray before = solidPng(QColor(255, 0, 0));
    const QByteArray after = solidPng(QColor(0, 0, 255));
    view.showImages(before, before.size(), after, after.size(), QStringLiteral("Before"), QStringLiteral("Now"));
    // Decoding happens off the UI thread; the view repaints when it lands.
    QTest::qWait(1500);

    QList<QToolButton *> buttons = view.findChildren<QToolButton *>();
    const auto buttonNamed = [&buttons](const QString &text) -> QToolButton * {
        for (QToolButton *button : buttons) {
            if (button->text() == text)
                return button;
        }
        return nullptr;
    };
    QToolButton *swipe = buttonNamed(QStringLiteral("Slide across"));
    QToolButton *onion = buttonNamed(QStringLiteral("Fade through"));
    QVERIFY(swipe);
    QVERIFY(onion);

    const QImage sideBySide = painted(view);
    swipe->click();
    const QImage sliding = painted(view);
    onion->click();
    const QImage faded = painted(view);

    // Side by side leaves a gap down the middle that the other two fill with picture.
    QVERIFY(sideBySide != sliding);
    QVERIFY(sliding != faded);

    // Fading through puts the new picture half-there over the old one, so the middle is neither
    // pure red nor pure blue.
    const QColor middle = faded.pixelColor(faded.width() / 2, faded.height() / 2 + 40);
    QVERIFY2(middle.red() > 40 && middle.blue() > 40,
             qPrintable(QStringLiteral("the faded middle was %1").arg(middle.name())));
}

QByteArray TestPreview::psd(int width, int height, quint16 mode, const QList<QByteArray> &planes, bool packed)
{
    QByteArray out("8BPS");
    const auto u16 = [&out](quint16 value) {
        char bytes[2];
        qToBigEndian(value, bytes);
        out.append(bytes, 2);
    };
    const auto u32 = [&out](quint32 value) {
        char bytes[4];
        qToBigEndian(value, bytes);
        out.append(bytes, 4);
    };
    u16(1);
    out.append(6, '\0');
    u16(quint16(planes.size()));
    u32(quint32(height));
    u32(quint32(width));
    u16(8);
    u16(mode);
    u32(0); // colour mode data
    u32(4); // image resources, which the reader must skip
    out.append("skip");
    u32(0); // layers
    u16(packed ? 1 : 0);
    if (!packed) {
        for (const QByteArray &plane : planes)
            out.append(plane);
        return out;
    }
    // Each row as one literal run: a count byte of width - 1, then the samples.
    for (qsizetype i = 0; i < planes.size() * height; ++i)
        u16(quint16(width + 1));
    for (const QByteArray &plane : planes) {
        for (int y = 0; y < height; ++y) {
            out.append(char(width - 1));
            out.append(plane.mid(y * width, width));
        }
    }
    return out;
}

void TestPreview::photoshopFlattenedCopyIsRead()
{
    // 2 x 1 pixels, red and half-transparent blue: three colour planes and the transparency.
    const QByteArray bytes = psd(2, 1, 3,
                                 {QByteArray("\xff\x00", 2), QByteArray("\x00\x00", 2), QByteArray("\x00\xff", 2),
                                  QByteArray("\xff\x80", 2)},
                                 false);
    // Through Qt's own picture loading, which is what the viewer and the thumbnails use.
    const QImage image = QImage::fromData(bytes, "psd");
    QCOMPARE(image.size(), QSize(2, 1));
    QCOMPARE(image.pixelColor(0, 0), QColor(255, 0, 0));
    QCOMPARE(image.pixelColor(1, 0), QColor(0, 0, 255, 128));
    // Without being told the format: recognised by its first bytes.
    QCOMPARE(QImage::fromData(bytes).size(), QSize(2, 1));

    // The size is known before decoding, which thumbnails depend on.
    QBuffer buffer;
    buffer.setData(bytes);
    buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer, "psd");
    QCOMPARE(reader.size(), QSize(2, 1));

    // Something that only starts like one is refused rather than drawn as noise.
    QVERIFY(QImage::fromData(bytes.left(40), "psd").isNull());
    QVERIFY(QImage::fromData(QByteArray("8BPS\0\1old", 9), "psd").isNull());
}

void TestPreview::photoshopPackedAndCmyk()
{
    // Run-length packed grey, the way Photoshop saves nearly every file.
    const QImage grey = QImage::fromData(psd(3, 2, 1, {QByteArray("\x00\x80\xff\x10\x20\x30", 6)}, true), "psd");
    QCOMPARE(grey.size(), QSize(3, 2));
    QCOMPARE(grey.pixelColor(1, 0), QColor(128, 128, 128));
    QCOMPARE(grey.pixelColor(2, 1), QColor(48, 48, 48));

    // CMYK stores ink inverted: 255 everywhere is white paper, and 0 in K is black.
    const QImage cmyk = QImage::fromData(psd(2, 1, 4,
                                             {QByteArray("\xff\xff", 2), QByteArray("\xff\xff", 2),
                                              QByteArray("\xff\xff", 2), QByteArray("\xff\x00", 2)},
                                             false),
                                         "psd");
    QCOMPARE(cmyk.pixelColor(0, 0), QColor(255, 255, 255));
    QCOMPARE(cmyk.pixelColor(1, 0), QColor(0, 0, 0));
}

QTEST_MAIN(TestPreview)
#include "tst_preview.moc"
