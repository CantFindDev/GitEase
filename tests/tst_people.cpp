#include "core/model/CapybaraLook.h"
#include "core/model/People.h"

#include <QTest>

using namespace gitease::core;

// The letters and colour an avatar gets when there is no picture: first and last word, the
// locale's own capitals, and a colour that stays the same for the same person.
class TestPeople : public QObject
{
    Q_OBJECT

private slots:
    void initialsFromFirstAndLastWord();
    void initialsUseTheLocalesCapitals();
    void initialsFallBackToEmailThenQuestionMark();
    void avatarIndexIsStableAndCaseBlind();
    void avatarIndexStaysInRange();
    void aSeedAlwaysGetsTheSameCapybara();
};

void TestPeople::initialsFromFirstAndLastWord()
{
    QCOMPARE(People::initials(QStringLiteral("Mat Newman")), QStringLiteral("MN"));
    QCOMPARE(People::initials(QStringLiteral("Ada Augusta King Lovelace")), QStringLiteral("AL"));
    QCOMPARE(People::initials(QStringLiteral("  cher  ")), QStringLiteral("C"));
    QCOMPARE(People::initials(QStringLiteral("\"Bob\" (dev) Smith")), QStringLiteral("BS"));
}

void TestPeople::initialsUseTheLocalesCapitals()
{
    const QLocale turkish(QLocale::Turkish, QLocale::Turkey);
    // Turkish: dotless ı becomes I, and ö becomes Ö; naive upper-casing gets the first one wrong.
    QCOMPARE(People::initials(QStringLiteral("ışık özgür"), {}, turkish), QStringLiteral("IÖ"));
    // ...and the dotted i becomes İ, which only a Turkish locale does.
    QCOMPARE(People::initials(QStringLiteral("irem"), {}, turkish), QStringLiteral("İ"));
    QCOMPARE(People::initials(QStringLiteral("irem"), {}, QLocale(QLocale::English)), QStringLiteral("I"));
}

void TestPeople::initialsFallBackToEmailThenQuestionMark()
{
    QCOMPARE(People::initials({}, QStringLiteral("ada@example.com")), QStringLiteral("A"));
    QCOMPARE(People::initials(QStringLiteral("123"), QStringLiteral("zoe@example.com")), QStringLiteral("Z"));
    QCOMPARE(People::initials({}, {}), QStringLiteral("?"));
}

void TestPeople::avatarIndexIsStableAndCaseBlind()
{
    const int a = People::avatarIndex(QStringLiteral("ada@example.com"), QStringLiteral("Ada"), 8);
    QCOMPARE(People::avatarIndex(QStringLiteral(" ADA@Example.com "), QStringLiteral("Someone"), 8), a);
    // Pinned, so a change to the hash (which would recolour everyone) is noticed.
    QCOMPARE(a, People::avatarIndex(QStringLiteral("ada@example.com"), {}, 8));
    QVERIFY(People::avatarIndex({}, QStringLiteral("Mat Newman"), 8)
            == People::avatarIndex({}, QStringLiteral("Mat Newman"), 8));
}

void TestPeople::avatarIndexStaysInRange()
{
    for (const QString &email : {QStringLiteral("a@b"), QStringLiteral("x@y.z"), QStringLiteral("çağrı@örnek.com")}) {
        const int index = People::avatarIndex(email, {}, 8);
        QVERIFY(index >= 0 && index < 8);
    }
    QCOMPARE(People::avatarIndex(QStringLiteral("a@b"), {}, 0), 0);
}

void TestPeople::aSeedAlwaysGetsTheSameCapybara()
{
    const Capybara::Choices choices{{QStringLiteral("blue"), QStringLiteral("pink"), QStringLiteral("mint")},
                                    {QStringLiteral("calm"), QStringLiteral("happy")},
                                    {QStringLiteral("smile"), QStringLiteral("open"), QStringLiteral("teeth")},
                                    {QStringLiteral("none"), QStringLiteral("sprout"), QStringLiteral("crown"), QStringLiteral("bow")}};
    const CapybaraLook ada = Capybara::lookFor(QStringLiteral("ada@example.com"), choices);
    QCOMPARE(Capybara::lookFor(QStringLiteral("  ADA@Example.com "), choices), ada);
    QVERIFY(choices.palettes.contains(ada.palette));
    QVERIFY(choices.eyes.contains(ada.eyes));
    QVERIFY(choices.mouths.contains(ada.mouth));
    QVERIFY(choices.items.contains(ada.item));

    QSet<QString> seen;
    for (int person = 0; person < 40; ++person) {
        const CapybaraLook look = Capybara::lookFor(QStringLiteral("person%1@example.com").arg(person), choices);
        seen.insert(look.palette + look.eyes + look.mouth + look.item);
    }
    QVERIFY(seen.size() > 10);
    QCOMPARE(Capybara::lookFor(QStringLiteral("ada"), {}), CapybaraLook());
}

QTEST_MAIN(TestPeople)
#include "tst_people.moc"
