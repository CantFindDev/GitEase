#include "app/settings/AppSettings.h"
#include "app/settings/RecentReposStore.h"

#include <QDateTime>
#include <QDir>
#include <QSettings>
#include <QTemporaryDir>
#include <QTest>

using namespace gitease::app;

class TestSettings : public QObject {
    Q_OBJECT
private slots:
    void init()
    {
        QVERIFY(m_temp.isValid());
        m_settings = std::make_unique<QSettings>(m_temp.filePath(QStringLiteral("settings.ini")),
                                                 QSettings::IniFormat);
        m_settings->clear();
    }

    void themeDefaultsToDark()
    {
        AppSettings settings(*m_settings);
        QCOMPARE(settings.themeMode(), ThemeMode::Dark);
    }

    void themeRoundTrip()
    {
        AppSettings settings(*m_settings);
        for (ThemeMode mode : {ThemeMode::System, ThemeMode::Light, ThemeMode::Dark}) {
            settings.setThemeMode(mode);
            QCOMPARE(AppSettings(*m_settings).themeMode(), mode);
        }
    }

    void recentProjectsNewestFirstWithoutDuplicates()
    {
        const QString a = makeFolder(QStringLiteral("Proje A"));
        const QString b = makeFolder(QStringLiteral("Çizimler B"));
        RecentReposStore store(*m_settings);
        store.add(a);
        store.add(b);
        store.add(a);
        QCOMPARE(store.existingEntries(), (QStringList{a, b}));
    }

    void recentProjectsAreCapped()
    {
        RecentReposStore store(*m_settings, 3);
        QStringList added;
        for (int i = 0; i < 5; ++i) {
            added.prepend(makeFolder(QStringLiteral("p%1").arg(i)));
            store.add(added.first());
        }
        QCOMPARE(store.existingEntries(), added.mid(0, 3));
    }

    void missingFoldersAreHiddenAndRemovable()
    {
        const QString kept = makeFolder(QStringLiteral("kept"));
        const QString gone = makeFolder(QStringLiteral("gone"));
        RecentReposStore store(*m_settings);
        store.add(kept);
        store.add(gone);
        QVERIFY(QDir(gone).removeRecursively());
        QCOMPARE(store.existingEntries(), QStringList{kept});

        store.remove(kept);
        QVERIFY(store.existingEntries().isEmpty());
    }

    void advancedModeGatesWhatItGates()
    {
        AppSettings settings(*m_settings);
        // Simple mode is the default, and the two dangerous switches mean nothing without it.
        QVERIFY(!settings.advancedMode());
        QVERIFY(!settings.destructiveActionsEnabled());
        QVERIFY(!settings.gitWording());

        settings.setDestructiveActionsEnabled(true);
        settings.setGitWording(true);
        // Still off: Advanced mode is the switch that lets the other two do anything at all.
        QVERIFY(!settings.destructiveActionsEnabled());
        QVERIFY(!settings.gitWording());

        settings.setAdvancedMode(true);
        QVERIFY(settings.destructiveActionsEnabled());
        QVERIFY(settings.gitWording());

        // Turning Advanced mode off takes them both with it, without forgetting the answers.
        settings.setAdvancedMode(false);
        QVERIFY(!settings.destructiveActionsEnabled());
        settings.setAdvancedMode(true);
        QVERIFY(settings.destructiveActionsEnabled());
    }

    void echoNeedsAdvancedMode()
    {
        AppSettings settings(*m_settings);
        settings.setEchoCommands(true);
        QVERIFY(!settings.echoCommands());
        settings.setAdvancedMode(true);
        QVERIFY(settings.echoCommands());
    }

    void resetPutsPreferencesBackButKeepsProjects()
    {
        AppSettings settings(*m_settings);
        const QString project = makeFolder(QStringLiteral("Proje C"));
        RecentReposStore(*m_settings).add(project);
        settings.setThemeMode(ThemeMode::Light);
        settings.setAnimationMode(AnimationMode::Never);
        settings.setBackupKeepCount(12);
        settings.setBackupMaxBytes(0);
        settings.setAdvancedMode(true);
        settings.setDestructiveActionsEnabled(true);
        settings.setGitWording(true);
        settings.setEchoCommands(true);

        settings.resetPreferences();

        QCOMPARE(settings.themeMode(), ThemeMode::Dark);
        QCOMPARE(settings.animationMode(), AnimationMode::System);
        QCOMPARE(settings.backupKeepCount(), 5);
        QCOMPARE(settings.backupMaxBytes(), qint64(2) * 1024 * 1024 * 1024);
        QVERIFY(!settings.advancedMode());
        settings.setAdvancedMode(true);
        QVERIFY(!settings.destructiveActionsEnabled());
        QVERIFY(!settings.gitWording());
        QVERIFY(!settings.echoCommands());
        QCOMPARE(RecentReposStore(*m_settings).existingEntries(), QStringList{project});
    }

    void recentProjectsRememberWhenTheyWereOpened()
    {
        const QString a = makeFolder(QStringLiteral("Proje A"));
        const QString b = makeFolder(QStringLiteral("Proje B"));
        RecentReposStore store(*m_settings);
        store.add(a);
        store.add(b);

        const QList<RecentRepo> projects = store.existingProjects();
        QCOMPARE(projects.size(), 2);
        QCOMPARE(projects.first().folder, b);
        // The welcome screen shows this, so it has to be a real time and a recent one.
        QVERIFY(projects.first().lastOpened.isValid());
        QVERIFY(projects.first().lastOpened.secsTo(QDateTime::currentDateTime()) < 60);

        // Forgetting a project forgets its time as well, rather than leaving it behind forever.
        store.remove(b);
        const QList<RecentRepo> left = store.existingProjects();
        QCOMPARE(left.size(), 1);
        QCOMPARE(left.first().folder, a);
        QVERIFY(left.first().lastOpened.isValid());
    }

private:
    QString makeFolder(const QString &name)
    {
        const QString path = QDir::cleanPath(m_temp.filePath(name));
        QDir().mkpath(path);
        return path;
    }

    QTemporaryDir m_temp;
    std::unique_ptr<QSettings> m_settings;
};

QTEST_GUILESS_MAIN(TestSettings)
#include "tst_settings.moc"
