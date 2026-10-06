#include "app/settings/AppSettings.h"
#include "app/settings/ProfileStore.h"
#include "app/settings/RecentReposStore.h"
#include "core/github/GitHub.h"
#include "core/github/HttpClient.h"
#include "core/i18n/Localization.h"
#include "core/process/GitIdentity.h"
#include "platform/IPlatform.h"
#include "ui/dialogs/ProfileDialog.h"
#include "core/host/Host.h"
#include "ui/online/Connections.h"
#include "ui/online/HostSession.h"
#include "ui/pages/ProfilePickerPage.h"
#include "ui/pages/WelcomePage.h"
#include "ui/shell/PresenceTracker.h"
#include "ui/shell/Profile.h"
#include "ui/ThemeController.h"
#include "ui/theme/Icons.h"
#include "ui/theme/Theme.h"

#include <QComboBox>
#include <QDir>
#include <QScrollArea>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

using namespace gitease;

/// Profiles (docs/08): switching changes whose projects, account and git name are in use; the
/// picker and the profile window are drawn off the screen (saved as pictures with GITEASE_SHOTS).
class TestProfiles : public QObject {
    Q_OBJECT
private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true); // pictures go to a test folder, never the person's
        core::Localization::instance().load(QStringLiteral("en"), false);
        QVERIFY(ui::Theme::instance().load(QStringLiteral("dark")));
        ui::Icons::instance().load();
        m_theme = std::make_unique<ui::ThemeController>(QString()); // the real look, so the pictures match the app
        m_theme->apply(app::ThemeMode::Dark);
        QVERIFY(m_dir.isValid());
        m_raw = std::make_unique<QSettings>(m_dir.filePath(QStringLiteral("s.ini")), QSettings::IniFormat);
        m_settings = std::make_unique<app::AppSettings>(*m_raw);
        m_recent = std::make_unique<app::RecentReposStore>(*m_raw);
        m_store = std::make_unique<app::ProfileStore>(*m_raw);
        m_platform = platform::createPlatform();
        m_http = std::make_unique<core::QtHttpClient>(QStringLiteral("GitEase-test"));
        m_connections = std::make_unique<ui::Connections>(*m_platform, *m_settings, *m_http);
        // What one person had before profiles existed.
        m_settings->setGitHubLogin(QStringLiteral("ayse-home"));
        m_recent->add(m_dir.path());
        ui::PresenceTracker::install(*m_settings, qApp);
        ui::Profile::install(*m_settings, *m_connections, qApp);
        ui::Profile::instance().useProfiles(*m_store, *m_recent);
    }

    void cleanupTestCase()
    {
        core::GitIdentity::set({}, {});
        m_connections->gitHub().setLoginInUseElsewhere({});
    }

    void switchingChangesProjectsAccountAndName()
    {
        ui::Profile &profile = ui::Profile::instance();
        QCOMPARE(profile.profiles().size(), 1);
        const QString home = profile.activeId();
        QCOMPARE(m_settings->gitHubLogin(), QStringLiteral("ayse-home"));
        QCOMPARE(m_recent->existingEntries(), QStringList{QDir::cleanPath(m_dir.path())});
        profile.fillEmptyIdentity(QStringLiteral("Ayşe Yılmaz"), QStringLiteral("ayse@ev.example"));
        QCOMPARE(core::GitIdentity::name(), QStringLiteral("Ayşe Yılmaz"));

        const QString work = profile.createProfile(QStringLiteral("İş"), QStringLiteral("Ayşe Yılmaz"), QStringLiteral("ayse@is.example"));
        QSignalSpy switched(&profile, &ui::Profile::activeChanged);
        profile.activate(work);
        QCOMPARE(switched.size(), 1);
        QCOMPARE(profile.activeId(), work);
        QCOMPARE(core::GitIdentity::email(), QStringLiteral("ayse@is.example"));
        QVERIFY(m_settings->gitHubLogin().isEmpty());
        QVERIFY(m_recent->existingEntries().isEmpty());
        QCOMPARE(profile.gitHubLoginOf(home), QStringLiteral("ayse-home"));

        // The profile in use can't be deleted; another can, and takes its keys along.
        profile.removeProfile(work);
        QCOMPARE(profile.profiles().size(), 2);
        profile.activate(home);
        QCOMPARE(m_settings->gitHubLogin(), QStringLiteral("ayse-home"));
        QCOMPARE(core::GitIdentity::email(), QStringLiteral("ayse@ev.example"));
        profile.removeProfile(work);
        QCOMPARE(profile.profiles().size(), 1);
    }

    void aConnectionCanGiveTheNameAndEmail()
    {
        ui::Profile &profile = ui::Profile::instance();
        const QString id = profile.activeId();
        const app::ProfileRecord typed = profile.typedRecord(id);
        // What GitHub said about the account, as kept for the profile.
        m_store->setValue(id, QStringLiteral("github/name"), QStringLiteral("Ayşe GitHub"));
        m_store->setValue(id, QStringLiteral("github/email"), QStringLiteral("1+ayse@users.noreply.github.com"));
        profile.setIdentitySource(id, QStringLiteral("github"));
        QCOMPARE(profile.active().name, QStringLiteral("Ayşe GitHub"));
        QCOMPARE(core::GitIdentity::email(), QStringLiteral("1+ayse@users.noreply.github.com"));
        QCOMPARE(profile.typedRecord(id).name, typed.name); // the typed one is kept for later

        profile.setIdentitySource(id, QStringLiteral("custom"));
        QCOMPARE(core::GitIdentity::name(), typed.name);
        profile.setIdentitySource(id, QStringLiteral("github"));

        // Removing the connection goes back to what was typed.
        m_connections->gitHub().removeAccount();
        QCOMPARE(profile.identitySource(id), QStringLiteral("custom"));
        QCOMPARE(core::GitIdentity::name(), typed.name);
        m_settings->setGitHubLogin(QStringLiteral("ayse-home")); // as it was, for the pictures below
    }

    void aGitLabCanGiveTheNameAndEmailToo()
    {
        ui::Profile &profile = ui::Profile::instance();
        const QString id = profile.activeId();
        const app::ProfileRecord typed = profile.typedRecord(id);
        // What a GitLab said about the account, kept under that connection's own key.
        m_store->setValue(id, QStringLiteral("gitlab/git.studio.example/name"), QStringLiteral("Ayşe Stüdyo"));
        m_store->setValue(id, QStringLiteral("gitlab/git.studio.example/email"), QStringLiteral("7-ayse@users.noreply.git.studio.example"));
        profile.setIdentitySource(id, QStringLiteral("gitlab/git.studio.example"));
        QCOMPARE(profile.active().name, QStringLiteral("Ayşe Stüdyo"));
        QCOMPARE(core::GitIdentity::email(), QStringLiteral("7-ayse@users.noreply.git.studio.example"));
        // GitHub's are its own, apart.
        QVERIFY(profile.connectionIdentity(id, QStringLiteral("github")).first != QStringLiteral("Ayşe Stüdyo"));
        profile.setIdentitySource(id, QStringLiteral("custom"));
        QCOMPARE(core::GitIdentity::name(), typed.name);
    }

    void profilesMadeBeforeKindsAreWorkspaces()
    {
        ui::Profile &profile = ui::Profile::instance();
        QCOMPARE(profile.kindOf(profile.activeId()), core::ProfileKind::Workspace);
        QCOMPARE(m_connections->kind(), core::ProfileKind::Workspace);
    }

    void aProfileKindLimitsItsConnections()
    {
        ui::Profile &profile = ui::Profile::instance();
        const QString id = profile.activeId();
        // A GitLab profile has no GitHub: projects there are another profile's to sync.
        profile.setKind(id, core::ProfileKind::GitLab);
        QCOMPARE(m_connections->kind(), core::ProfileKind::GitLab);
        QVERIFY(!m_connections->allows(core::Host::gitHub()));
        QVERIFY(m_connections->forRemote(QStringLiteral("https://github.com/ada/book.git")) == nullptr);
        QVERIFY(!m_connections->sessions().contains(&m_connections->gitHub()));
        QVERIFY(m_connections->forHost(QStringLiteral("github.com"))); // still there, for the profile window
        // A GitHub profile has only GitHub.
        profile.setKind(id, core::ProfileKind::GitHub);
        QVERIFY(m_connections->forRemote(QStringLiteral("https://github.com/ada/book.git")));
        QVERIFY(!m_connections->allows(core::Host::forRemote(QStringLiteral("https://gitlab.com/ada/book.git"))));
        // The kind is the profile's own: another profile has its own.
        const QString other = profile.createProfile(QStringLiteral("Okul"), QStringLiteral("Ayşe"), QStringLiteral("ayse@okul.example"));
        QCOMPARE(profile.kindOf(other), core::ProfileKind::Workspace);
        profile.removeProfile(other);
        profile.setKind(id, core::ProfileKind::Workspace);
        QVERIFY(m_connections->allows(core::Host::forRemote(QStringLiteral("https://gitlab.com/ada/book.git"))));
    }

    void aProfileNotInUseKeepsItsOwnGitLabs()
    {
        ui::Profile &profile = ui::Profile::instance();
        const QString home = profile.activeId();
        const QString school = profile.createProfile(QStringLiteral("Okul"), QStringLiteral("Ayşe"), QStringLiteral("ayse@okul.example"));
        core::HostAccount user;
        user.id = 9;
        user.login = QStringLiteral("ayse-okul");
        user.noReplyAddress = QStringLiteral("9-ayse-okul@users.noreply.git.okul.example");
        const core::Host host = core::Host::gitLab(QUrl(QStringLiteral("https://git.okul.example")), QString());
        profile.connectGitLab(school, host, user);
        QCOMPARE(profile.gitLabServersOf(school).size(), 1);
        QCOMPARE(profile.gitLabLoginOf(school, host.id()), QStringLiteral("ayse-okul"));
        QCOMPARE(profile.connectionIdentity(school, QStringLiteral("gitlab/git.okul.example")).second, user.noReplyAddress);
        QVERIFY(m_connections->forHost(host.id()) == nullptr); // the profile in use is left as it was

        // In use, that profile's GitLab is one of the connections, signed in as its account.
        profile.activate(school);
        QCOMPARE(m_connections->gitLabs().size(), 1);
        QVERIFY(m_connections->forHost(host.id()));
        QCOMPARE(m_connections->forHost(host.id())->user().login, QStringLiteral("ayse-okul"));
        profile.activate(home);
        QVERIFY(m_connections->forHost(host.id()) == nullptr);

        profile.removeGitLabFor(school, host.id());
        QVERIFY(profile.gitLabServersOf(school).isEmpty());
        QVERIFY(profile.gitLabLoginOf(school, host.id()).isEmpty());
        profile.removeProfile(school);
    }

    void aProfileNotInUseHasItsOwnConnection()
    {
        ui::Profile &profile = ui::Profile::instance();
        const QString school = profile.createProfile(QStringLiteral("Okul"), QStringLiteral("Ayşe"), QStringLiteral("ayse@okul.example"));
        core::HostAccount user;
        user.id = 7;
        user.login = QStringLiteral("ayse-home"); // the same account as the home profile: its keychain entry stays
        user.name = QStringLiteral("Ayşe Okul");
        user.noReplyAddress = QStringLiteral("7+ayse-home@users.noreply.github.com"); // as GitHubApi::parseUser sets it
        profile.connectGitHub(school, user);
        QVERIFY(profile.isGitHubSignedIn(school));
        QCOMPARE(profile.connectionIdentity(school, QStringLiteral("github")).second, QStringLiteral("7+ayse-home@users.noreply.github.com"));
        QCOMPARE(m_settings->gitHubLogin(), QStringLiteral("ayse-home")); // the profile in use is untouched

        profile.signOutGitHub(school);
        QVERIFY(!profile.isGitHubSignedIn(school));
        QCOMPARE(profile.gitHubLoginOf(school), QStringLiteral("ayse-home")); // remembered for "Sign in again"
        profile.removeGitHub(school);
        QVERIFY(profile.gitHubLoginOf(school).isEmpty());
        profile.removeProfile(school);
    }

    void pickerAndDialogDraw()
    {
        ui::Profile &profile = ui::Profile::instance();
        if (profile.profiles().size() < 3) {
            profile.createProfile(QStringLiteral("Work"), QStringLiteral("Ada Lovelace"), QStringLiteral("ada@work.example"));
            profile.createProfile(QStringLiteral("School"), QStringLiteral("Ada Lovelace"), QStringLiteral("ada@school.example"));
        }
        m_store->setValue(profile.activeId(), QStringLiteral("github/name"), QStringLiteral("Ayşe GitHub"));
        m_store->setValue(profile.activeId(), QStringLiteral("github/email"), QStringLiteral("ayse@github.example"));
        profile.setIdentitySource(profile.activeId(), QStringLiteral("github"));
        ui::ProfilePickerPage picker;
        picker.setAttribute(Qt::WA_DontShowOnScreen);
        picker.resize(1280, 800);
        picker.refresh(true);
        picker.show();
        QTest::qWait(100);
        QSignalSpy chosen(&picker, &ui::ProfilePickerPage::chosen);
        ui::ProfileDialog dialog(m_connections->gitHub(), profile.activeId());
        dialog.setAttribute(Qt::WA_DontShowOnScreen);
        dialog.show();
        QTest::qWait(100);
        const QString shots = qEnvironmentVariable("GITEASE_SHOTS");
        if (!shots.isEmpty()) {
            picker.grab().save(QDir(shots).filePath(QStringLiteral("profile-picker.png")));
            picker.resize(1512, 900);
            QTest::qWait(50);
            picker.grab().save(QDir(shots).filePath(QStringLiteral("profile-picker-small.png")));
            dialog.grab().save(QDir(shots).filePath(QStringLiteral("profile-dialog.png")));
            if (auto *scroll = dialog.findChild<QScrollArea *>())
                scroll->widget()->grab().save(QDir(shots).filePath(QStringLiteral("profile-dialog-full.png")));
            ui::WelcomePage welcome(m_connections->gitHub());
            welcome.setAttribute(Qt::WA_DontShowOnScreen);
            welcome.resize(1512, 900);
            welcome.show();
            QTest::qWait(100);
            welcome.grab().save(QDir(shots).filePath(QStringLiteral("welcome.png")));
            // A new profile in each kind: Workspace (typed), GitHub and GitLab (one account each).
            for (int kind = 0; kind < 3; ++kind) {
                ui::ProfileDialog made(m_connections->gitHub(), QString());
                made.setAttribute(Qt::WA_DontShowOnScreen);
                made.show();
                if (auto *kinds = made.findChild<QComboBox *>())
                    kinds->setCurrentIndex(kind);
                QTest::qWait(100);
                if (auto *scroll = made.findChild<QScrollArea *>())
                    scroll->widget()->grab().save(QDir(shots).filePath(QStringLiteral("profile-new-%1.png").arg(kind)));
                made.reject();
            }
            for (const app::ProfileRecord &other : profile.profiles()) {
                if (other.id == profile.activeId())
                    continue;
                ui::ProfileDialog another(m_connections->gitHub(), other.id);
                another.setAttribute(Qt::WA_DontShowOnScreen);
                another.show();
                QTest::qWait(100);
                another.grab().save(QDir(shots).filePath(QStringLiteral("profile-other.png")));
                if (auto *scroll = another.findChild<QScrollArea *>())
                    scroll->widget()->grab().save(QDir(shots).filePath(QStringLiteral("profile-other-full.png")));
                break;
            }
            ui::ProfileDialog fresh(m_connections->gitHub(), QString());
            fresh.setAttribute(Qt::WA_DontShowOnScreen);
            fresh.show();
            QTest::qWait(100);
            fresh.grab().save(QDir(shots).filePath(QStringLiteral("profile-new.png")));
        }
    }

private:
    QTemporaryDir m_dir;
    std::unique_ptr<QSettings> m_raw;
    std::unique_ptr<app::AppSettings> m_settings;
    std::unique_ptr<app::RecentReposStore> m_recent;
    std::unique_ptr<app::ProfileStore> m_store;
    std::unique_ptr<platform::IPlatform> m_platform;
    std::unique_ptr<core::QtHttpClient> m_http;
    std::unique_ptr<ui::Connections> m_connections;
    std::unique_ptr<ui::ThemeController> m_theme;
};

QTEST_MAIN(TestProfiles)
#include "tst_profiles.moc"
