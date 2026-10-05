#include "core/model/PersonalVersions.h"
#include "core/model/Presence.h"

#include <QTest>

using namespace gitease::core;

class TestPersonalVersions : public QObject {
    Q_OBJECT
private slots:
    void namesTheCopyOfEachVersion()
    {
        QCOMPARE(PersonalVersions::localBranch(QStringLiteral("ada"), QStringLiteral("main")), QStringLiteral("gitease/ada/main"));
        QCOMPARE(PersonalVersions::localBranch(QStringLiteral("ada"), QStringLiteral("art/pass")), QStringLiteral("gitease/ada/art/pass"));
        QCOMPARE(PersonalVersions::localBranch(QString(), QStringLiteral("main")), QStringLiteral("main"));
    }

    void readsTheVersionBackAndHidesOtherPeoplesCopies()
    {
        const QString ada = QStringLiteral("ada");
        QCOMPARE(PersonalVersions::versionOf(ada, QStringLiteral("gitease/ada/art/pass")), QStringLiteral("art/pass"));
        QCOMPARE(PersonalVersions::versionOf(ada, QStringLiteral("main")), QStringLiteral("main"));
        QVERIFY(PersonalVersions::versionOf(ada, QStringLiteral("gitease/mert/main")).isEmpty());
        QCOMPARE(PersonalVersions::versionOf(ada, QStringLiteral("gitease")), QStringLiteral("gitease"));
        QVERIFY(!PersonalVersions::isPersonal(QStringLiteral("gitease/main")));
        QVERIFY(PersonalVersions::isPersonal(QStringLiteral("gitease/x/main")));
    }

    void picksAReadableId()
    {
        QCOMPARE(PersonalVersions::idFor(QStringLiteral("Çağrı Gündüz")), QStringLiteral("cagri-gunduz"));
        QCOMPARE(PersonalVersions::idFor(QString()), QStringLiteral("me"));
    }

    void presenceReadsBackAndGoesStale()
    {
        PresenceRecord record;
        record.personalId = QStringLiteral("ada");
        record.userId = QStringLiteral("u1");
        record.name = QStringLiteral("Ada");
        record.status = PresenceStatus::DoNotDisturb;
        record.sound = QStringLiteral("sound.mp3");
        record.updatedAt = QDateTime::currentDateTimeUtc();
        record.updatedAt = record.updatedAt.addMSecs(-record.updatedAt.time().msec());
        const std::optional<PresenceRecord> read = Presence::parse(Presence::serialize(record));
        QVERIFY(read);
        QCOMPARE(*read, record);
        QCOMPARE(Presence::effective(record, record.updatedAt.addSecs(60)), PresenceStatus::DoNotDisturb);
        QCOMPARE(Presence::effective(record, record.updatedAt.addSecs(Presence::kStaleMinutes * 60 + 1)), PresenceStatus::Offline);
        record.status = PresenceStatus::Invisible;
        QCOMPARE(Presence::effective(record, record.updatedAt), PresenceStatus::Offline);
        QVERIFY(!Presence::allowsNotifications(PresenceStatus::DoNotDisturb));
        QVERIFY(Presence::allowsNotifications(PresenceStatus::Invisible));
        QVERIFY(!Presence::parse("{}"));
        QCOMPARE(Presence::soundFileName(QStringLiteral("WAV")), QStringLiteral("sound.wav"));
        QVERIFY(Presence::soundFileName(QStringLiteral("exe")).isEmpty());
        QByteArray strange = Presence::serialize(record);
        strange.replace("sound.mp3", "../x.exe");
        QVERIFY(Presence::parse(strange)->sound.isEmpty());
    }

    void adoptsOnlyPlainBranchesWithoutACopy()
    {
        const QStringList branches{QStringLiteral("main"), QStringLiteral("dev"), QStringLiteral("gitease/ada/dev"),
                                   QStringLiteral("gitease/mert/main")};
        QCOMPARE(PersonalVersions::toAdopt(QStringLiteral("ada"), branches), QStringList{QStringLiteral("main")});
        QVERIFY(PersonalVersions::toAdopt(QString(), branches).isEmpty());
    }
};

QTEST_GUILESS_MAIN(TestPersonalVersions)
#include "tst_personalversions.moc"
