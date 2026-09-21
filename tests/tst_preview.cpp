#include "app/settings/AppSettings.h"
#include "core/model/FileDiff.h"
#include "core/resources/ResourcePaths.h"
#include "ui/theme/Theme.h"
#include "ui/widgets/DiffView.h"
#include "ui/widgets/ImageCompareView.h"

#include <QBuffer>
#include <QImage>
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

private:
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

QTEST_MAIN(TestPreview)
#include "tst_preview.moc"
