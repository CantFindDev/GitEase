#include "core/resources/ResourcePaths.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Theme.h"

#include <QDir>
#include <QFile>
#include <QImage>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <memory>

using namespace gitease::ui;
namespace ResourcePaths = gitease::core::ResourcePaths;

// The icon registry: logical names read from icons.json, SVGs painted in whatever colour the theme
// says, a missing name being obvious rather than invisible, and the shipped set really being there.
class TestIcons : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void cleanup();

    void readsNamesAndDescriptions();
    void paintsInTheColourItIsAsked();
    void missingNameIsLoudAndReported();
    void brokenRegistryKeepsTheLastGoodOne();
    void shippedIconsAllHaveTheirFile();
    void hotReloadPicksUpAnEdit();

private:
    void writeIcon(const QString &name, const QByteArray &svg);
    void writeRegistry(const QByteArray &contents);
    Icons &icons() { return *m_icons; }

    QTemporaryDir m_dir;
    std::unique_ptr<Icons> m_icons;
};

void TestIcons::init()
{
    QVERIFY(m_dir.isValid());
    QDir folder(QDir(m_dir.path()).filePath(QStringLiteral("icons")));
    if (folder.exists())
        QVERIFY(folder.removeRecursively());
    QVERIFY(QDir(m_dir.path()).mkpath(QStringLiteral("icons")));
    ResourcePaths::setOverride(m_dir.path());
    m_icons = std::make_unique<Icons>();
}

void TestIcons::cleanup()
{
    m_icons.reset();
    ResourcePaths::setOverride({});
}

void TestIcons::writeIcon(const QString &name, const QByteArray &svg)
{
    QFile file(QDir(m_dir.path()).filePath(QStringLiteral("icons/") + name));
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(svg);
}

void TestIcons::writeRegistry(const QByteArray &contents)
{
    QFile file(QDir(m_dir.path()).filePath(QStringLiteral("icons/icons.json")));
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(contents);
}

void TestIcons::readsNamesAndDescriptions()
{
    writeIcon(QStringLiteral("tick.svg"),
              "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 24 24\">"
              "<rect x=\"0\" y=\"0\" width=\"24\" height=\"24\" fill=\"currentColor\"/></svg>");
    writeRegistry("{\"icons\":{\"tick\":{\"file\":\"tick.svg\",\"what\":\"a finished step\"}}}");
    QVERIFY(icons().load());

    QCOMPARE(icons().names(), QStringList{QStringLiteral("tick")});
    QCOMPARE(icons().description(QStringLiteral("tick")), QStringLiteral("a finished step"));
    QVERIFY(!icons().icon(QStringLiteral("tick")).isNull());
    QVERIFY(icons().missingNames().isEmpty());
}

void TestIcons::paintsInTheColourItIsAsked()
{
    writeIcon(QStringLiteral("block.svg"),
              "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 24 24\">"
              "<rect x=\"0\" y=\"0\" width=\"24\" height=\"24\" fill=\"currentColor\"/></svg>");
    writeRegistry("{\"icons\":{\"block\":{\"file\":\"block.svg\",\"what\":\"a square\"}}}");
    QVERIFY(icons().load());

    // One file serves both themes: the colour is decided when it is drawn, not when it is written.
    const QImage red = icons().pixmap(QStringLiteral("block"), 16, QColor(0xff, 0x00, 0x00)).toImage();
    QCOMPARE(QColor(red.pixel(8, 8)).red(), 0xff);
    QCOMPARE(QColor(red.pixel(8, 8)).blue(), 0x00);

    const QImage blue = icons().pixmap(QStringLiteral("block"), 16, QColor(0x00, 0x00, 0xff)).toImage();
    QCOMPARE(QColor(blue.pixel(8, 8)).blue(), 0xff);
    QCOMPARE(QColor(blue.pixel(8, 8)).red(), 0x00);
}

void TestIcons::missingNameIsLoudAndReported()
{
    writeIcon(QStringLiteral("only.svg"),
              "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 24 24\"></svg>");
    writeRegistry("{\"icons\":{\"only\":{\"file\":\"only.svg\",\"what\":\"the only one\"}}}");
    QVERIFY(icons().load());

    // Magenta, exactly like a missing colour: a name that is a typo has to look wrong on screen.
    const QImage painted = icons().pixmap(QStringLiteral("nothere"), 16).toImage();
    QCOMPARE(QColor(painted.pixel(8, 8)), QColor(0xff, 0x00, 0xff));
    icons().pixmap(QStringLiteral("nothere"), 16); // asking twice records it once
    QCOMPARE(icons().missingNames(), QStringList{QStringLiteral("nothere")});
    icons().clearMissingNames();
    QVERIFY(icons().missingNames().isEmpty());
}

void TestIcons::brokenRegistryKeepsTheLastGoodOne()
{
    writeIcon(QStringLiteral("good.svg"),
              "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 24 24\"></svg>");
    writeRegistry("{\"icons\":{\"good\":{\"file\":\"good.svg\",\"what\":\"fine\"}}}");
    QVERIFY(icons().load());

    writeRegistry("{ this is not json");
    QVERIFY(!icons().load());
    QVERIFY(!icons().lastError().isEmpty());
    // icons.json is hand-edited, so a stray comma must not leave the window without pictures.
    QCOMPARE(icons().names(), QStringList{QStringLiteral("good")});
}

void TestIcons::shippedIconsAllHaveTheirFile()
{
    // The real resources/icons, so a name in the registry can never point at nothing.
    ResourcePaths::setOverride({});
    if (ResourcePaths::directory().isEmpty())
        QSKIP("no resources folder next to this build");

    Icons shipped;
    QVERIFY2(shipped.load(), qPrintable(shipped.lastError()));
    const QStringList names = shipped.names();
    QVERIFY(names.size() > 20);

    const QDir folder(ResourcePaths::file(QStringLiteral("icons")));
    for (const QString &name : names) {
        QVERIFY2(!shipped.description(name).isEmpty(),
                 qPrintable(QStringLiteral("%1 says nothing about what it is for").arg(name)));
        shipped.pixmap(name, 16);
        QVERIFY2(folder.exists(name + QStringLiteral(".svg")) || !shipped.missingNames().contains(name),
                 qPrintable(QStringLiteral("%1 has no file").arg(name)));
    }
    QVERIFY2(shipped.missingNames().isEmpty(),
             qPrintable(shipped.missingNames().join(QStringLiteral(", "))));

    // The names the widgets ask for by hand, so renaming one in icons.json cannot go unnoticed.
    for (const QString &needed : {QStringLiteral("changed-files"), QStringLiteral("history"),
                                  QStringLiteral("versions"), QStringLiteral("put-aside"),
                                  QStringLiteral("help"), QStringLiteral("sync"),
                                  QStringLiteral("publish"), QStringLiteral("get"),
                                  QStringLiteral("up-to-date"), QStringLiteral("new-version"),
                                  QStringLiteral("bring-in"), QStringLiteral("folder"),
                                  QStringLiteral("folder-open"), QStringLiteral("info"),
                                  QStringLiteral("warning"), QStringLiteral("error"),
                                  QStringLiteral("blocked")}) {
        QVERIFY2(names.contains(needed), qPrintable(needed));
    }
}

void TestIcons::hotReloadPicksUpAnEdit()
{
    writeIcon(QStringLiteral("one.svg"),
              "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 24 24\"></svg>");
    writeRegistry("{\"icons\":{\"one\":{\"file\":\"one.svg\",\"what\":\"the first\"}}}");
    QVERIFY(icons().load());

    icons().setHotReload(true);
    QVERIFY(icons().hotReload());
    QSignalSpy spy(&icons(), &Icons::changed);
    writeIcon(QStringLiteral("two.svg"),
              "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 24 24\"></svg>");
    writeRegistry("{\"icons\":{\"one\":{\"file\":\"one.svg\",\"what\":\"the first\"},"
                  "\"two\":{\"file\":\"two.svg\",\"what\":\"the second\"}}}");
    QVERIFY2(spy.wait(5000), "the file watcher did not report the edit");
    // The SVG and the registry are two files, so the reload that sees both can be the second one.
    QTRY_VERIFY_WITH_TIMEOUT(icons().names().contains(QStringLiteral("two")), 5000);

    icons().setHotReload(false);
    QVERIFY(!icons().hotReload());
}

QTEST_MAIN(TestIcons)
#include "tst_icons.moc"
