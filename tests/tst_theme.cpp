#include "core/resources/ResourcePaths.h"
#include "core/i18n/Localization.h"
#include "ui/theme/Theme.h"
#include "ui/theme/ThemeDraft.h"
#include "ui/theme/ThemeFiles.h"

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
    void aThemeFromAFileIsLaidOverItsBase();
    void addedThemesAreKeptListedAndRemoved();
    void aDraftChangesColoursAndPutsThemBack();
    void aDraftSavedIsAThemeOverItsBase();
    void aDraftKnowsWhenItsWordsAreHardToRead();
    void theEditorListsAndNamesEveryColour();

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
                     QStringLiteral("color.action.putAside"), QStringLiteral("color.action.discard"),
                     QStringLiteral("color.action.advanced")};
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
                   QStringLiteral("control"), QStringLiteral("heading"), QStringLiteral("key"), QStringLiteral("function"), QStringLiteral("type")});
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
        // Shader Graph ports sit on a node (card) and their wires on the canvas.
        for (const QString &bg : {QStringLiteral("color.bg.card"), QStringLiteral("color.bg.canvas")}) {
            for (const QString &port : {QStringLiteral("float"), QStringLiteral("vector2"), QStringLiteral("vector3"),
                                        QStringLiteral("vector4"), QStringLiteral("boolean"), QStringLiteral("matrix"),
                                        QStringLiteral("texture"), QStringLiteral("sampler"), QStringLiteral("gradient"),
                                        QStringLiteral("other")})
                check(t, name, QStringLiteral("color.shader.") + port, bg, 3.0);
        }
        for (const QString &bg : {QStringLiteral("color.bg.card"), QStringLiteral("color.bg.cardHover")}) {
            for (int i = 0; i < t.seriesColorCount(); ++i) {
                const double ratio = contrast(t.seriesColor(i), t.color(bg));
                QVERIFY2(ratio >= 3.0, qPrintable(QStringLiteral("%1: chart series %2 is %3 on %4")
                                                      .arg(name).arg(i).arg(ratio, 0, 'f', 2).arg(bg)));
            }
            check(t, name, QStringLiteral("color.seriesOther"), bg, 3.0);
        }
        // The MIDI roll: key names on the white keys, black keys against white ones, and each
        // note's name in whichever of the two note inks reads better on its track's colour.
        check(t, name, QStringLiteral("color.piano.keyInk"), QStringLiteral("color.piano.whiteKey"), 4.5);
        check(t, name, QStringLiteral("color.piano.blackKey"), QStringLiteral("color.piano.whiteKey"), 3.0);
        for (int i = 0; i < t.versionColorCount(); ++i) {
            const double ratio = std::max(contrast(t.color(QStringLiteral("color.piano.noteInkDark")), t.versionColor(i)),
                                          contrast(t.color(QStringLiteral("color.piano.noteInkLight")), t.versionColor(i)));
            QVERIFY2(ratio >= 4.5, qPrintable(QStringLiteral("%1: note names on version %2 are %3").arg(name).arg(i).arg(ratio, 0, 'f', 2)));
        }
        // The side that is not playing fades its notes over the rows; their names must still read.
        const qreal fade = t.alpha(QStringLiteral("alpha.notGotYet"));
        for (int i = 0; i < t.versionColorCount(); ++i) {
            for (const QString &bg : {QStringLiteral("color.bg.canvas"), QStringLiteral("color.piano.blackRow")}) {
                const QColor front = t.versionColor(i);
                const QColor back = t.color(bg);
                const QColor seen(int(front.red() * fade + back.red() * (1 - fade)),
                                  int(front.green() * fade + back.green() * (1 - fade)),
                                  int(front.blue() * fade + back.blue() * (1 - fade)));
                const double ratio = std::max(contrast(t.color(QStringLiteral("color.piano.noteInkDark")), seen),
                                              contrast(t.color(QStringLiteral("color.piano.noteInkLight")), seen));
                QVERIFY2(ratio >= 4.5, qPrintable(QStringLiteral("%1: faded note names on version %2 over %3 are %4")
                                                      .arg(name).arg(i).arg(bg).arg(ratio, 0, 'f', 2)));
            }
        }
        // A version's name tag (docs/17 TA-5) is lettered in whichever ink reads better on its colour.
        for (int i = 0; i < t.versionColorCount(); ++i) {
            const double ratio = std::max(contrast(t.color(QStringLiteral("color.onVersionDark")), t.versionColor(i)),
                                          contrast(t.color(QStringLiteral("color.onVersionLight")), t.versionColor(i)));
            QVERIFY2(ratio >= 4.5, qPrintable(QStringLiteral("%1: version tag %2 is %3").arg(name).arg(i).arg(ratio, 0, 'f', 2)));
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

void TestTheme::aThemeFromAFileIsLaidOverItsBase()
{
    writeTheme(QStringLiteral("dark"), "{\"color\":{\"text\":{\"primary\":\"#111111\",\"muted\":\"#222222\"}}}");
    writeTheme(QStringLiteral("light"), "{\"_note\":\"ours\",\"color\":{\"text\":{\"primary\":\"#eeeeee\",\"muted\":\"#dddddd\"}}}");
    writeTheme(QStringLiteral("_schema"), "{\"tokens\":{\"color.text.primary\":\"color\",\"color.text.muted\":\"color\"}}");
    const auto write = [this](const QString &name, const QByteArray &contents) {
        const QString path = QDir(m_dir.path()).filePath(name);
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly) || file.write(contents) != contents.size())
            return QString();
        return path;
    };

    // One colour of its own; everything else comes from the built-in theme it names.
    const QString mine = write(QStringLiteral("mine.giteasetheme"),
                               "{\"_name\":\"Harbour\",\"_base\":\"light\",\"color\":{\"text\":{\"primary\":\"#123456\"}}}");
    QVERIFY2(theme().loadFile(mine), qPrintable(theme().lastError()));
    QCOMPARE(theme().name(), QStringLiteral("Harbour"));
    QVERIFY(!theme().isDark());
    QCOMPARE(theme().color(QStringLiteral("color.text.primary")), QColor(0x12, 0x34, 0x56));
    QCOMPARE(theme().color(QStringLiteral("color.text.muted")), QColor(0xdd, 0xdd, 0xdd));

    // Saved as a file it is the whole theme under its new name, without GitEase's own notes.
    const QByteArray saved = theme().exported(QStringLiteral("Copy"));
    QVERIFY(!saved.contains("ours"));
    Theme::FileInfo info;
    QVERIFY(Theme::fileComplaint(saved, &info).isEmpty());
    QCOMPARE(info.name, QStringLiteral("Copy"));
    QVERIFY(!info.dark);

    // A wrong value refuses the file whole, names the token, and leaves what was on screen.
    const QString wrong = write(QStringLiteral("wrong.giteasetheme"), "{\"color\":{\"text\":{\"primary\":12}}}");
    QVERIFY(!theme().loadFile(wrong));
    QVERIFY2(theme().lastError().contains(QStringLiteral("color.text.primary")), qPrintable(theme().lastError()));
    QCOMPARE(theme().color(QStringLiteral("color.text.primary")), QColor(0x12, 0x34, 0x56));
    QVERIFY(!Theme::fileComplaint("{\"name\":\"an action, say\"}").isEmpty());
    QVERIFY(!Theme::fileComplaint("nonsense").isEmpty());

    // Without a "_base" it is a dark theme.
    QVERIFY(theme().loadFile(write(QStringLiteral("plain.json"), "{\"color\":{\"text\":{\"muted\":\"#abcdef\"}}}")));
    QVERIFY(theme().isDark());
    QCOMPARE(theme().name(), QStringLiteral("plain"));
    QCOMPARE(theme().color(QStringLiteral("color.text.primary")), QColor(0x11, 0x11, 0x11));
    QVERIFY(theme().load(QStringLiteral("light")));
    QVERIFY(!theme().isDark());
}

void TestTheme::addedThemesAreKeptListedAndRemoved()
{
    writeTheme(QStringLiteral("dark"), "{\"color\":{\"text\":{\"primary\":\"#111111\"}}}");
    writeTheme(QStringLiteral("_schema"), "{\"tokens\":{\"color.text.primary\":\"color\"}}");
    const QString folder = QDir(m_dir.path()).filePath(QStringLiteral("added"));
    QDir(folder).removeRecursively();
    const auto write = [this](const QString &name, const QByteArray &contents) {
        const QString path = QDir(m_dir.path()).filePath(name);
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly) || file.write(contents) != contents.size())
            return QString();
        return path;
    };
    QVERIFY(ThemeFiles::installed(folder).isEmpty());

    QString complaint;
    const QString id = ThemeFiles::add(write(QStringLiteral("from-a-friend.json"),
                                             "{\"_name\":\"Deep: sea/night\",\"color\":{\"text\":{\"primary\":\"#0a0b0c\"}}}"),
                                       &complaint, folder);
    QCOMPARE(id, QStringLiteral("Deep sea night"));
    QVERIFY(complaint.isEmpty());
    const QList<InstalledTheme> themes = ThemeFiles::installed(folder);
    QCOMPARE(themes.size(), 1);
    QCOMPARE(themes.first().id, id);
    QCOMPARE(themes.first().name, QStringLiteral("Deep: sea/night"));
    QCOMPARE(ThemeFiles::pathOf(id, folder), themes.first().path);
    QVERIFY(theme().loadFile(themes.first().path));
    QCOMPARE(theme().color(QStringLiteral("color.text.primary")), QColor(0x0a, 0x0b, 0x0c));

    // Not a theme: nothing is kept, and the reason comes back.
    QVERIFY(ThemeFiles::add(write(QStringLiteral("bad.giteasetheme"), "{\"color\":{\"text\":{\"primary\":true}}}"), &complaint, folder).isEmpty());
    QVERIFY(complaint.contains(QStringLiteral("color.text.primary")));
    QCOMPARE(ThemeFiles::installed(folder).size(), 1);

    // An id is a file's own name, never a way out of the folder.
    QVERIFY(ThemeFiles::pathOf(QStringLiteral("../themes/dark"), folder).isEmpty());
    QVERIFY(ThemeFiles::pathOf(QString(), folder).isEmpty());
    QVERIFY(!ThemeFiles::remove(QStringLiteral("nobody"), folder));
    QVERIFY(ThemeFiles::remove(id, folder));
    QVERIFY(ThemeFiles::installed(folder).isEmpty());
    QCOMPARE(ThemeFiles::fileName(QStringLiteral("My theme")), QStringLiteral("My theme.giteasetheme"));
}

void TestTheme::aDraftChangesColoursAndPutsThemBack()
{
    writeTheme(QStringLiteral("dark"), "{\"color\":{\"text\":{\"primary\":\"#eeeeee\"},\"bg\":{\"base\":\"#101010\"},"
                                       "\"version\":[\"#111111\",\"#222222\"]},\"space\":{\"md\":12}}");
    writeTheme(QStringLiteral("_schema"), "{\"tokens\":{\"color.text.primary\":\"color\",\"color.bg.base\":\"color\","
                                          "\"color.version\":\"colorArray\",\"space.md\":\"number\"}}");
    writeTheme(QStringLiteral("_editor"), "{\"groups\":[{\"id\":\"words\",\"tokens\":[\"color.text.primary\",\"color.gone\"]},"
                                          "{\"id\":\"versions\",\"tokens\":[\"color.version\"]}]}");
    ThemeDraft draft = ThemeDraft::builtIn(true);
    QVERIFY(draft.isDark());
    QVERIFY(!draft.isChanged());

    // A list is a slot per colour; a colour the file leaves out comes last, and one that is not there is dropped.
    const QList<ThemeSlotGroup> groups = draft.groups();
    QCOMPARE(groups.size(), 3);
    QCOMPARE(groups.at(0).tokens, QStringList{QStringLiteral("color.text.primary")});
    QCOMPARE(groups.at(1).tokens, (QStringList{QStringLiteral("color.version.0"), QStringLiteral("color.version.1")}));
    QCOMPARE(groups.at(2).id, QStringLiteral("other"));
    QCOMPARE(groups.at(2).tokens, QStringList{QStringLiteral("color.bg.base")});
    QCOMPARE(ThemeDraft::slotId(QStringLiteral("color.text.primary")), QStringLiteral("text_primary"));
    QCOMPARE(ThemeDraft::slotId(QStringLiteral("color.version.1")), QStringLiteral("version"));
    QCOMPARE(ThemeDraft::slotNumber(QStringLiteral("color.version.1")), 2);
    QCOMPARE(ThemeDraft::slotNumber(QStringLiteral("color.text.primary")), 0);

    draft.setColor(QStringLiteral("color.text.primary"), QColor(0x12, 0x34, 0x56));
    draft.setColor(QStringLiteral("color.version.1"), QColor(0xab, 0xcd, 0xef));
    draft.setColor(QStringLiteral("color.nowhere"), QColor(Qt::red));
    draft.setColor(QStringLiteral("color.version.9"), QColor(Qt::red));
    QVERIFY(draft.isChanged());
    QCOMPARE(draft.color(QStringLiteral("color.text.primary")), QColor(0x12, 0x34, 0x56));
    QCOMPARE(draft.color(QStringLiteral("color.version.1")), QColor(0xab, 0xcd, 0xef));
    QCOMPARE(draft.color(QStringLiteral("color.version.0")), QColor(0x11, 0x11, 0x11));
    QCOMPARE(draft.presetColor(QStringLiteral("color.version.1")), QColor(0x22, 0x22, 0x22));
    QVERIFY(!draft.color(QStringLiteral("color.nowhere")).isValid());

    // The whole program can draw with it as it is.
    QSignalSpy changed(&theme(), &Theme::changed);
    theme().preview(draft.tokens(), draft.isDark());
    QCOMPARE(changed.count(), 1);
    QCOMPARE(theme().color(QStringLiteral("color.text.primary")), QColor(0x12, 0x34, 0x56));
    QCOMPARE(theme().versionColor(1), QColor(0xab, 0xcd, 0xef));
    QCOMPARE(theme().space(QStringLiteral("md")), 12);

    draft.undoChanges();
    QVERIFY(!draft.isChanged());
    QCOMPARE(draft.color(QStringLiteral("color.text.primary")), QColor(0xee, 0xee, 0xee));
    draft.setColor(QStringLiteral("color.bg.base"), QColor(0x20, 0x20, 0x20));
    draft.markSaved();
    QVERIFY(!draft.isChanged());
    QCOMPARE(draft.color(QStringLiteral("color.bg.base")), QColor(0x20, 0x20, 0x20));
}

void TestTheme::aDraftSavedIsAThemeOverItsBase()
{
    writeTheme(QStringLiteral("dark"), "{\"color\":{\"_note\":\"ours\",\"text\":{\"primary\":\"#eeeeee\"}},\"space\":{\"md\":12}}");
    writeTheme(QStringLiteral("light"), "{\"color\":{\"text\":{\"primary\":\"#111111\"}},\"space\":{\"md\":14}}");
    writeTheme(QStringLiteral("_schema"), "{\"tokens\":{\"color.text.primary\":\"color\",\"space.md\":\"number\"}}");
    const QString folder = QDir(m_dir.path()).filePath(QStringLiteral("made"));
    QDir(folder).removeRecursively();

    ThemeDraft draft = ThemeDraft::builtIn(false);
    draft.setColor(QStringLiteral("color.text.primary"), QColor(0x33, 0x22, 0x11));
    const QString id = ThemeFiles::save(QStringLiteral("Paper: warm"), draft.toJson(QStringLiteral("Paper: warm")), folder);
    QCOMPARE(id, ThemeFiles::idOf(QStringLiteral("Paper: warm")));
    QCOMPARE(id, QStringLiteral("Paper warm"));

    // The file holds the colours and names its base; sizes stay the built-in theme's own.
    QFile file(ThemeFiles::pathOf(id, folder));
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QByteArray json = file.readAll();
    QVERIFY(json.contains("\"_base\": \"light\""));
    QVERIFY(!json.contains("space"));
    QVERIFY(!json.contains("_note"));
    const QList<InstalledTheme> themes = ThemeFiles::installed(folder);
    QCOMPARE(themes.size(), 1);
    QCOMPARE(themes.first().name, QStringLiteral("Paper: warm"));

    const std::optional<ThemeDraft> again = ThemeDraft::fromFile(themes.first().path);
    QVERIFY(again.has_value());
    QVERIFY(!again->isDark());
    QVERIFY(!again->isChanged());
    QCOMPARE(again->color(QStringLiteral("color.text.primary")), QColor(0x33, 0x22, 0x11));
    QCOMPARE(again->presetColor(QStringLiteral("color.text.primary")), QColor(0x11, 0x11, 0x11));
    QVERIFY(theme().loadFile(themes.first().path));
    QCOMPARE(theme().space(QStringLiteral("md")), 14);
    QVERIFY(!ThemeDraft::fromFile(QDir(folder).filePath(QStringLiteral("nothing.giteasetheme"))).has_value());
}

void TestTheme::aDraftKnowsWhenItsWordsAreHardToRead()
{
    writeTheme(QStringLiteral("dark"), "{\"color\":{\"text\":{\"primary\":\"#eeeeee\"},"
                                       "\"bg\":{\"base\":\"#101010\",\"panel\":\"#181818\",\"card\":\"#202020\"}}}");
    writeTheme(QStringLiteral("_schema"), "{\"tokens\":{\"color.text.primary\":\"color\"}}");
    ThemeDraft draft = ThemeDraft::builtIn(true);
    QVERIFY(!draft.isHardToRead());
    draft.setColor(QStringLiteral("color.bg.card"), QColor(0xdd, 0xdd, 0xdd));
    QVERIFY(draft.isHardToRead());
    QVERIFY(std::abs(ThemeDraft::contrast(QColor(Qt::white), QColor(Qt::black)) - 21.0) < 0.01);
    QVERIFY(std::abs(ThemeDraft::contrast(QColor(Qt::black), QColor(Qt::black)) - 1.0) < 0.01);
}

void TestTheme::theEditorListsAndNamesEveryColour()
{
    // The real files: a colour added to the themes must be reachable in the editor under a name.
    ResourcePaths::setOverride({});
    if (ResourcePaths::directory().isEmpty())
        QSKIP("no resources folder next to this build");
    for (const bool dark : {true, false}) {
        const ThemeDraft draft = ThemeDraft::builtIn(dark);
        const QList<ThemeSlotGroup> groups = draft.groups();
        QVERIFY(groups.size() > 5);
        QStringList seen;
        for (const ThemeSlotGroup &group : groups) {
            QVERIFY2(group.id != QLatin1String("other"),
                     qPrintable(QStringLiteral("not in themes/_editor.json: ") + group.tokens.join(QLatin1Char(' '))));
            QVERIFY2(gitease::core::Localization::instance().has(QStringLiteral("themeEditor.group.") + group.id), qPrintable(group.id));
            QVERIFY2(gitease::core::Localization::instance().has(QStringLiteral("themeEditor.groupHint.") + group.id), qPrintable(group.id));
            for (const QString &token : group.tokens) {
                QVERIFY2(!seen.contains(token), qPrintable(token));
                seen.append(token);
                QVERIFY2(draft.color(token).isValid(), qPrintable(token));
                QVERIFY2(gitease::core::Localization::instance().has(QStringLiteral("themeEditor.slot.") + ThemeDraft::slotId(token)),
                         qPrintable(token));
            }
        }
        QVERIFY(!draft.isHardToRead());
    }
}

QTEST_MAIN(TestTheme)
#include "tst_theme.moc"
