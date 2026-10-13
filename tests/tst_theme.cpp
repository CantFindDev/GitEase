#include "core/resources/ResourcePaths.h"
#include "ui/theme/Theme.h"

#include <QDir>
#include <QFontMetrics>
#include <QFile>
#include <QDeadlineTimer>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <algorithm>
#include <cmath>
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
    void shippedThemesMeetContrast();
    void rowHeightGrowsWithTheFont();
    void avatarColoursWrapRound();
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

namespace {

// WCAG 2 relative luminance of a colour.
double luminance(const QColor &c)
{
    const auto channel = [](double v) {
        return v <= 0.03928 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4);
    };
    return 0.2126 * channel(c.redF()) + 0.7152 * channel(c.greenF()) + 0.0722 * channel(c.blueF());
}

// WCAG 2 contrast ratio between two colours, 1 to 21.
double contrast(const QColor &a, const QColor &b)
{
    const double la = luminance(a);
    const double lb = luminance(b);
    return (std::max(la, lb) + 0.05) / (std::min(la, lb) + 0.05);
}

} // namespace

void TestTheme::shippedThemesMeetContrast()
{
    // docs/ui/02 §7: the contrast tables are enforced here, so a hand-edited colour cannot quietly
    // break WCAG AA. Text needs 4.5:1, graphics (focus ring, selected border, lanes) 3:1.
    ResourcePaths::setOverride({});
    if (ResourcePaths::directory().isEmpty())
        QSKIP("no resources folder next to this build");

    const auto check = [](const Theme &t, const QString &name, const QString &fg, const QString &bg, double minimum) {
        const double ratio = contrast(t.color(fg), t.color(bg));
        QVERIFY2(ratio >= minimum, qPrintable(QStringLiteral("%1: %2 on %3 is %4, needs %5")
                                                  .arg(name, fg, bg).arg(ratio, 0, 'f', 2).arg(minimum)));
    };
    const auto under = [](const QString &family, const QStringList &names) {
        QStringList tokens;
        for (const QString &name : names)
            tokens.append(family + name);
        return tokens;
    };
    const QStringList textSurfaces = under(QStringLiteral("color.bg."),
                                           {QStringLiteral("base"), QStringLiteral("panel"), QStringLiteral("raised"),
                                            QStringLiteral("card"), QStringLiteral("cardHover"), QStringLiteral("hover"),
                                            QStringLiteral("selected"), QStringLiteral("input"), QStringLiteral("canvas")});
    const QStringList restingSurfaces = under(QStringLiteral("color.bg."),
                                              {QStringLiteral("base"), QStringLiteral("panel"), QStringLiteral("raised"),
                                               QStringLiteral("card")});
    const QStringList laneSurfaces = under(QStringLiteral("color.bg."),
                                           {QStringLiteral("base"), QStringLiteral("panel"), QStringLiteral("canvas")});
    QStringList inks{QStringLiteral("color.text.primary"), QStringLiteral("color.text.muted"),
                     QStringLiteral("color.accent.text"), QStringLiteral("color.keptWork"), QStringLiteral("color.problem"),
                     QStringLiteral("color.action.putAside"), QStringLiteral("color.action.discard")};
    inks += under(QStringLiteral("color.state."),
                  {QStringLiteral("added"), QStringLiteral("modified"), QStringLiteral("deleted"), QStringLiteral("renamed"),
                   QStringLiteral("conflict"), QStringLiteral("other"), QStringLiteral("reserved"), QStringLiteral("note"),
                   QStringLiteral("reservedMine")});
    inks += under(QStringLiteral("color.tag."),
                  {QStringLiteral("feat"), QStringLiteral("fix"), QStringLiteral("art"), QStringLiteral("docs"),
                   QStringLiteral("style"), QStringLiteral("refactor"), QStringLiteral("perf"), QStringLiteral("test"),
                   QStringLiteral("build"), QStringLiteral("ci"), QStringLiteral("chore"), QStringLiteral("revert")});
    inks += under(QStringLiteral("color.kind."),
                  {QStringLiteral("picture"), QStringLiteral("video"), QStringLiteral("model"), QStringLiteral("audio"),
                   QStringLiteral("text"), QStringLiteral("code"), QStringLiteral("archive"), QStringLiteral("unreal")});
    inks += under(QStringLiteral("color.syntax."),
                  {QStringLiteral("comment"), QStringLiteral("string"), QStringLiteral("number"), QStringLiteral("keyword"),
                   QStringLiteral("heading"), QStringLiteral("key")});
    inks += under(QStringLiteral("color.notice."),
                  {QStringLiteral("info"), QStringLiteral("warning"), QStringLiteral("neutral")});
    for (const QString &name : {QStringLiteral("dark"), QStringLiteral("light")}) {
        Theme t;
        QVERIFY2(t.load(name), qPrintable(name));
        for (const QString &bg : textSurfaces) {
            for (const QString &ink : std::as_const(inks))
                check(t, name, ink, bg, 4.5);
            check(t, name, QStringLiteral("color.focus"), bg, 3.0);
        }
        for (const QString &bg : {QStringLiteral("color.accent.base"), QStringLiteral("color.accent.hover"),
                                  QStringLiteral("color.accent.pressed")})
            check(t, name, QStringLiteral("color.text.onAccent"), bg, 4.5);
        check(t, name, QStringLiteral("color.onAttention"), QStringLiteral("color.attention"), 4.5);
        check(t, name, QStringLiteral("color.text.primary"), QStringLiteral("color.diff.addedBg"), 4.5);
        check(t, name, QStringLiteral("color.text.primary"), QStringLiteral("color.diff.removedBg"), 4.5);
        check(t, name, QStringLiteral("color.line.selected"), QStringLiteral("color.bg.raised"), 3.0);

        const qreal tint = t.alpha(QStringLiteral("alpha.titleButtonRest")) / 2;
        for (const QString &ink : {QStringLiteral("color.action.putAside"), QStringLiteral("color.action.discard"),
                                   QStringLiteral("color.state.note")}) {
            for (const QString &bg : restingSurfaces) {
                const QColor front = t.color(ink);
                const QColor back = t.color(bg);
                const QColor mixed(int(front.red() * tint + back.red() * (1 - tint)),
                                   int(front.green() * tint + back.green() * (1 - tint)),
                                   int(front.blue() * tint + back.blue() * (1 - tint)));
                const double ratio = contrast(front, mixed);
                QVERIFY2(ratio >= 4.5, qPrintable(QStringLiteral("%1: %2 on its tint over %3 is %4")
                                                      .arg(name, ink, bg).arg(ratio, 0, 'f', 2)));
            }
        }

        for (const QString &bg : restingSurfaces + QStringList{QStringLiteral("color.bg.input")})
            check(t, name, QStringLiteral("color.text.disabled"), bg, 3.0);
        for (const QString &bg : laneSurfaces) {
            for (const QString &button : {QStringLiteral("close"), QStringLiteral("minimise"), QStringLiteral("zoom"),
                                          QStringLiteral("inactive")})
                check(t, name, QStringLiteral("color.window.") + button, bg, 3.0);
        }
        for (const QString &button : {QStringLiteral("close"), QStringLiteral("minimise"), QStringLiteral("zoom")})
            check(t, name, QStringLiteral("color.window.glyph"), QStringLiteral("color.window.") + button, 3.0);
        for (const QString &bg : restingSurfaces) {
            for (const QString &dot : {QStringLiteral("online"), QStringLiteral("idle"), QStringLiteral("dnd"),
                                       QStringLiteral("invisible"), QStringLiteral("offline")})
                check(t, name, QStringLiteral("color.presence.") + dot, bg, 3.0);
        }
        for (int i = 0; i < t.versionColorCount(); ++i) {
            for (const QString &bg : laneSurfaces) {
                const double ratio = contrast(t.versionColor(i), t.color(bg));
                QVERIFY2(ratio >= 3.0, qPrintable(QStringLiteral("%1: version lane %2 is %3 on %4")
                                                      .arg(name).arg(i).arg(ratio, 0, 'f', 2).arg(bg)));
            }
        }
        for (int i = 0; i < t.avatarColorCount(); ++i) {
            const double ratio = contrast(t.color(QStringLiteral("color.onAvatar")), t.avatarColor(i));
            QVERIFY2(ratio >= 4.5, qPrintable(QStringLiteral("%1: avatar %2 is %3").arg(name).arg(i).arg(ratio, 0, 'f', 2)));
        }
        QVERIFY2(t.missingTokens().isEmpty(), qPrintable(t.missingTokens().join(QStringLiteral(", "))));
    }
}

void TestTheme::rowHeightGrowsWithTheFont()
{
    writeTheme(QStringLiteral("dark"), "{\"size\":{\"row\":{\"file\":28}}}");
    QVERIFY(theme().load(QStringLiteral("dark")));

    QFont small;
    small.setPixelSize(10);
    QCOMPARE(theme().rowHeight(QStringLiteral("row.file"), small, 4), 28);

    // A person who made their text much bigger gets a taller row rather than clipped text.
    QFont huge;
    huge.setPixelSize(40);
    const int tall = theme().rowHeight(QStringLiteral("row.file"), huge, 4);
    QVERIFY2(tall >= QFontMetrics(huge).height() + 8, qPrintable(QString::number(tall)));

    // A size the theme lacks falls back rather than collapsing to zero.
    QCOMPARE(theme().size(QStringLiteral("row.nothing"), 17), 17);
    QVERIFY(theme().rowHeight(QStringLiteral("row.nothing"), small, 4) > 0);
}

void TestTheme::avatarColoursWrapRound()
{
    writeTheme(QStringLiteral("dark"), "{\"color\":{\"avatar\":[\"#111111\",\"#222222\"]}}");
    QVERIFY(theme().load(QStringLiteral("dark")));
    QCOMPARE(theme().avatarColorCount(), 2);
    QCOMPARE(theme().avatarColor(0), QColor(0x11, 0x11, 0x11));
    QCOMPARE(theme().avatarColor(3), QColor(0x22, 0x22, 0x22));
    QCOMPARE(theme().avatarColor(-1), QColor(0x22, 0x22, 0x22));
}

void TestTheme::hotReloadPicksUpAnEdit()
{
    writeTheme(QStringLiteral("dark"), "{\"color\":{\"text\":{\"primary\":\"#111111\"}}}");
    QVERIFY(theme().load(QStringLiteral("dark")));
    QCOMPARE(theme().color(QStringLiteral("color.text.primary")), QColor(0x11, 0x11, 0x11));

    theme().setHotReload(true);
    QVERIFY(theme().hotReload());
    QSignalSpy spy(&theme(), &Theme::changed);
    // Windows arms the watch on a thread of its own, so an edit made at once can come before it is
    // listening; a person edits much later. Edit again until it is seen, as a person saving twice would.
    QDeadlineTimer deadline(10000);
    while (spy.isEmpty() && !deadline.hasExpired()) {
        writeTheme(QStringLiteral("dark"), "{\"color\":{\"text\":{\"primary\":\"#222222\"}}}");
        spy.wait(500);
    }
    QVERIFY2(!spy.isEmpty(), "the file watcher did not report the edit");
    QCOMPARE(theme().color(QStringLiteral("color.text.primary")), QColor(0x22, 0x22, 0x22));

    theme().setHotReload(false);
    QVERIFY(!theme().hotReload());
}

QTEST_MAIN(TestTheme)
#include "tst_theme.moc"
