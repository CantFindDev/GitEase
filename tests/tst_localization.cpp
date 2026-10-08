#include "core/i18n/Localization.h"
#include "core/resources/ResourcePaths.h"

#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <memory>

using namespace gitease::core;

// The wording loader: dotted keys, named placeholders, plurals, the language -> English fallback,
// the Git-wording overlay, missing-key reporting, and the shipped en.json being valid.
class TestLocalization : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void cleanup();

    void findsNestedKeys();
    void fillsNamedPlaceholders();
    void leavesUnknownPlaceholderAlone();
    void choosesPluralForm();
    void fallsBackToEnglishPerKey();
    void gitWordingOverlayWins();
    void missingKeyIsReportedAndShown();
    void missingKeyCanBeBlank();
    void brokenFileIsIgnored();
    void listsEveryLanguageFile();
    void reportsWhenNothingLoaded();
    void shippedEnglishFileLoads();
    void shippedGitWordingOverlayReads();
    void hotReloadPicksUpAnEdit();

private:
    // Writes `contents` to i18n/<name> inside the temporary resource folder.
    void writeFile(const QString &name, const QByteArray &contents);

    // The loader under test. Built fresh for every test, so no flag or loaded layer carries over.
    Localization &loc() { return *m_local; }

    QTemporaryDir m_dir;
    std::unique_ptr<Localization> m_local;
};

void TestLocalization::init()
{
    QVERIFY(m_dir.isValid());
    // The temporary folder belongs to the whole class, so clear it: otherwise one test's files
    // are still lying around for the next one, and "nothing is loaded" quietly stops being true.
    QDir i18n(QDir(m_dir.path()).filePath(QStringLiteral("i18n")));
    if (i18n.exists())
        QVERIFY(i18n.removeRecursively());
    QVERIFY(QDir(m_dir.path()).mkpath(QStringLiteral("i18n")));
    ResourcePaths::setOverride(m_dir.path());
    m_local = std::make_unique<Localization>();
}

void TestLocalization::cleanup()
{
    m_local.reset();
    ResourcePaths::setOverride({});
}

void TestLocalization::writeFile(const QString &name, const QByteArray &contents)
{
    QFile file(QDir(m_dir.path()).filePath(QStringLiteral("i18n/") + name));
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write(contents), qint64(contents.size()));
    file.close();
}

void TestLocalization::findsNestedKeys()
{
    writeFile(QStringLiteral("en.json"),
              "{\"changes\":{\"discard\":{\"title\":\"Discard changes?\"}},\"flat\":\"Top level\"}");
    QVERIFY(loc().load(QStringLiteral("en")));
    QCOMPARE(loc().text(QStringLiteral("changes.discard.title")), QStringLiteral("Discard changes?"));
    QCOMPARE(loc().text(QStringLiteral("flat")), QStringLiteral("Top level"));
    QVERIFY(loc().has(QStringLiteral("changes.discard.title")));
    QVERIFY(!loc().has(QStringLiteral("changes.discard.nothere")));
}

void TestLocalization::fillsNamedPlaceholders()
{
    writeFile(QStringLiteral("en.json"),
              "{\"sync\":{\"summary\":\"{count} from {who}, on {host}\"}}");
    QVERIFY(loc().load(QStringLiteral("en")));
    const QString filled = loc().text(QStringLiteral("sync.summary"),
                                        {{QStringLiteral("count"), 3},
                                         {QStringLiteral("who"), QStringLiteral("Ada")},
                                         {QStringLiteral("host"), QStringLiteral("GitHub")}});
    QCOMPARE(filled, QStringLiteral("3 from Ada, on GitHub"));
}

void TestLocalization::leavesUnknownPlaceholderAlone()
{
    writeFile(QStringLiteral("en.json"), "{\"a\":\"Hello {name}\"}");
    QVERIFY(loc().load(QStringLiteral("en")));
    // A wrong parameter name must be visible, not silently produce "Hello ".
    QCOMPARE(loc().text(QStringLiteral("a"), {{QStringLiteral("wrong"), QStringLiteral("x")}}),
             QStringLiteral("Hello {name}"));
}

void TestLocalization::choosesPluralForm()
{
    writeFile(QStringLiteral("en.json"),
              "{\"files\":{\"one\":\"{count} file\",\"other\":\"{count} files\"},"
              "\"only\":{\"other\":\"{count} things\"}}");
    QVERIFY(loc().load(QStringLiteral("en")));
    QCOMPARE(loc().plural(QStringLiteral("files"), 1), QStringLiteral("1 file"));
    QCOMPARE(loc().plural(QStringLiteral("files"), 4), QStringLiteral("4 files"));
    // A file that only wrote "other" still works for 1 rather than reporting a missing key.
    QCOMPARE(loc().plural(QStringLiteral("only"), 1), QStringLiteral("1 things"));
}

void TestLocalization::fallsBackToEnglishPerKey()
{
    writeFile(QStringLiteral("en.json"), "{\"a\":\"English A\",\"b\":\"English B\"}");
    writeFile(QStringLiteral("tr.json"), "{\"a\":\"Turkce A\"}");
    QVERIFY(loc().load(QStringLiteral("tr")));
    QCOMPARE(loc().language(), QStringLiteral("tr"));
    QCOMPARE(loc().text(QStringLiteral("a")), QStringLiteral("Turkce A"));
    // Half-translated files must show English, not a raw key.
    QCOMPARE(loc().text(QStringLiteral("b")), QStringLiteral("English B"));
    QVERIFY(loc().missingKeys().isEmpty());
}

void TestLocalization::gitWordingOverlayWins()
{
    writeFile(QStringLiteral("en.json"), "{\"save\":\"Save snapshot\",\"open\":\"Open\"}");
    writeFile(QStringLiteral("en.git.json"), "{\"save\":\"Commit\"}");
    QVERIFY(loc().load(QStringLiteral("en"), true));
    QVERIFY(loc().gitWording());
    QCOMPARE(loc().text(QStringLiteral("save")), QStringLiteral("Commit"));
    // Keys the overlay doesn't mention keep the ordinary wording.
    QCOMPARE(loc().text(QStringLiteral("open")), QStringLiteral("Open"));
}

void TestLocalization::missingKeyIsReportedAndShown()
{
    writeFile(QStringLiteral("en.json"), "{\"a\":\"A\"}");
    QVERIFY(loc().load(QStringLiteral("en")));
    QCOMPARE(loc().text(QStringLiteral("nope.missing")), QStringLiteral("nope.missing"));
    loc().text(QStringLiteral("nope.missing")); // asking twice records it once
    QCOMPARE(loc().missingKeys(), QStringList{QStringLiteral("nope.missing")});
    loc().clearMissingKeys();
    QVERIFY(loc().missingKeys().isEmpty());
}

void TestLocalization::missingKeyCanBeBlank()
{
    writeFile(QStringLiteral("en.json"), "{\"a\":\"A\"}");
    QVERIFY(loc().load(QStringLiteral("en")));
    loc().setShowsMissingKeys(false);
    QCOMPARE(loc().text(QStringLiteral("nope")), QString());
    QCOMPARE(loc().missingKeys(), QStringList{QStringLiteral("nope")});
}

void TestLocalization::brokenFileIsIgnored()
{
    writeFile(QStringLiteral("en.json"), "{\"a\":\"English A\"}");
    writeFile(QStringLiteral("tr.json"), "{ this is not json");
    // A broken translation must not take English down with it.
    QVERIFY(loc().load(QStringLiteral("tr")));
    QCOMPARE(loc().language(), QStringLiteral("en"));
    QCOMPARE(loc().text(QStringLiteral("a")), QStringLiteral("English A"));
}

void TestLocalization::listsEveryLanguageFile()
{
    writeFile(QStringLiteral("en.json"), "{\"_language\":\"English\",\"a\":\"A\"}");
    writeFile(QStringLiteral("tr.json"), "{\"_language\":\"T\\u00fcrk\\u00e7e\"}");
    writeFile(QStringLiteral("de.json"), "{\"_language\":\"Deutsch\"}");
    writeFile(QStringLiteral("pt-BR.json"), "{\"_language\":\"Portugu\\u00eas\"}");
    writeFile(QStringLiteral("nl.json"), "{}");
    writeFile(QStringLiteral("en.git.json"), "{}");
    writeFile(QStringLiteral("_keys.json"), "{}");
    // A new language is one more file: English first, then by name, the code when it has none.
    const QList<Localization::Language> languages = Localization::availableLanguages();
    QStringList seen;
    for (const Localization::Language &one : languages)
        seen.append(one.code + QLatin1Char('=') + one.name);
    QCOMPARE(seen.size(), 5);
    QCOMPARE(seen.first(), QStringLiteral("en=English"));
    for (const QString &one : {QStringLiteral("de=Deutsch"), QStringLiteral("nl=nl"), QString::fromUtf8("pt-BR=Portugu\xc3\xaas"),
                               QString::fromUtf8("tr=T\xc3\xbcrk\xc3\xa7" "e")})
        QVERIFY2(seen.contains(one), qPrintable(seen.join(QLatin1Char(' '))));
    QVERIFY(seen.indexOf(QStringLiteral("de=Deutsch")) < seen.indexOf(QString::fromUtf8("tr=T\xc3\xbcrk\xc3\xa7" "e")));
}

void TestLocalization::reportsWhenNothingLoaded()
{
    // No files at all: load() fails, and lookups return the key rather than crashing.
    QVERIFY(!loc().load(QStringLiteral("en")));
    QCOMPARE(loc().text(QStringLiteral("any.key")), QStringLiteral("any.key"));
}

void TestLocalization::shippedEnglishFileLoads()
{
    // The real resources/i18n/en.json, not a synthetic one: it must parse and carry the keys
    // WelcomePage asks for, so a typo there fails the build instead of showing key paths on screen.
    ResourcePaths::setOverride({});
    if (ResourcePaths::directory().isEmpty())
        QSKIP("no resources folder next to this build");

    Localization shipped;
    QVERIFY(shipped.load(QStringLiteral("en")));
    for (const QString &key : {QStringLiteral("welcome.title"), QStringLiteral("welcome.subtitle"),
                               QStringLiteral("welcome.open"), QStringLiteral("welcome.download"),
                               QStringLiteral("welcome.downloadHint"),
                               QStringLiteral("welcome.accountHint"),
                               QStringLiteral("welcome.recentLabel")}) {
        QVERIFY2(shipped.has(key), qPrintable(QStringLiteral("missing from en.json: %1").arg(key)));
    }
    QCOMPARE(shipped.text(QStringLiteral("welcome.download"),
                          {{QStringLiteral("host"), QStringLiteral("GitHub")}}).contains(
                 QStringLiteral("{host}")), false);
}

void TestLocalization::shippedGitWordingOverlayReads()
{
    // The real resources/i18n/en.git.json: Advanced mode's wording set (docs/01). It is meant to be
    // partial, so the test is that what it says differs and what it leaves out still answers.
    ResourcePaths::setOverride({});
    if (ResourcePaths::directory().isEmpty())
        QSKIP("no resources folder next to this build");

    Localization plain;
    QVERIFY(plain.load(QStringLiteral("en")));
    Localization git;
    QVERIFY(git.load(QStringLiteral("en"), /*gitWording=*/true));
    QVERIFY(git.gitWording());

    // A word the map in docs/01 renames.
    QCOMPARE(plain.text(QStringLiteral("project.putAside")), QStringLiteral("Put aside"));
    QCOMPARE(git.text(QStringLiteral("project.putAside")), QStringLiteral("Stash"));
    QCOMPARE(git.text(QStringLiteral("composer.saveSnapshot")), QStringLiteral("Commit"));

    // A sentence the overlay does not mention falls back to the plain one, key by key.
    QCOMPARE(git.text(QStringLiteral("welcome.subtitle")), plain.text(QStringLiteral("welcome.subtitle")));
    QVERIFY(git.missingKeys().isEmpty());

    // Values still land in the right place in the overlaid sentence.
    QCOMPARE(git.text(QStringLiteral("project.publishOutgoingSnapshots"),
                      {{QStringLiteral("outgoing"), 3}}),
             QStringLiteral("Push 3 commits"));
}

void TestLocalization::hotReloadPicksUpAnEdit()
{
    writeFile(QStringLiteral("en.json"), "{\"a\":\"Before\"}");
    QVERIFY(loc().load(QStringLiteral("en")));
    QCOMPARE(loc().text(QStringLiteral("a")), QStringLiteral("Before"));

    loc().setHotReload(true);
    QVERIFY(loc().hotReload());
    QSignalSpy spy(&loc(), &Localization::changed);
    writeFile(QStringLiteral("en.json"), "{\"a\":\"After\"}");
    QVERIFY2(spy.wait(5000), "the file watcher did not report the edit");
    QCOMPARE(loc().text(QStringLiteral("a")), QStringLiteral("After"));

    loc().setHotReload(false);
    QVERIFY(!loc().hotReload());
}

QTEST_MAIN(TestLocalization)
#include "tst_localization.moc"
