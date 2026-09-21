#include "core/resources/ResourcePaths.h"
#include "ui/theme/Theme.h"

#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <memory>

using namespace gitease::ui;
namespace ResourcePaths = gitease::core::ResourcePaths;

// The theme loader: dotted tokens, translucent fills, version lane colours, a missing token being
// obvious rather than black, and the two shipped themes actually carrying what the widgets ask for.
class TestTheme : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void cleanup();

    void findsNestedTokens();
    void appliesAlphaToAColour();
    void spaceAndRadiusHaveFallbacks();
    void fontsComeFromTheTypeScale();
    void systemFontScaleEnlargesEverySize();
    void schemaRefusesAThemeMissingAToken();
    void versionColoursWrapRound();
    void missingTokenIsLoudAndReported();
    void brokenFileKeepsTheLastGoodTheme();
    void shippedThemesCarryEveryTokenTheWidgetsAsk();
    void hotReloadPicksUpAnEdit();

private:
    void writeTheme(const QString &name, const QByteArray &contents);
    Theme &theme() { return *m_theme; }

    QTemporaryDir m_dir;
    std::unique_ptr<Theme> m_theme;
};

void TestTheme::init()
{
    QVERIFY(m_dir.isValid());
    QDir themes(QDir(m_dir.path()).filePath(QStringLiteral("themes")));
    if (themes.exists())
        QVERIFY(themes.removeRecursively());
    QVERIFY(QDir(m_dir.path()).mkpath(QStringLiteral("themes")));
    ResourcePaths::setOverride(m_dir.path());
    m_theme = std::make_unique<Theme>();
}

void TestTheme::cleanup()
{
    m_theme.reset();
    ResourcePaths::setOverride({});
}

void TestTheme::writeTheme(const QString &name, const QByteArray &contents)
{
    QFile file(QDir(m_dir.path()).filePath(QStringLiteral("themes/") + name + QStringLiteral(".json")));
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write(contents), qint64(contents.size()));
    file.close();
}

void TestTheme::findsNestedTokens()
{
    writeTheme(QStringLiteral("dark"),
               "{\"color\":{\"state\":{\"modified\":\"#d08a10\"}},\"space\":{\"md\":12}}");
    QVERIFY(theme().load(QStringLiteral("dark")));
    QCOMPARE(theme().name(), QStringLiteral("dark"));
    QCOMPARE(theme().color(QStringLiteral("color.state.modified")), QColor(0xd0, 0x8a, 0x10));
    QCOMPARE(theme().space(QStringLiteral("md")), 12);
}

void TestTheme::appliesAlphaToAColour()
{
    writeTheme(QStringLiteral("dark"),
               "{\"color\":{\"notice\":{\"warning\":\"#d08a10\"}},\"alpha\":{\"noticeFill\":0.18}}");
    QVERIFY(theme().load(QStringLiteral("dark")));
    const QColor fill = theme().colorWithAlpha(QStringLiteral("color.notice.warning"),
                                               QStringLiteral("alpha.noticeFill"));
    QCOMPARE(fill.red(), 0xd0);
    QCOMPARE(fill.alpha(), 46); // 0.18 of 255, rounded
}

void TestTheme::spaceAndRadiusHaveFallbacks()
{
    writeTheme(QStringLiteral("dark"), "{\"space\":{\"md\":12}}");
    QVERIFY(theme().load(QStringLiteral("dark")));
    QCOMPARE(theme().space(QStringLiteral("md")), 12);
    // A size the file forgot still draws something sensible rather than collapsing to zero.
    QCOMPARE(theme().space(QStringLiteral("nothere")), 8);
    QCOMPARE(theme().radius(QStringLiteral("nothere")), 8);
}

void TestTheme::fontsComeFromTheTypeScale()
{
    writeTheme(QStringLiteral("dark"),
               "{\"type\":{\"family\":[\"Inter\",\"Segoe UI\"],\"mono\":[\"JetBrains Mono\"],"
               "\"size\":{\"md\":10,\"hero\":17}}}");
    QVERIFY(theme().load(QStringLiteral("dark")));

    const QFont body = theme().font(QStringLiteral("md"));
    QCOMPARE(body.families().first(), QStringLiteral("Inter"));
    QCOMPARE(body.pointSizeF(), 10.0);
    QCOMPARE(theme().font(QStringLiteral("hero")).pointSizeF(), 17.0);

    // Anything that has to line up in columns asks for the same scale in the fixed-width family.
    const QFont mono = theme().monoFont(QStringLiteral("md"));
    QCOMPARE(mono.families().first(), QStringLiteral("JetBrains Mono"));
    QCOMPARE(mono.pointSizeF(), 10.0);

    // A size the file forgot is reported rather than drawn at zero points.
    theme().clearMissingTokens();
    theme().font(QStringLiteral("nothere"));
    QCOMPARE(theme().missingTokens(), QStringList{QStringLiteral("type.size.nothere")});
}

void TestTheme::systemFontScaleEnlargesEverySize()
{
    writeTheme(QStringLiteral("dark"), "{\"type\":{\"size\":{\"md\":10}}}");
    QVERIFY(theme().load(QStringLiteral("dark")));
    // Someone who asked their computer for bigger text gets the whole scale bigger, not one label.
    theme().setSystemFontScale(1.5);
    QCOMPARE(theme().font(QStringLiteral("md")).pointSizeF(), 15.0);
    theme().setSystemFontScale(0.0); // nonsense is ignored rather than collapsing the window
    QCOMPARE(theme().systemFontScale(), 1.0);
}

void TestTheme::schemaRefusesAThemeMissingAToken()
{
    QFile schema(m_dir.filePath(QStringLiteral("themes/_schema.json")));
    QVERIFY(schema.open(QIODevice::WriteOnly));
    schema.write("{\"tokens\":{\"color.text.primary\":\"color\",\"space.md\":\"number\"}}");
    schema.close();

    writeTheme(QStringLiteral("dark"),
               "{\"color\":{\"text\":{\"primary\":\"#e6e6e6\"}},\"space\":{\"md\":12}}");
    QVERIFY(theme().load(QStringLiteral("dark")));

    // A typo names itself instead of painting one panel magenta somewhere nobody looks.
    writeTheme(QStringLiteral("light"), "{\"color\":{\"text\":{\"primary\":\"#111111\"}}}");
    QVERIFY(!theme().load(QStringLiteral("light")));
    QVERIFY2(theme().lastError().contains(QStringLiteral("space.md")), qPrintable(theme().lastError()));
    QCOMPARE(theme().name(), QStringLiteral("dark"));

    // The right token, the wrong kind of value, is just as much of a mistake.
    writeTheme(QStringLiteral("light"),
               "{\"color\":{\"text\":{\"primary\":\"#111111\"}},\"space\":{\"md\":\"twelve\"}}");
    QVERIFY(!theme().load(QStringLiteral("light")));
    QVERIFY2(theme().lastError().contains(QStringLiteral("space.md")), qPrintable(theme().lastError()));
}

void TestTheme::versionColoursWrapRound()
{
    writeTheme(QStringLiteral("dark"), "{\"color\":{\"version\":[\"#3d7ad6\",\"#2e9e5b\"]}}");
    QVERIFY(theme().load(QStringLiteral("dark")));
    QCOMPARE(theme().versionColorCount(), 2);
    QCOMPARE(theme().versionColor(0), QColor(0x3d, 0x7a, 0xd6));
    QCOMPARE(theme().versionColor(1), QColor(0x2e, 0x9e, 0x5b));
    // More versions than colours must still paint, not index past the end.
    QCOMPARE(theme().versionColor(2), QColor(0x3d, 0x7a, 0xd6));
    QCOMPARE(theme().versionColor(-1), QColor(0x2e, 0x9e, 0x5b));
}

void TestTheme::missingTokenIsLoudAndReported()
{
    writeTheme(QStringLiteral("dark"), "{\"color\":{\"text\":{\"primary\":\"#e6e6e6\"}}}");
    QVERIFY(theme().load(QStringLiteral("dark")));
    // Magenta, not black: a token nobody defined has to look wrong on screen.
    QCOMPARE(theme().color(QStringLiteral("color.nothere")), QColor(0xff, 0x00, 0xff));
    theme().color(QStringLiteral("color.nothere")); // asking twice records it once
    QCOMPARE(theme().missingTokens(), QStringList{QStringLiteral("color.nothere")});
    theme().clearMissingTokens();
    QVERIFY(theme().missingTokens().isEmpty());
}

void TestTheme::brokenFileKeepsTheLastGoodTheme()
{
    writeTheme(QStringLiteral("dark"), "{\"color\":{\"text\":{\"primary\":\"#e6e6e6\"}}}");
    QVERIFY(theme().load(QStringLiteral("dark")));
    writeTheme(QStringLiteral("light"), "{ this is not json");
    QVERIFY(!theme().load(QStringLiteral("light")));
    // Themes are hand-edited, so a stray comma must not leave the window unpainted.
    QCOMPARE(theme().color(QStringLiteral("color.text.primary")), QColor(0xe6, 0xe6, 0xe6));
    QCOMPARE(theme().name(), QStringLiteral("dark"));
}

void TestTheme::shippedThemesCarryEveryTokenTheWidgetsAsk()
{
    // The real resources/themes/*.json, so a token a widget needs cannot go missing unnoticed.
    ResourcePaths::setOverride({});
    if (ResourcePaths::directory().isEmpty())
        QSKIP("no resources folder next to this build");

    const QStringList needed{
        QStringLiteral("color.text.primary"), QStringLiteral("color.text.muted"),
        QStringLiteral("color.state.added"), QStringLiteral("color.state.modified"),
        QStringLiteral("color.state.deleted"), QStringLiteral("color.state.renamed"),
        QStringLiteral("color.state.conflict"), QStringLiteral("color.state.other"),
        QStringLiteral("color.keptWork"), QStringLiteral("color.problem"),
        QStringLiteral("color.attention"), QStringLiteral("color.onAttention"),
        QStringLiteral("color.notice.info"), QStringLiteral("color.notice.warning"),
        QStringLiteral("color.notice.neutral"),
        QStringLiteral("color.surface.raisedTint"), QStringLiteral("color.surface.reservedTint"),
        QStringLiteral("color.checker.light"), QStringLiteral("color.checker.dark"),
        QStringLiteral("color.bg.base"), QStringLiteral("color.bg.panel"),
        QStringLiteral("color.accent.base"),
    };
    for (const QString &name : {QStringLiteral("dark"), QStringLiteral("light")}) {
        Theme shipped;
        QVERIFY2(shipped.load(name), qPrintable(name));
        for (const QString &token : needed)
            shipped.color(token);
        QVERIFY2(shipped.missingTokens().isEmpty(),
                 qPrintable(QStringLiteral("%1.json is missing: %2")
                                .arg(name, shipped.missingTokens().join(QStringLiteral(", ")))));
        // Eight lanes, matching kTimelineColorCount in core/history/TimelineLayout.
        QCOMPARE(shipped.versionColorCount(), 8);
        for (const QString &token : {QStringLiteral("alpha.noticeFill"), QStringLiteral("alpha.noticeBorder"),
                                     QStringLiteral("alpha.neutralFill"), QStringLiteral("alpha.neutralBorder"),
                                     QStringLiteral("alpha.panelFill"), QStringLiteral("alpha.panelBorder")}) {
            shipped.alpha(token);
        }
        for (const QString &size : {QStringLiteral("sm"), QStringLiteral("md"), QStringLiteral("lg"),
                                   QStringLiteral("title"), QStringLiteral("hero"),
                                   QStringLiteral("display")}) {
            QVERIFY2(shipped.font(size).pointSizeF() > 0.0, qPrintable(size));
            QVERIFY2(!shipped.monoFont(size).families().isEmpty(), qPrintable(size));
        }
        QVERIFY2(shipped.missingTokens().isEmpty(),
                 qPrintable(shipped.missingTokens().join(QStringLiteral(", "))));
    }
}

void TestTheme::hotReloadPicksUpAnEdit()
{
    writeTheme(QStringLiteral("dark"), "{\"color\":{\"text\":{\"primary\":\"#111111\"}}}");
    QVERIFY(theme().load(QStringLiteral("dark")));
    QCOMPARE(theme().color(QStringLiteral("color.text.primary")), QColor(0x11, 0x11, 0x11));

    theme().setHotReload(true);
    QVERIFY(theme().hotReload());
    QSignalSpy spy(&theme(), &Theme::changed);
    writeTheme(QStringLiteral("dark"), "{\"color\":{\"text\":{\"primary\":\"#222222\"}}}");
    QVERIFY2(spy.wait(5000), "the file watcher did not report the edit");
    QCOMPARE(theme().color(QStringLiteral("color.text.primary")), QColor(0x22, 0x22, 0x22));

    theme().setHotReload(false);
    QVERIFY(!theme().hotReload());
}

QTEST_MAIN(TestTheme)
#include "tst_theme.moc"
