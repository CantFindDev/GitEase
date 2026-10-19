#include "core/model/LineUp.h"
#include "core/local/ProjectConfig.h"
#include "core/local/SharedRecords.h"
#include "core/model/Coordination.h"
#include "core/notes/Notes.h"
#include "core/model/Servers.h"
#include "core/github/DeviceFlow.h"
#include "core/github/GitHub.h"
#include "core/host/GitLabApi.h"
#include "core/host/Host.h"
#include "core/process/CredentialChannel.h"
#include "core/process/GitCredentials.h"
#include "core/safety/SafetyPoints.h"
#include "core/service/GitService.h"
#include "core/service/OperationQueue.h"
#include "core/service/RepositoryState.h"
#include "platform/IPlatform.h"
#include "support/OperationTracker.h"
#include "support/TempRepo.h"

#include <QDir>
#include <QPointer>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QProcess>
#include <QFile>
#include <QFileInfo>
#include <QDateTime>
#include <QTest>
#include <QDeadlineTimer>
#include <QtConcurrent>
#include <QTimer>

#include <algorithm>
#include <memory>

using namespace gitease;
using namespace gitease::core;
using gitease::test::TempRepo;
using gitease::test::track;

namespace {

// Answers web requests from a function instead of the internet.
class FakeHttp final : public IHttpClient {
public:
    std::function<HttpResponse(const HttpRequest &)> answer;
    QList<HttpRequest> requests;

    void send(const HttpRequest &request, QObject *context, std::function<void(const HttpResponse &)> onResponse) override
    {
        requests.append(request);
        const HttpResponse response = answer(request);
        QPointer<QObject> guard(context);
        QTimer::singleShot(0, [guard, onResponse, response] {
            if (guard)
                onResponse(response);
        });
    }
};

HttpResponse json(int status, const QByteArray &body)
{
    return {status, body, {}};
}

} // namespace

class TestOnline : public QObject {
    Q_OBJECT
private slots:
    void initTestCase()
    {
        QVERIFY2(!TempRepo::gitPath().isEmpty(), "git must be installed to run these tests");
        QVERIFY(m_configDir.isValid());
        qputenv("GIT_CONFIG_GLOBAL", m_configDir.filePath(QStringLiteral("gitconfig")).toUtf8());
        qputenv("GIT_CONFIG_NOSYSTEM", "1");
        m_platform = platform::createPlatform();
    }

    // ---- Sign-in (device flow) ----

    void deviceFlowWaitsSlowsDownAndSucceeds()
    {
        FakeHttp http;
        int polls = 0;
        http.answer = [&](const HttpRequest &request) {
            if (request.url.path() == QLatin1StringView("/login/device/code"))
                return json(200, "{\"device_code\":\"dev123\",\"user_code\":\"ABCD-1234\",\"verification_uri\":\"https://github.com/login/device\",\"interval\":5,\"expires_in\":900}");
            ++polls;
            if (polls == 1)
                return json(200, "{\"error\":\"authorization_pending\"}");
            if (polls == 2)
                return json(200, "{\"error\":\"slow_down\",\"interval\":10}");
            return json(200, "{\"access_token\":\"gho_secret\",\"token_type\":\"bearer\",\"scope\":\"repo\"}");
        };
        DeviceFlow flow(http, Host::gitHub());
        QList<int> waits;
        flow.setScheduler([&](int milliseconds, QObject *context, std::function<void()> callback) {
            waits.append(milliseconds);
            QTimer::singleShot(0, context, std::move(callback));
        });
        QSignalSpy code(&flow, &DeviceFlow::codeReady);
        QSignalSpy done(&flow, &DeviceFlow::succeeded);
        flow.start();
        QTRY_COMPARE(done.size(), 1);
        QCOMPARE(code.size(), 1);
        QCOMPARE(code.first().at(0).toString(), QStringLiteral("ABCD-1234"));
        const HostToken token = done.first().at(0).value<HostToken>();
        QCOMPARE(token.access, QStringLiteral("gho_secret"));
        QVERIFY(!token.expiresAt.isValid());
        QCOMPARE(token.serialize(), QByteArray("gho_secret")); // kept in the keychain as GitHub sign-ins always were
        QCOMPARE(waits, (QList<int>{5000, 5000, 10000}));
        QVERIFY(http.requests.last().body.contains("grant_type=urn%3Aietf%3Aparams%3Aoauth%3Agrant-type%3Adevice_code"));
        QVERIFY(http.requests.first().body.contains("client_id=Ov23li8UvhLBFTBg8CFL"));
        QCOMPARE(http.requests.first().url.host(), QStringLiteral("github.com"));
    }

    void gitLabSignInGivesARenewableToken()
    {
        FakeHttp http;
        http.answer = [&](const HttpRequest &request) {
            if (request.url.path() == QLatin1StringView("/oauth/authorize_device"))
                return json(200, "{\"device_code\":\"d\",\"user_code\":\"CODE\",\"verification_uri\":\"https://git.studio.example/oauth/device\",\"interval\":1}");
            if (request.body.contains("grant_type=refresh_token"))
                return request.body.contains("refresh_token=r1") ? json(200, "{\"access_token\":\"a2\",\"refresh_token\":\"r2\",\"expires_in\":7200}")
                                                                : json(400, "{\"error\":\"invalid_grant\"}");
            return json(200, "{\"access_token\":\"a1\",\"refresh_token\":\"r1\",\"expires_in\":7200,\"token_type\":\"Bearer\"}");
        };
        const Host host = Host::gitLab(QUrl(QStringLiteral("git.studio.example/some/path")), QStringLiteral("app"));
        QCOMPARE(host.address(), QUrl(QStringLiteral("https://git.studio.example")));
        QCOMPARE(host.displayName(), QStringLiteral("git.studio.example"));
        QCOMPARE(host.gitUserName(QStringLiteral("ada")), QStringLiteral("oauth2"));
        DeviceFlow flow(http, host);
        flow.setScheduler([](int, QObject *context, std::function<void()> callback) { QTimer::singleShot(0, context, std::move(callback)); });
        QSignalSpy done(&flow, &DeviceFlow::succeeded);
        flow.start();
        QTRY_COMPARE(done.size(), 1);
        const HostToken token = done.first().at(0).value<HostToken>();
        QCOMPARE(token.access, QStringLiteral("a1"));
        QCOMPARE(token.refresh, QStringLiteral("r1"));
        QVERIFY(token.expiresAt.isValid());
        QVERIFY(!token.needsRenewal(QDateTime::currentDateTimeUtc()));
        QVERIFY(token.needsRenewal(QDateTime::currentDateTimeUtc().addSecs(7200 - 60)));
        QCOMPARE(HostToken::parse(token.serialize()), token);
        QCOMPARE(http.requests.last().url.toString(), QStringLiteral("https://git.studio.example/oauth/token"));

        HostToken renewed;
        HostError problem;
        bool answered = false;
        QObject context;
        host.renew(http, token, &context, [&](const HostToken &fresh, const HostError &error) {
            renewed = fresh;
            problem = error;
            answered = true;
        });
        QTRY_VERIFY(answered);
        QVERIFY(!problem.isError());
        QCOMPARE(renewed.access, QStringLiteral("a2"));
        QCOMPARE(renewed.refresh, QStringLiteral("r2"));

        answered = false;
        host.renew(http, renewed, &context, [&](const HostToken &, const HostError &error) {
            problem = error;
            answered = true;
        });
        QTRY_VERIFY(answered);
        QCOMPARE(problem.kind, HostError::Kind::SignedOut);
    }

    void gitLabAnswers()
    {
        const HostAccount user = GitLabApi::parseUser("{\"id\":7,\"username\":\"ada\",\"name\":\"Ada\",\"email\":\"ada@x\",\"commit_email\":\"\",\"avatar_url\":\"https://a/7.png\"}",
                                                      QStringLiteral("gitlab.com"));
        QCOMPARE(user.login, QStringLiteral("ada"));
        QCOMPARE(user.email, QStringLiteral("ada@x"));
        QCOMPARE(user.noReplyEmail(), QStringLiteral("7-ada@users.noreply.gitlab.com"));
        const QList<HostRepository> projects = GitLabApi::parseRepositories(
            "[{\"name\":\"Book\",\"path_with_namespace\":\"studio/art/book\",\"visibility\":\"internal\",\"http_url_to_repo\":\"https://gitlab.com/studio/art/book.git\",\"last_activity_at\":\"2026-09-01T10:00:00.000Z\"},{\"name\":\"broken\"}]");
        QCOMPARE(projects.size(), 1);
        QCOMPARE(projects.first().fullName, QStringLiteral("studio/art/book"));
        QVERIFY(projects.first().isPrivate);
        QVERIFY(projects.first().pushedAt.isValid());
        QCOMPARE(GitLabApi::errorFrom(json(400, "{\"message\":{\"name\":[\"has already been taken\"]}}")).kind, HostError::Kind::NameTaken);
        QCOMPARE(GitLabApi::errorFrom(json(401, "{\"message\":\"401 Unauthorized\"}")).kind, HostError::Kind::SignedOut);

        const Host gitlab = Host::gitLab(QUrl(QStringLiteral("https://gitlab.com")), QString());
        QVERIFY(!gitlab.hasDeviceSignIn());
        QCOMPARE(gitlab.displayName(), QStringLiteral("GitLab"));
        QCOMPARE(gitlab.repositoryFromUrl(QStringLiteral("https://gitlab.com/studio/art/book.git")), QStringLiteral("studio/art/book"));
        QCOMPARE(gitlab.repositoryFromUrl(QStringLiteral("git@gitlab.com:studio/book.git")), QStringLiteral("studio/book"));
        QVERIFY(gitlab.repositoryFromUrl(QStringLiteral("https://github.com/studio/book.git")).isEmpty());
        QVERIFY(gitlab.owns(QStringLiteral("https://gitlab.com/studio/book.git")));
        QVERIFY(!gitlab.owns(QStringLiteral("git@gitlab.com:studio/book.git")));
        QCOMPARE(Host::gitHub().repositoryFromUrl(QStringLiteral("https://github.com/ada/book.git")), QStringLiteral("ada/book"));

        // A project on a host the profile isn't connected to: which one to sign in to.
        const Host onGitLab = Host::forRemote(QStringLiteral("https://GitLab.com/studio/book.git"));
        QCOMPARE(onGitLab.kind(), HostKind::GitLab);
        QCOMPARE(onGitLab.id(), QStringLiteral("gitlab.com"));
        QVERIFY(onGitLab.hasDeviceSignIn());
        QVERIFY(Host::isKnownSite(QStringLiteral("https://gitlab.com/studio/book.git")));
        QCOMPARE(Host::forRemote(QStringLiteral("https://github.com/ada/book.git")).kind(), HostKind::GitHub);
        const Host own = Host::forRemote(QStringLiteral("https://ada@git.studio.example:8443/art/book.git"));
        QCOMPARE(own.kind(), HostKind::GitLab);
        QCOMPARE(own.id(), QStringLiteral("git.studio.example:8443")); // its port is part of its name
        QCOMPARE(own.address().port(), 8443);
        QVERIFY(!own.hasDeviceSignIn());
        QVERIFY(own.owns(QStringLiteral("https://git.studio.example:8443/art/book.git")));
        QVERIFY(!Host::isKnownSite(QStringLiteral("https://git.studio.example/art/book.git")));
        QVERIFY(!Host::forRemote(QStringLiteral("git@gitlab.com:studio/book.git")).isValid());
        QVERIFY(!Host::forRemote(QString()).isValid());
    }

    void aPlainGitServerOnlySyncs()
    {
        const Host server = Host::gitServer(QUrl(QStringLiteral("https://git.studio.example:3000/ada/book.git")));
        QCOMPARE(server.kind(), HostKind::GitServer);
        QCOMPARE(server.id(), QStringLiteral("git.studio.example:3000"));
        QVERIFY(!server.hasApi());
        QVERIFY(!server.hasDeviceSignIn());
        FakeHttp http;
        QVERIFY(!server.api(http, QStringLiteral("secret")));
        QCOMPARE(server.gitUserName(QStringLiteral("ada")), QStringLiteral("ada")); // git sends the typed user name
        QCOMPARE(server.iconName(), QStringLiteral("server"));
        QVERIFY(server.keychainService() != Host::gitLab(server.address(), {}).keychainService());
        QVERIFY(server.owns(QStringLiteral("https://git.studio.example:3000/ada/book.git")));
        // Kept in a profile's server list and read back as what it is; GitLabs kept before still read.
        QCOMPARE(Host::fromStored(server.stored()).kind(), HostKind::GitServer);
        QCOMPARE(Host::fromStored(server.stored()).address().port(), 3000);
        const Host older = Host::fromStored(QStringLiteral("https://git.okul.example|app-id"));
        QCOMPARE(older.kind(), HostKind::GitLab);
        QCOMPARE(older.clientId(), QStringLiteral("app-id"));
        QCOMPARE(Host::fromStored(older.stored()), older);
        // Only a Workspace has one: a single GitHub or GitLab account never does.
        QVERIFY(server.allowedFor(ProfileKind::Workspace, {}));
        QVERIFY(!server.allowedFor(ProfileKind::GitLab, {}));
        QVERIFY(!server.allowedFor(ProfileKind::GitHub, {}));
    }

    void aGitHubEnterpriseServerIsAGitHubOfItsOwn()
    {
        const Host server = Host::gitHubServer(QUrl(QStringLiteral("git.company.example")), QString());
        QCOMPARE(server.kind(), HostKind::GitHub);
        QVERIFY(!server.isGitHubCom());
        QVERIFY(Host::gitHub().isGitHubCom());
        QCOMPARE(server.displayName(), QStringLiteral("git.company.example"));
        QCOMPARE(server.settingsKey(), QStringLiteral("gitlab/git.company.example")); // a server of its own
        QCOMPARE(Host::gitHub().settingsKey(), QStringLiteral("github"));
        QVERIFY(server.keychainService() != Host::gitHub().keychainService());
        QVERIFY(!server.hasDeviceSignIn()); // no GitEase application there: an access token
        QVERIFY(server.accessTokenPage().toString().startsWith(QStringLiteral("https://git.company.example/settings/tokens/new")));
        QCOMPARE(server.repositoryFromUrl(QStringLiteral("https://git.company.example/art/book.git")), QStringLiteral("art/book"));
        QCOMPARE(Host::fromStored(server.stored()), server);
        QVERIFY(Host::fromStored(server.stored()).isValid());
        // Its API is at /api/v3 on the server itself, and its private addresses carry its name.
        FakeHttp http;
        http.answer = [](const HttpRequest &) { return json(200, "{\"id\":5,\"login\":\"ada\",\"email\":\"ada@company.example\"}"); };
        QSignalSpy done(this, &QObject::objectNameChanged);
        HostAccount account;
        server.api(http, QStringLiteral("token"))->fetchUser(this, [this, &account](const HostAccount &user, const HostError &) {
            account = user;
            setObjectName(QStringLiteral("answered"));
        });
        QVERIFY(done.wait());
        setObjectName(QString());
        QCOMPARE(http.requests.first().url.toString(), QStringLiteral("https://git.company.example/api/v3/user"));
        QCOMPARE(account.noReplyAddress, QStringLiteral("5+ada@users.noreply.git.company.example"));
        // A GitHub profile is github.com's one account; a Workspace takes any.
        QVERIFY(!server.allowedFor(ProfileKind::GitHub, {}));
        QVERIFY(!server.allowedFor(ProfileKind::GitLab, {}));
        QVERIFY(server.allowedFor(ProfileKind::Workspace, {}));
    }

    void aServerCanBeDeclined()
    {
        QTemporaryDir folder;
        QVERIFY(folder.isValid());
        const QString local = folder.filePath(QStringLiteral("gitease"));
        QVERIFY(declinedServers(local).isEmpty());
        QVERIFY(declineServer(local, QStringLiteral("Git.Studio.Example")));
        QVERIFY(declineServer(local, QStringLiteral("git.studio.example"))); // once is enough
        QCOMPARE(declinedServers(local), QStringList{QStringLiteral("git.studio.example")});
        QVERIFY(!declineServer(QString(), QStringLiteral("git.studio.example")));
    }

    void aProfileKindDecidesWhereItSignsIn()
    {
        QCOMPARE(profileKindFromName(profileKindName(ProfileKind::GitHub)), ProfileKind::GitHub);
        QCOMPARE(profileKindFromName(profileKindName(ProfileKind::GitLab)), ProfileKind::GitLab);
        QCOMPARE(profileKindFromName(QString()), ProfileKind::Workspace); // made before kinds existed
        const Host gitHub = Host::gitHub();
        const Host gitLabCom = Host::forRemote(QStringLiteral("https://gitlab.com/studio/book.git"));
        const Host own = Host::gitLab(QUrl(QStringLiteral("https://git.studio.example")), QString());
        // A Workspace signs in anywhere.
        QVERIFY(gitHub.allowedFor(ProfileKind::Workspace, {gitLabCom.id()}));
        QVERIFY(own.allowedFor(ProfileKind::Workspace, {gitLabCom.id()}));
        // A GitHub profile only on GitHub.
        QVERIFY(gitHub.allowedFor(ProfileKind::GitHub, {}));
        QVERIFY(!gitLabCom.allowedFor(ProfileKind::GitHub, {}));
        // A GitLab profile on any GitLab while it has none, then only on its own one.
        QVERIFY(!gitHub.allowedFor(ProfileKind::GitLab, {}));
        QVERIFY(own.allowedFor(ProfileKind::GitLab, {}));
        QVERIFY(gitLabCom.allowedFor(ProfileKind::GitLab, {QStringLiteral("GitLab.com")}));
        QVERIFY(!own.allowedFor(ProfileKind::GitLab, {gitLabCom.id()}));
        QVERIFY(!Host().allowedFor(ProfileKind::Workspace, {}));
    }

    void deviceFlowFailures_data()
    {
        QTest::addColumn<QByteArray>("pollAnswer");
        QTest::addColumn<int>("failure");
        QTest::newRow("denied") << QByteArray("{\"error\":\"access_denied\"}") << int(DeviceFlow::Failure::Denied);
        QTest::newRow("expired") << QByteArray("{\"error\":\"expired_token\"}") << int(DeviceFlow::Failure::Expired);
        QTest::newRow("disabled") << QByteArray("{\"error\":\"device_flow_disabled\"}") << int(DeviceFlow::Failure::Other);
        QTest::newRow("offline") << QByteArray() << int(DeviceFlow::Failure::Offline);
    }

    void deviceFlowFailures()
    {
        QFETCH(QByteArray, pollAnswer);
        QFETCH(int, failure);
        FakeHttp http;
        int polls = 0;
        http.answer = [&](const HttpRequest &request) {
            if (request.url.path() == QLatin1StringView("/login/device/code"))
                return json(200, "{\"device_code\":\"d\",\"user_code\":\"C\",\"interval\":1}");
            ++polls;
            return pollAnswer.isEmpty() ? HttpResponse{0, {}, QStringLiteral("Host not found")} : json(200, pollAnswer);
        };
        DeviceFlow flow(http, Host::gitHub());
        flow.setScheduler([](int, QObject *context, std::function<void()> callback) { QTimer::singleShot(0, context, std::move(callback)); });
        QSignalSpy failed(&flow, &DeviceFlow::failed);
        flow.start();
        QTRY_COMPARE(failed.size(), 1);
        QCOMPARE(int(failed.first().at(0).value<DeviceFlow::Failure>()), failure);
        if (pollAnswer.isEmpty())
            QCOMPARE(polls, 4); // a few network hiccups are tolerated before giving up
        QVERIFY(!flow.isRunning());
    }

    void cancelledFlowIgnoresLateAnswers()
    {
        FakeHttp http;
        http.answer = [](const HttpRequest &) { return json(200, "{\"access_token\":\"late\"}"); };
        DeviceFlow flow(http, Host::gitHub());
        QSignalSpy done(&flow, &DeviceFlow::succeeded);
        QSignalSpy failed(&flow, &DeviceFlow::failed);
        flow.start();
        flow.cancel();
        QTest::qWait(50);
        QCOMPARE(done.size(), 0);
        QCOMPARE(failed.size(), 0);
    }

    // ---- GitHub API answers ----

    void gitHubParsing()
    {
        const HostAccount user = GitHubApi::parseUser("{\"login\":\"ada\",\"id\":42,\"name\":\"Ada Lovelace\",\"email\":null,\"avatar_url\":\"https://a/u/42?v=4\"}");
        QCOMPARE(user.login, QStringLiteral("ada"));
        QCOMPARE(user.name, QStringLiteral("Ada Lovelace"));
        QVERIFY(user.email.isEmpty());
        QCOMPARE(user.noReplyEmail(), QStringLiteral("42+ada@users.noreply.github.com"));
        QCOMPARE(GitHubApi::repositoryFromUrl(QStringLiteral("https://github.com/ada/book.git")), QStringLiteral("ada/book"));
        QCOMPARE(GitHubApi::repositoryFromUrl(QStringLiteral("git@github.com:ada/my.book")), QStringLiteral("ada/my.book"));
        QCOMPARE(GitHubApi::repositoryFromUrl(QStringLiteral("https://ada@GitHub.com/ada/book/")), QStringLiteral("ada/book"));
        QVERIFY(GitHubApi::repositoryFromUrl(QStringLiteral("https://gitlab.com/ada/book.git")).isEmpty());
        QVERIFY(GitHubApi::repositoryFromUrl(QStringLiteral("https://github.com/ada")).isEmpty());

        QCOMPARE(GitHubApi::parsePrimaryEmail("[{\"email\":\"old@x\",\"primary\":false,\"verified\":true},{\"email\":\"ada@x\",\"primary\":true,\"verified\":true}]"),
                 QStringLiteral("ada@x"));

        const QList<HostRepository> repositories = GitHubApi::parseRepositories(
            "[{\"name\":\"book\",\"full_name\":\"ada/book\",\"private\":true,\"clone_url\":\"https://github.com/ada/book.git\",\"pushed_at\":\"2026-09-01T10:00:00Z\"},                 {\"name\":\"broken\"}]");
        QCOMPARE(repositories.size(), 1);
        QCOMPARE(repositories.first().fullName, QStringLiteral("ada/book"));
        QVERIFY(repositories.first().isPrivate);
        QVERIFY(repositories.first().pushedAt.isValid());

        QCOMPARE(GitHubApi::errorFrom(json(422, "{\"message\":\"Repository creation failed.\",\"errors\":[{\"message\":\"name already exists on this account\"}]}")).kind,
                 HostError::Kind::NameTaken);
        QCOMPARE(GitHubApi::errorFrom(json(401, "{\"message\":\"Bad credentials\"}")).kind, HostError::Kind::SignedOut);
        QCOMPARE(GitHubApi::errorFrom(HttpResponse{0, {}, QStringLiteral("offline")}).kind, HostError::Kind::Offline);
        QVERIFY(!GitHubApi::errorFrom(json(201, "{}")).isError());
    }

    void fetchUserAsksForThePrimaryEmail()
    {
        FakeHttp http;
        http.answer = [](const HttpRequest &request) {
            if (request.url.path() == QLatin1StringView("/user/emails"))
                return json(200, "[{\"email\":\"ada@x\",\"primary\":true,\"verified\":true}]");
            return json(200, "{\"login\":\"ada\",\"id\":1}");
        };
        HostAccount result;
        bool called = false;
        QObject context;
        GitHubApi(http, QStringLiteral("tok")).fetchUser(&context, [&](const HostAccount &user, const HostError &error) {
            QVERIFY(!error.isError());
            result = user;
            called = true;
        });
        QTRY_VERIFY(called);
        QCOMPARE(result.email, QStringLiteral("ada@x"));
        QCOMPARE(http.requests.first().headers.contains(std::pair<QByteArray, QByteArray>("Authorization", "Bearer tok")), true);
    }

    // ---- Giving git the sign-in ----

    void theRunningAppHandsOutTheTokenOnlyForItsKey()
    {
        CredentialChannel &channel = CredentialChannel::instance();
        QVERIFY(channel.listen());
        channel.setToken(QStringLiteral("github.com"), QStringLiteral("gho_secret"));
        // The helper asks from its own process; here from another thread, so this one can answer.
        const auto ask = [&channel](const QByteArray &key) {
            auto future = QtConcurrent::run([name = channel.serverName(), key] { return CredentialChannel::request(name, key, QStringLiteral("github.com"), 2000); });
            QDeadlineTimer deadline(5000);
            while (!future.isFinished() && !deadline.hasExpired())
                QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
            return future.result();
        };
        QCOMPARE(ask(channel.key()), std::optional<QString>(QStringLiteral("gho_secret")));
        QVERIFY(!ask(QByteArray("not the key")));
        channel.setToken(QStringLiteral("gitlab.com"), QStringLiteral("glpat_other"));
        auto other = QtConcurrent::run([name = channel.serverName(), key = channel.key()] {
            return CredentialChannel::request(name, key, QStringLiteral("gitlab.com"), 2000);
        });
        QDeadlineTimer otherDone(5000);
        while (!other.isFinished() && !otherDone.hasExpired())
            QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        QCOMPARE(other.result(), std::optional<QString>(QStringLiteral("glpat_other"))); // each host its own
        channel.setToken(QStringLiteral("gitlab.com"), {});
        channel.setToken(QStringLiteral("github.com"), {});
        QVERIFY(!ask(channel.key()));
        QVERIFY(!CredentialChannel::request(QStringLiteral("gitease-askpass-nobody"), channel.key(), QStringLiteral("github.com"), 300));
        // While the keychain is still being read, a helper waits for that answer instead of reading
        // the keychain itself (a second macOS question).
        channel.setWaiting(QStringLiteral("github.com"));
        auto waiting = QtConcurrent::run([name = channel.serverName(), key = channel.key()] {
            return CredentialChannel::request(name, key, QStringLiteral("github.com"), 5000);
        });
        QDeadlineTimer held(300);
        while (!held.hasExpired())
            QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        QVERIFY(!waiting.isFinished());
        channel.setToken(QStringLiteral("github.com"), QStringLiteral("gho_later"));
        QDeadlineTimer done(5000);
        while (!waiting.isFinished() && !done.hasExpired())
            QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        QCOMPARE(waiting.result(), std::optional<QString>(QStringLiteral("gho_later")));
        channel.setToken(QStringLiteral("github.com"), {});
        // Git's children learn where to ask, never the token itself.
        GitCredentials::setAskPassProgram(QStringLiteral("/bin/gitease"));
        GitCredentials::setGitHubLogin(QStringLiteral("ada"));
        const QMap<QString, QString> environment = GitCredentials::environment();
        QCOMPARE(environment.value(QString::fromLatin1(CredentialChannel::kServerVariable)), channel.serverName());
        QVERIFY(!QStringList(environment.values()).join(QLatin1Char(' ')).contains(QStringLiteral("gho_secret")));
        GitCredentials::setGitHubLogin({});
    }

    void signedOutGitCannotAskForAGitHubPassword()
    {
        GitCredentials::setAskPassProgram(QStringLiteral("/bin/gitease"));
        GitCredentials::setGitHubLogin({});
        QCOMPARE(GitCredentials::configArguments(), (QStringList{QStringLiteral("-c"), QStringLiteral("credential.https://github.com.helper=")}));
        QCOMPARE(GitCredentials::environment().value(QStringLiteral("GIT_TERMINAL_PROMPT")), QStringLiteral("0"));
        QVERIFY(GitCredentials::needsSignIn(QStringLiteral("https://github.com/ada/art.git")));
        QVERIFY(!GitCredentials::needsSignIn(QStringLiteral("git@github.com:ada/art.git")));
        QVERIFY(!GitCredentials::needsSignIn(QStringLiteral("https://gitlab.com/ada/art.git")));
        QVERIFY(!GitCredentials::needsSignIn(QString()));
        GitCredentials::setGitHubLogin(QStringLiteral("ada"));
        QVERIFY(!GitCredentials::needsSignIn(QStringLiteral("https://github.com/ada/art.git")));
        GitCredentials::setGitHubLogin({});
    }

    void credentialAnswers()
    {
        const QList<GitCredentials::Account> accounts{{QStringLiteral("github.com"), QStringLiteral("ada"), QStringLiteral("ada")},
                                                      {QStringLiteral("git.studio.example"), QStringLiteral("oauth2"), QStringLiteral("ada")}};
        QCOMPARE(GitCredentials::parseAccounts(GitCredentials::accountsValue(accounts)), accounts);
        const auto token = [](const GitCredentials::Account &account) -> std::optional<QString> {
            return account.host == QLatin1StringView("github.com") ? QStringLiteral("gho_secret") : QStringLiteral("gl_secret");
        };
        QCOMPARE(GitCredentials::answer(QStringLiteral("Username for 'https://github.com': "), accounts, token),
                 std::optional<QString>(QStringLiteral("ada")));
        QCOMPARE(GitCredentials::answer(QStringLiteral("Password for 'https://ada@github.com': "), accounts, token),
                 std::optional<QString>(QStringLiteral("gho_secret")));
        // A GitLab: the user name is oauth2 and the token is that host's own.
        QCOMPARE(GitCredentials::answer(QStringLiteral("Username for 'https://git.studio.example': "), accounts, token),
                 std::optional<QString>(QStringLiteral("oauth2")));
        QCOMPARE(GitCredentials::answer(QStringLiteral("Password for 'https://oauth2@git.studio.example': "), accounts, token),
                 std::optional<QString>(QStringLiteral("gl_secret")));
        // Never for other servers, other accounts, or when signed out.
        QVERIFY(!GitCredentials::answer(QStringLiteral("Password for 'https://ada@gitlab.com': "), accounts, token));
        QVERIFY(!GitCredentials::answer(QStringLiteral("Password for 'https://bob@github.com': "), accounts, token));
        // git-lfs asks with double quotes.
        QCOMPARE(GitCredentials::answer(QStringLiteral("Username for \"https://github.com\""), accounts, token),
                 std::optional<QString>(QStringLiteral("ada")));
        QVERIFY(!GitCredentials::answer(QStringLiteral("Password for \"https://bob@github.com\""), accounts, token));
        QVERIFY(!GitCredentials::answer(QStringLiteral("Password for 'http://github.com': "), accounts, token));
        QVERIFY(!GitCredentials::answer(QStringLiteral("Password for 'https://github.com': "), {}, token));
        QVERIFY(!GitCredentials::answer(QStringLiteral("Are you sure you want to continue connecting (yes/no)?"), accounts, token));
    }

    void aServerCanBeReachedHoweverItIs()
    {
        // Typed without http(s)://: https is assumed, for names, IP addresses and ports alike.
        for (const QString &typed : {QStringLiteral("192.168.1.10:3000"), QStringLiteral("localhost:3000"), QStringLiteral("my-nas"),
                                     QStringLiteral("git.example.com/team")}) {
            const Host host = Host::gitServer(Host::addressFrom(typed));
            QVERIFY2(host.isValid(), qPrintable(typed));
            QCOMPARE(host.address().scheme(), QStringLiteral("https"));
            QVERIFY(!host.isPlainHttp());
        }
        QCOMPARE(Host::gitServer(Host::addressFrom(QStringLiteral("192.168.1.10:3000"))).id(), QStringLiteral("192.168.1.10:3000"));
        QCOMPARE(Host::gitServer(Host::addressFrom(QStringLiteral("localhost:3000"))).id(), QStringLiteral("localhost:3000"));
        QCOMPARE(Host::gitServer(Host::addressFrom(QStringLiteral("my-nas"))).id(), QStringLiteral("my-nas"));
        // The usual port is no part of the name; another port is, so two servers on one machine stay apart.
        QCOMPARE(Host::gitServer(Host::addressFrom(QStringLiteral("https://git.example.com:443"))).id(), QStringLiteral("git.example.com"));
        QVERIFY(Host::gitServer(Host::addressFrom(QStringLiteral("10.0.0.5:3000"))).id()
                != Host::gitServer(Host::addressFrom(QStringLiteral("10.0.0.5:8443"))).id());
        // Plain http when the address says so; it owns only http addresses with that port.
        const Host plain = Host::gitServer(Host::addressFrom(QStringLiteral("http://my-nas:3000")));
        QVERIFY(plain.isPlainHttp());
        QCOMPARE(plain.id(), QStringLiteral("my-nas:3000"));
        QVERIFY(plain.owns(QStringLiteral("http://my-nas:3000/ada/book.git")));
        QVERIFY(!plain.owns(QStringLiteral("https://my-nas:3000/ada/book.git")));
        QVERIFY(!plain.owns(QStringLiteral("http://my-nas:4000/ada/book.git")));
        QCOMPARE(Host::fromStored(plain.stored()), plain);
        QVERIFY(Host::fromStored(plain.stored()).isPlainHttp());
        QCOMPARE(Host::forRemote(QStringLiteral("http://my-nas:3000/ada/book.git")).id(), QStringLiteral("my-nas:3000"));
        QCOMPARE(plain.repositoryFromUrl(QStringLiteral("http://my-nas:3000/ada/book.git")), QStringLiteral("ada/book"));

        // Git gets the password over http only for a server connected as http, and only at its port.
        const QList<GitCredentials::Account> accounts{{QStringLiteral("my-nas:3000"), QStringLiteral("ada"), QStringLiteral("ada"), true},
                                                      {QStringLiteral("10.0.0.5:8443"), QStringLiteral("ada"), QStringLiteral("ada"), false}};
        QCOMPARE(GitCredentials::parseAccounts(GitCredentials::accountsValue(accounts)), accounts);
        const auto token = [](const GitCredentials::Account &) -> std::optional<QString> { return QStringLiteral("pw"); };
        QCOMPARE(GitCredentials::answer(QStringLiteral("Password for 'http://ada@my-nas:3000': "), accounts, token), std::optional<QString>(QStringLiteral("pw")));
        QVERIFY(!GitCredentials::answer(QStringLiteral("Password for 'https://ada@my-nas:3000': "), accounts, token));
        QVERIFY(!GitCredentials::answer(QStringLiteral("Password for 'http://ada@my-nas:4000': "), accounts, token));
        QCOMPARE(GitCredentials::answer(QStringLiteral("Username for 'https://10.0.0.5:8443': "), accounts, token), std::optional<QString>(QStringLiteral("ada")));
        QVERIFY(!GitCredentials::answer(QStringLiteral("Password for 'http://ada@10.0.0.5:8443': "), accounts, token)); // never plain for https
        QVERIFY(!GitCredentials::answer(QStringLiteral("Password for 'https://ada@10.0.0.5': "), accounts, token));
    }

    void gitGetsTheSignInOnlyWhileSignedIn()
    {
        GitCredentials::setAskPassProgram(QStringLiteral("/Applications/Git Ease/GitEase"));
        GitCredentials::setGitHubLogin({});
        // Signed out, git is given no way to ask for a GitHub password (no helper, no prompt).
        QVERIFY(!GitCredentials::environment().contains(QStringLiteral("GIT_ASKPASS")));
        QCOMPARE(GitCredentials::environment().value(QStringLiteral("GIT_TERMINAL_PROMPT")), QStringLiteral("0"));

        GitCredentials::setGitHubLogin(QStringLiteral("ada"));
        QVERIFY(GitCredentials::configArguments().contains(QStringLiteral("credential.https://github.com.helper=")));
        const QMap<QString, QString> env = GitCredentials::environment();
        QCOMPARE(env.value(QStringLiteral("GIT_ASKPASS")), QStringLiteral("/Applications/Git Ease/GitEase"));
        QCOMPARE(env.value(QStringLiteral("GITEASE_ACCOUNTS")), QStringLiteral("github.com,ada,ada"));

        // A GitLab looked after but signed out: no helper and no prompt for it either.
        GitCredentials::setAccount(QStringLiteral("git.studio.example"), {}, {});
        QVERIFY(GitCredentials::needsSignIn(QStringLiteral("https://git.studio.example/art/book.git")));
        QVERIFY(GitCredentials::configArguments().contains(QStringLiteral("credential.https://git.studio.example.helper=")));
        GitCredentials::setAccount(QStringLiteral("git.studio.example"), QStringLiteral("ada"), QStringLiteral("oauth2"));
        QVERIFY(GitCredentials::configArguments().contains(QStringLiteral("credential.https://git.studio.example.username=oauth2")));
        QCOMPARE(GitCredentials::environment().value(QStringLiteral("GITEASE_ACCOUNTS")),
                 QStringLiteral("github.com,ada,ada;git.studio.example,oauth2,ada"));
        GitCredentials::removeHost(QStringLiteral("git.studio.example"));
        QVERIFY(!GitCredentials::needsSignIn(QStringLiteral("https://git.studio.example/art/book.git")));
        for (const QString &value : env)
            QVERIFY(!value.contains(QStringLiteral("gho_"))); // the token never travels this way
        GitCredentials::setGitHubLogin({});
        GitCredentials::setAskPassProgram({});
    }

    // ---- Publishing, downloading and syncing with an online copy ----

    void init()
    {
        if (QString::fromLatin1(QTest::currentTestFunction()).startsWith(QLatin1StringView("sync"))
            || QString::fromLatin1(QTest::currentTestFunction()).startsWith(QLatin1StringView("publish"))) {
            setUpProjects();
        }
    }

    void cleanup()
    {
        m_service.reset();
        m_teammate.reset();
        m_repo.reset();
        m_onlineDir.reset();
    }

    void publishAndDownload()
    {
        runOk(m_service->publishProject(m_onlineUrl));
        QCOMPARE(state().remoteUrl, m_onlineUrl);
        QCOMPARE(state().upstream, QStringLiteral("origin/main"));
        QCOMPARE(onlineHead(), head());

        QTemporaryDir downloads;
        const QString target = QDir(downloads.path()).filePath(QStringLiteral("indirilen proje"));
        runOk(m_service->cloneProject(m_onlineUrl, target));
        QFile story(QDir(target).filePath(QStringLiteral("story.txt")));
        QVERIFY(story.open(QIODevice::ReadOnly));
        QCOMPARE(story.readAll(), QByteArray("line one\nline two\nline three\n"));

        const auto second = track(m_service->cloneProject(m_onlineUrl, target)); // not empty any more
        QTRY_VERIFY(second->finished);
        QCOMPARE(second->error.kind, UserFacingError::Kind::NotAllowed);
    }

    void syncGetsNewSnapshotsWithoutExtraSnapshots()
    {
        runOk(m_service->publishProject(m_onlineUrl));
        teammateSaves(QStringLiteral("notes.txt"), "from the teammate\n", QStringLiteral("Teammate notes"));
        runOk(m_service->checkOnline());
        QCOMPARE(state().behindCount, 1);

        runOk(m_service->sync());
        QCOMPARE(m_repo->readFile(QStringLiteral("notes.txt")), QByteArray("from the teammate\n"));
        QCOMPARE(head(), onlineHead());
        QCOMPARE(state().aheadCount, 0);
        QCOMPARE(state().behindCount, 0);
        QVERIFY(state().syncVersion.isEmpty());
    }

    void syncGetsChangesToAFileGitWasToldToSkip()
    {
        runOk(m_service->publishProject(m_onlineUrl));
        teammateSaves(QStringLiteral("story.txt"), "line one\nfrom the teammate\n", QStringLiteral("Teammate story"));
        // Another tool hid the file from git, then wrote the same new content into it.
        m_repo->git({QStringLiteral("update-index"), QStringLiteral("--skip-worktree"), QStringLiteral("story.txt")});
        m_repo->writeFile(QStringLiteral("story.txt"), "line one\nfrom the teammate\n");
        runOk(m_service->checkOnline());

        runOk(m_service->sync());
        QCOMPARE(head(), onlineHead());
        QCOMPARE(m_repo->readFile(QStringLiteral("story.txt")), QByteArray("line one\nfrom the teammate\n"));
        QVERIFY(!m_repo->git({QStringLiteral("ls-files"), QStringLiteral("-v")}).contains("S story.txt"));
        QVERIFY(state().files.isEmpty());
    }

    void hiddenFilesAreFoundInGitsList()
    {
        const QByteArray listed("H a.txt\0S b c.txt\0h d.txt\0M e.txt\0", 34);
        QCOMPARE(SafetyPoints::hiddenFiles(listed), QByteArray("b c.txt\0d.txt\0", 14));
        QVERIFY(SafetyPoints::hiddenFiles(QByteArray("H a.txt\0", 8)).isEmpty());
    }

    void syncReportsTheStepItIsOn()
    {
        runOk(m_service->publishProject(m_onlineUrl));
        teammateSaves(QStringLiteral("notes.txt"), "from the teammate\n", QStringLiteral("Teammate notes"));
        runOk(m_service->checkOnline());

        GitOperation *operation = m_service->sync();
        QStringList stages;
        int incoming = -1;
        connect(operation, &GitOperation::stageChanged, this, [&](const QString &stage, int count) {
            stages << stage;
            if (stage == QLatin1StringView("getting"))
                incoming = count;
        });
        runOk(operation);
        QCOMPARE(stages, (QStringList{QStringLiteral("preparing"), QStringLiteral("checking"), QStringLiteral("getting"),
                                      QStringLiteral("finishing")}));
        QCOMPARE(incoming, 1);
    }

    void syncStoppedHalfWayPutsTheWorkBack()
    {
        runOk(m_service->publishProject(m_onlineUrl));
        teammateSaves(QStringLiteral("notes.txt"), "from the teammate\n", QStringLiteral("Teammate notes"));
        m_repo->writeFile(QStringLiteral("story.txt"), "my unsaved line\n");
        runOk(m_service->refreshStatus());

        GitOperation *operation = m_service->sync();
        connect(operation, &GitOperation::stageChanged, this, [operation](const QString &stage) {
            if (stage == QLatin1StringView("checking"))
                operation->cancel();
        });
        const auto outcome = track(operation);
        QTRY_VERIFY_WITH_TIMEOUT(outcome->finished, 60000);
        QVERIFY(!outcome->succeeded());
        QCOMPARE(outcome->error.kind, UserFacingError::Kind::None);

        // Nothing came in, the unsaved work is back where it was, and no sync is left pending.
        QCOMPARE(m_repo->readFile(QStringLiteral("story.txt")), QByteArray("my unsaved line\n"));
        QVERIFY(!m_repo->exists(QStringLiteral("notes.txt")));
        QVERIFY(state().syncVersion.isEmpty());
        QVERIFY(m_service->state()->putAside().isEmpty());
    }

    void syncClearsWhatTheCheckShowedAsNewOnline()
    {
        runOk(m_service->publishProject(m_onlineUrl));
        QVERIFY(loadHistory().incoming.isEmpty());

        teammateSaves(QStringLiteral("notes.txt"), "from the teammate\n", QStringLiteral("Teammate notes"));
        QVERIFY(loadHistory().incoming.isEmpty());
        runOk(m_service->checkOnline());
        const Timeline before = loadHistory();
        QCOMPARE(before.incoming.size(), 1);
        QCOMPARE(before.incoming.first().subject, QStringLiteral("Teammate notes"));
        QCOMPARE(QByteArray(before.incoming.first().id.toLatin1()), onlineHead());
        QVERIFY(std::none_of(before.rows.cbegin(), before.rows.cend(), [&before](const TimelineRow &row) {
            return row.snapshot.id == before.incoming.first().id;
        }));

        runOk(m_service->sync());
        QVERIFY(loadHistory().incoming.isEmpty());
    }

    void syncCheckWarnsAboutFilesChangedOnlineThatYouAreWorkingOn()
    {
        m_repo->writeFile(QStringLiteral("cover.txt"), "cover\n");
        m_repo->commitAll(QStringLiteral("Cover"));
        refresh();
        runOk(m_service->publishProject(m_onlineUrl));

        teammateSaves(QStringLiteral("story.txt"), "their story\n", QStringLiteral("Teammate story"));
        m_teammate->writeFile(QStringLiteral("cover.txt"), "their cover\n");
        m_teammate->commitAll(QStringLiteral("Teammate cover"));
        m_teammate->git({QStringLiteral("push"), QStringLiteral("-q"), QStringLiteral("origin"), QStringLiteral("HEAD:main")});
        m_teammate->writeFile(QStringLiteral("other.txt"), "x\n");
        m_teammate->commitAll(QStringLiteral("Teammate other"));
        m_teammate->git({QStringLiteral("push"), QStringLiteral("-q"), QStringLiteral("origin"), QStringLiteral("HEAD:main")});

        m_repo->writeFile(QStringLiteral("story.txt"), "my story\n");
        m_repo->writeFile(QStringLiteral("cover.txt"), "my cover\n");
        m_repo->git({QStringLiteral("commit"), QStringLiteral("-q"), QStringLiteral("-am"), QStringLiteral("Mine")});
        m_repo->writeFile(QStringLiteral("story.txt"), "my story, still going\n");
        refresh();
        QVERIFY(m_service->state()->onlineClashes().isEmpty());

        runOk(m_service->checkOnline());
        const QList<OnlineClash> clashes = m_service->state()->onlineClashes();
        QCOMPARE(clashes.size(), 2);
        const QString teammate = QString::fromUtf8(m_teammate->git({QStringLiteral("config"), QStringLiteral("user.name")})).trimmed();
        for (const OnlineClash &clash : clashes) {
            QCOMPARE(clash.person, teammate);
            QVERIFY(clash.when.isValid());
            QCOMPARE(clash.unsaved, clash.path == QLatin1StringView("story.txt"));
        }

        runOk(m_service->putAside());
        runOk(m_service->checkOnline());
        QCOMPARE(m_service->state()->onlineClashes().size(), 2);
    }

    void syncCheckFindsNoClashWhenNothingOverlaps()
    {
        runOk(m_service->publishProject(m_onlineUrl));
        teammateSaves(QStringLiteral("other.txt"), "x\n", QStringLiteral("Teammate other"));
        m_repo->writeFile(QStringLiteral("story.txt"), "mine\n");
        refresh();
        runOk(m_service->checkOnline());
        QVERIFY(m_service->state()->onlineClashes().isEmpty());
        QCOMPARE(state().behindCount, 1);
    }

    void syncKeepsPersonalCopiesOnThisComputerOnly()
    {
        const QString copy = copyOf(QStringLiteral("main"));
        QCOMPARE(QString::fromUtf8(m_repo->git({QStringLiteral("for-each-ref"), QStringLiteral("--format=%(refname:short)"),
                                                QStringLiteral("refs/heads")})).trimmed(),
                 copy);
        QCOMPARE(m_service->state()->adoptedVersions(), QStringList{QStringLiteral("main")});
        QCOMPARE(state().versionName, QStringLiteral("main"));

        runOk(m_service->publishProject(m_onlineUrl));
        teammateSaves(QStringLiteral("notes.txt"), "from the teammate\n", QStringLiteral("Teammate notes"));
        m_repo->writeFile(QStringLiteral("mine.txt"), "mine\n");
        m_repo->commitAll(QStringLiteral("Mine"));
        refresh();
        runOk(m_service->sync());

        const QByteArray online = onlineHead();
        QCOMPARE(m_repo->git({QStringLiteral("rev-parse"), copy}).trimmed(), online);
        QCOMPARE(m_repo->git({QStringLiteral("rev-parse"), QStringLiteral("origin/main")}).trimmed(), online);
        const QString onlineBranches = QString::fromUtf8(m_repo->git({QStringLiteral("--git-dir"), m_onlineUrl, QStringLiteral("for-each-ref"),
                                                                      QStringLiteral("--format=%(refname)")}));
        QCOMPARE(onlineBranches.trimmed(), QStringLiteral("refs/heads/main"));
    }

    void syncLetsYouOpenAVersionThatOnlyExistsOnline()
    {
        runOk(m_service->publishProject(m_onlineUrl));
        m_teammate = std::make_unique<TempRepo>(QStringLiteral("takım arkadaşı"));
        m_teammate->git({QStringLiteral("remote"), QStringLiteral("add"), QStringLiteral("origin"), m_onlineUrl});
        m_teammate->git({QStringLiteral("fetch"), QStringLiteral("-q"), QStringLiteral("origin")});
        m_teammate->git({QStringLiteral("switch"), QStringLiteral("-q"), QStringLiteral("-c"), QStringLiteral("art-pass"), QStringLiteral("origin/main")});
        m_teammate->writeFile(QStringLiteral("art.txt"), "art\n");
        m_teammate->commitAll(QStringLiteral("Art pass"));
        m_teammate->git({QStringLiteral("push"), QStringLiteral("-q"), QStringLiteral("origin"), QStringLiteral("art-pass")});

        runOk(m_service->checkOnline());
        runOk(m_service->switchVersion(QStringLiteral("art-pass")));
        QCOMPARE(state().versionName, QStringLiteral("art-pass"));
        QCOMPARE(state().branch, copyOf(QStringLiteral("art-pass")));
        QCOMPARE(state().upstream, QStringLiteral("origin/art-pass"));
        QVERIFY(m_repo->exists(QStringLiteral("art.txt")));
    }

    void syncWaitsWhileSomeoneElseHoldsTheHistoryLock()
    {
        runOk(m_service->publishProject(m_onlineUrl));
        pushLock(QStringLiteral("Mert"), QDateTime::currentDateTimeUtc().addSecs(600));
        m_repo->writeFile(QStringLiteral("mine.txt"), "mine\n");
        m_repo->commitAll(QStringLiteral("Mine"));
        refresh();
        const QByteArray before = onlineHead();

        const auto blockedSync = track(m_service->sync());
        QTRY_VERIFY_WITH_TIMEOUT(blockedSync->finished, 60000);
        QVERIFY(!blockedSync->succeeded());
        QCOMPARE(blockedSync->error.id, QStringLiteral("guard_historyLocked"));
        QCOMPARE(onlineHead(), before);
        QVERIFY(m_service->state()->historyLock().has_value());

        pushLock(QStringLiteral("Mert"), QDateTime::currentDateTimeUtc().addSecs(-60));
        runOk(m_service->sync());
        QVERIFY(!m_service->state()->historyLock().has_value());
        QVERIFY(onlineHead() != before);
    }

    void syncFixWordingWaitsForSomeoneElsesLockAndTakesOverAnExpiredOne()
    {
        m_repo->writeFile(QStringLiteral("a.txt"), "a\n");
        m_repo->commitAll(QStringLiteral("Chaptr one"));
        refresh();
        runOk(m_service->publishProject(m_onlineUrl));
        const auto target = [this] {
            Snapshot found;
            runOk(m_service->loadTimeline(false, [&found](const Timeline &timeline) {
                for (const TimelineRow &row : timeline.rows) {
                    if (row.snapshot.subject == QLatin1StringView("Chaptr one"))
                        found = row.snapshot;
                }
            }));
            return found;
        };
        const QByteArray before = onlineHead();

        // Someone else is fixing history: refused, and nothing here or online moved.
        pushLock(QStringLiteral("Mert"), QDateTime::currentDateTimeUtc().addSecs(600));
        const auto refused = track(m_service->fixOnlineSnapshotWording(target(), QStringLiteral("Chapter one"), QStringLiteral("typo")));
        QTRY_VERIFY_WITH_TIMEOUT(refused->finished, 60000);
        QCOMPARE(refused->error.id, QStringLiteral("guard_historyLocked"));
        QCOMPARE(onlineHead(), before);
        QCOMPARE(head(), before);

        // Their lock ran out (a closed laptop): it is taken over, the fix goes through, the lock is given back.
        pushLock(QStringLiteral("Mert"), QDateTime::currentDateTimeUtc().addSecs(-60));
        runOk(m_service->fixOnlineSnapshotWording(target(), QStringLiteral("Chapter one"), QStringLiteral("typo")));
        QCOMPARE(subjectOf(QStringLiteral("HEAD")), QStringLiteral("Chapter one"));
        QCOMPARE(head(), onlineHead());
        QVERIFY(m_repo->git({QStringLiteral("--git-dir"), m_onlineUrl, QStringLiteral("for-each-ref"), QStringLiteral("refs/gitease/lock")}).trimmed().isEmpty());
    }

    void syncFixWordingRefusesWhatWouldLoseOrMixWork()
    {
        m_repo->writeFile(QStringLiteral("a.txt"), "a\n");
        m_repo->commitAll(QStringLiteral("Chaptr one"));
        refresh();
        runOk(m_service->publishProject(m_onlineUrl));
        Snapshot first;
        runOk(m_service->loadTimeline(false, [&first](const Timeline &timeline) { first = timeline.rows.constFirst().snapshot; }));
        const auto refusedWith = [](GitOperation *operation) -> QString {
            const auto outcome = track(operation);
            if (!QTest::qWaitFor([&outcome] { return outcome->finished; }, 60000))
                return QStringLiteral("(never finished)");
            return outcome->error.id;
        };
        const QByteArray online = onlineHead();

        // An empty title.
        QCOMPARE(refusedWith(m_service->fixOnlineSnapshotWording(first, QStringLiteral("  "), QStringLiteral("typo"))),
                 QStringLiteral("guard_wordingNeedsTitle"));
        // This copy has a snapshot that isn't online yet: sync first.
        m_repo->writeFile(QStringLiteral("b.txt"), "b\n");
        m_repo->commitAll(QStringLiteral("Not uploaded"));
        refresh();
        QCOMPARE(refusedWith(m_service->fixOnlineSnapshotWording(first, QStringLiteral("Chapter one"), QStringLiteral("typo"))),
                 QStringLiteral("guard_syncBeforeFixingOnline"));
        runOk(m_service->sync());
        // After a bring-in, the history between can't be made again without changing others' work.
        runOk(m_service->createVersion(QStringLiteral("side")));
        m_repo->writeFile(QStringLiteral("side.txt"), "side\n");
        m_repo->commitAll(QStringLiteral("Side"));
        refresh();
        runOk(m_service->switchVersion(QStringLiteral("main")));
        m_repo->writeFile(QStringLiteral("main.txt"), "main\n");
        m_repo->commitAll(QStringLiteral("Main"));
        refresh();
        runOk(m_service->sync()); // uploaded first, so bringing in has to join
        runOk(m_service->bringInVersion(QStringLiteral("side")));
        runOk(m_service->sync());
        QCOMPARE(refusedWith(m_service->fixOnlineSnapshotWording(first, QStringLiteral("Chapter one"), QStringLiteral("typo"))),
                 QStringLiteral("guard_wordingAcrossBringIn"));
        // Each refusal left the online history as the last sync made it, and the lock free.
        QCOMPARE(head(), onlineHead());
        QVERIFY(onlineHead() != online);
        QVERIFY(m_repo->git({QStringLiteral("--git-dir"), m_onlineUrl, QStringLiteral("for-each-ref"), QStringLiteral("refs/gitease/lock")}).trimmed().isEmpty());
        QVERIFY(m_repo->git({QStringLiteral("--git-dir"), m_onlineUrl, QStringLiteral("for-each-ref"), QStringLiteral("refs/gitease/rewrites")}).trimmed().isEmpty());
    }

    void syncRepairsYourCopyAfterSomeoneFixedOnlineWording()
    {
        m_repo->writeFile(QStringLiteral("a.txt"), "a\n");
        m_repo->commitAll(QStringLiteral("Chaptr one"));
        m_repo->writeFile(QStringLiteral("b.txt"), "b\n");
        m_repo->commitAll(QStringLiteral("Chapter two"));
        refresh();
        runOk(m_service->publishProject(m_onlineUrl));

        // A second computer downloads the project and saves something of its own, not uploaded yet.
        QTemporaryDir otherDir;
        const QString otherRoot = QDir(otherDir.path()).filePath(QStringLiteral("ikinci bilgisayar"));
        GitService other(GitExecutable{TempRepo::gitPath(), m_platform.get()});
        runOk(other.cloneProject(m_onlineUrl, otherRoot));
        for (const QStringList &setting : {QStringList{QStringLiteral("user.name"), QStringLiteral("Mert")},
                                           QStringList{QStringLiteral("user.email"), QStringLiteral("mert@example.com")}}) {
            QProcess config;
            config.setWorkingDirectory(otherRoot);
            config.start(TempRepo::gitPath(), QStringList{QStringLiteral("config")} + setting);
            QVERIFY(config.waitForFinished(30000));
        }
        runOk(other.openRepository(otherRoot));
        QFile extra(QDir(otherRoot).filePath(QStringLiteral("c.txt")));
        QVERIFY(extra.open(QIODevice::WriteOnly));
        extra.write("c\n");
        extra.close();
        runOk(other.refreshStatus());
        runOk(other.saveSnapshot(QStringLiteral("Chapter three"), other.state()->status().files));

        // This computer fixes the older online snapshot's wording for everyone.
        Snapshot target;
        runOk(m_service->loadTimeline(false, [&target](const Timeline &timeline) {
            for (const TimelineRow &row : timeline.rows) {
                if (row.snapshot.subject == QLatin1StringView("Chaptr one"))
                    target = row.snapshot;
            }
        }));
        QVERIFY(!target.id.isEmpty());
        runOk(m_service->fixOnlineSnapshotWording(target, QStringLiteral("Chapter one"), QStringLiteral("typo")));
        QCOMPARE(subjectOf(QStringLiteral("HEAD~1")), QStringLiteral("Chapter one"));
        QCOMPARE(m_repo->git({QStringLiteral("rev-parse"), QStringLiteral("HEAD")}).trimmed(), onlineHead());
        QVERIFY(m_repo->git({QStringLiteral("--git-dir"), m_onlineUrl, QStringLiteral("for-each-ref"), QStringLiteral("refs/gitease/lock")}).trimmed().isEmpty());
        QVERIFY(!m_repo->git({QStringLiteral("--git-dir"), m_onlineUrl, QStringLiteral("for-each-ref"), QStringLiteral("refs/gitease/rewrites")}).trimmed().isEmpty());

        // The other computer syncs: its own snapshot ends up after the corrected history, once.
        runOk(other.sync());
        QProcess log;
        log.setWorkingDirectory(otherRoot);
        log.start(TempRepo::gitPath(), {QStringLiteral("log"), QStringLiteral("--format=%s")});
        QVERIFY(log.waitForFinished(30000));
        const QStringList subjects = QString::fromUtf8(log.readAllStandardOutput()).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        QCOMPARE(subjects.mid(0, 3), (QStringList{QStringLiteral("Chapter three"), QStringLiteral("Chapter two"), QStringLiteral("Chapter one")}));
        QVERIFY(!subjects.contains(QStringLiteral("Chaptr one")));
        QCOMPARE(QString::fromUtf8(m_repo->git({QStringLiteral("--git-dir"), m_onlineUrl, QStringLiteral("log"), QStringLiteral("-1"),
                                                QStringLiteral("--format=%s"), QStringLiteral("main")})).trimmed(),
                 QStringLiteral("Chapter three"));
    }

    void syncRewindingForEveryoneMovesTheOnlineVersionAndTeammatesFollow()
    {
        m_repo->writeFile(QStringLiteral("a.txt"), "a\n");
        m_repo->commitAll(QStringLiteral("Chapter one"));
        m_repo->writeFile(QStringLiteral("b.txt"), "b\n");
        m_repo->commitAll(QStringLiteral("Chapter two"));
        m_repo->writeFile(QStringLiteral("c.txt"), "c\n");
        m_repo->commitAll(QStringLiteral("Chapter three"));
        refresh();
        runOk(m_service->publishProject(m_onlineUrl));

        // Two more computers: one with a snapshot of its own on top, one with nothing of its own.
        QTemporaryDir otherDir;
        const auto download = [this, &otherDir](GitService &computer, const QString &folder) {
            const QString root = QDir(otherDir.path()).filePath(folder);
            runOk(computer.cloneProject(m_onlineUrl, root));
            for (const QStringList &setting : {QStringList{QStringLiteral("user.name"), QStringLiteral("Mert")},
                                               QStringList{QStringLiteral("user.email"), QStringLiteral("mert@example.com")}}) {
                QProcess config;
                config.setWorkingDirectory(root);
                config.start(TempRepo::gitPath(), QStringList{QStringLiteral("config")} + setting);
                config.waitForFinished(30000);
            }
            runOk(computer.openRepository(root));
            return root;
        };
        const auto gitIn = [](const QString &root, const QStringList &arguments) {
            QProcess git;
            git.setWorkingDirectory(root);
            git.start(TempRepo::gitPath(), arguments);
            git.waitForFinished(30000);
            return QString::fromUtf8(git.readAllStandardOutput()).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        };
        GitService busy(GitExecutable{TempRepo::gitPath(), m_platform.get()});
        const QString busyRoot = download(busy, QStringLiteral("ikinci bilgisayar"));
        QFile extra(QDir(busyRoot).filePath(QStringLiteral("d.txt")));
        QVERIFY(extra.open(QIODevice::WriteOnly));
        extra.write("d\n");
        extra.close();
        runOk(busy.refreshStatus());
        runOk(busy.saveSnapshot(QStringLiteral("Chapter four"), busy.state()->status().files));
        GitService idle(GitExecutable{TempRepo::gitPath(), m_platform.get()});
        const QString idleRoot = download(idle, QStringLiteral("üçüncü bilgisayar"));

        Snapshot target;
        runOk(m_service->loadTimeline(false, [&target](const Timeline &timeline) {
            for (const TimelineRow &row : timeline.rows) {
                if (row.snapshot.subject == QLatin1StringView("Chapter one"))
                    target = row.snapshot;
            }
        }));
        QVERIFY(!target.id.isEmpty());
        const QByteArray before = head();
        m_repo->writeFile(QStringLiteral("c.txt"), "unsaved\n");
        refresh();

        // Someone else holds the lock: refused, nothing moved, the unsaved change is still there.
        pushLock(QStringLiteral("Mert"), QDateTime::currentDateTimeUtc().addSecs(600));
        const auto refused = track(m_service->rewindOnlineVersion(target, QStringLiteral("wrong turn")));
        QTRY_VERIFY_WITH_TIMEOUT(refused->finished, 60000);
        QCOMPARE(refused->error.id, QStringLiteral("guard_historyLocked"));
        QCOMPARE(onlineHead(), before);
        QCOMPARE(head(), before);
        QCOMPARE(m_repo->readFile(QStringLiteral("c.txt")), QByteArray("unsaved\n"));

        pushLock(QStringLiteral("Mert"), QDateTime::currentDateTimeUtc().addSecs(-60));
        QString was, now;
        runOk(m_service->rewindOnlineVersion(target, QStringLiteral("wrong turn"), [&](const QString &b, const QString &a) { was = b; now = a; }));
        QCOMPARE(was.toLatin1(), before);
        QCOMPARE(head(), target.id.toLatin1());
        QCOMPARE(onlineHead(), target.id.toLatin1());
        QVERIFY(!m_repo->exists(QStringLiteral("b.txt")));
        QVERIFY(!m_repo->exists(QStringLiteral("c.txt")));
        QCOMPARE(m_repo->git({QStringLiteral("for-each-ref"), QStringLiteral("--format=%(objectname)"), QStringLiteral("refs/gitease/before-rewind/")}).trimmed(), before);
        QVERIFY(m_repo->git({QStringLiteral("--git-dir"), m_onlineUrl, QStringLiteral("for-each-ref"), QStringLiteral("refs/gitease/lock")}).trimmed().isEmpty());
        QVERIFY(!m_repo->git({QStringLiteral("--git-dir"), m_onlineUrl, QStringLiteral("for-each-ref"), QStringLiteral("refs/gitease/rewrites")}).trimmed().isEmpty());

        // The computer with nothing of its own follows: its copy and its files move back.
        runOk(idle.sync());
        QCOMPARE(gitIn(idleRoot, {QStringLiteral("log"), QStringLiteral("-1"), QStringLiteral("--format=%s")}), QStringList{QStringLiteral("Chapter one")});
        QVERIFY(!QFile::exists(QDir(idleRoot).filePath(QStringLiteral("b.txt"))));
        QVERIFY(gitIn(idleRoot, {QStringLiteral("status"), QStringLiteral("--porcelain")}).isEmpty());
        QCOMPARE(onlineHead(), target.id.toLatin1());

        // The one with its own snapshot keeps it, after the snapshot everyone was rewound to.
        runOk(busy.sync());
        QCOMPARE(gitIn(busyRoot, {QStringLiteral("log"), QStringLiteral("-2"), QStringLiteral("--format=%s")}),
                 (QStringList{QStringLiteral("Chapter four"), QStringLiteral("Chapter one")}));
        QCOMPARE(QString::fromUtf8(m_repo->git({QStringLiteral("--git-dir"), m_onlineUrl, QStringLiteral("log"), QStringLiteral("-2"), QStringLiteral("--format=%s"),
                                                QStringLiteral("main")})).split(QLatin1Char('\n'), Qt::SkipEmptyParts),
                 (QStringList{QStringLiteral("Chapter four"), QStringLiteral("Chapter one")}));
    }

    void syncRewindingForEveryoneNeedsThisCopyToMatchTheOnlineOne()
    {
        m_repo->writeFile(QStringLiteral("a.txt"), "a\n");
        m_repo->commitAll(QStringLiteral("Chapter one"));
        m_repo->writeFile(QStringLiteral("b.txt"), "b\n");
        m_repo->commitAll(QStringLiteral("Chapter two"));
        refresh();
        runOk(m_service->publishProject(m_onlineUrl));
        Snapshot target;
        runOk(m_service->loadTimeline(false, [&target](const Timeline &timeline) {
            for (const TimelineRow &row : timeline.rows) {
                if (row.snapshot.subject == QLatin1StringView("Chapter one"))
                    target = row.snapshot;
            }
        }));
        const QByteArray online = onlineHead();
        m_repo->writeFile(QStringLiteral("c.txt"), "c\n");
        m_repo->commitAll(QStringLiteral("Chapter three"));
        refresh();
        const QByteArray before = head();

        const auto refused = track(m_service->rewindOnlineVersion(target, QStringLiteral("wrong turn")));
        QTRY_VERIFY_WITH_TIMEOUT(refused->finished, 60000);
        QCOMPARE(refused->error.id, QStringLiteral("guard_syncBeforeRewindingOnline"));
        QCOMPARE(head(), before);
        QCOMPARE(onlineHead(), online);
    }

    void syncMineFirstAndReplacingTheOnlineVersion_data()
    {
        QTest::addColumn<bool>("keepOnlineSnapshots");
        QTest::newRow("mine first") << true;
        QTest::newRow("replace") << false;
    }

    void syncMineFirstAndReplacingTheOnlineVersion()
    {
        QFETCH(bool, keepOnlineSnapshots);
        m_repo->writeFile(QStringLiteral("a.txt"), "a\n");
        m_repo->commitAll(QStringLiteral("Chapter one"));
        refresh();
        runOk(m_service->publishProject(m_onlineUrl));

        // Nothing online that this computer lacks: refused, an ordinary Sync is the way.
        const auto pointless = track(m_service->overwriteOnlineVersion(keepOnlineSnapshots, QStringLiteral("test")));
        QTRY_VERIFY_WITH_TIMEOUT(pointless->finished, 60000);
        QCOMPARE(pointless->error.id, QStringLiteral("guard_nothingOnlineToOverwrite"));

        // A teammate uploads a snapshot; this computer saves one of its own without syncing.
        QTemporaryDir otherDir;
        const QString otherRoot = QDir(otherDir.path()).filePath(QStringLiteral("ikinci bilgisayar"));
        GitService other(GitExecutable{TempRepo::gitPath(), m_platform.get()});
        runOk(other.cloneProject(m_onlineUrl, otherRoot));
        const auto gitThere = [&otherRoot](const QStringList &arguments) {
            QProcess git;
            git.setWorkingDirectory(otherRoot);
            git.start(TempRepo::gitPath(), arguments);
            git.waitForFinished(30000);
            return QString::fromUtf8(git.readAllStandardOutput()).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        };
        gitThere({QStringLiteral("config"), QStringLiteral("user.name"), QStringLiteral("Mert")});
        gitThere({QStringLiteral("config"), QStringLiteral("user.email"), QStringLiteral("mert@example.com")});
        runOk(other.openRepository(otherRoot));
        QFile theirs(QDir(otherRoot).filePath(QStringLiteral("theirs.txt")));
        QVERIFY(theirs.open(QIODevice::WriteOnly));
        theirs.write("t\n");
        theirs.close();
        runOk(other.refreshStatus());
        runOk(other.saveSnapshot(QStringLiteral("Theirs"), other.state()->status().files));
        runOk(other.sync());
        const QByteArray onlineBefore = onlineHead();

        m_repo->writeFile(QStringLiteral("mine.txt"), "m\n");
        m_repo->commitAll(QStringLiteral("Mine"));
        m_repo->writeFile(QStringLiteral("unsaved.txt"), "keep me\n");
        refresh();
        const QByteArray mine = head();

        runOk(m_service->overwriteOnlineVersion(keepOnlineSnapshots, QStringLiteral("test")));
        QCOMPARE(head(), onlineHead());
        QCOMPARE(m_repo->readFile(QStringLiteral("unsaved.txt")), QByteArray("keep me\n"));
        QCOMPARE(m_repo->git({QStringLiteral("for-each-ref"), QStringLiteral("--format=%(objectname)"), QStringLiteral("refs/gitease/before-overwrite/")}).trimmed(), onlineBefore);
        QVERIFY(m_repo->git({QStringLiteral("--git-dir"), m_onlineUrl, QStringLiteral("for-each-ref"), QStringLiteral("refs/gitease/lock")}).trimmed().isEmpty());
        if (keepOnlineSnapshots) {
            QCOMPARE(subjectOf(QStringLiteral("HEAD")), QStringLiteral("Theirs"));
            QCOMPARE(m_repo->git({QStringLiteral("rev-parse"), QStringLiteral("HEAD~1")}).trimmed(), mine);
            QCOMPARE(m_repo->readFile(QStringLiteral("theirs.txt")), QByteArray("t\n"));
        } else {
            QCOMPARE(head(), mine);
            QVERIFY(!m_repo->exists(QStringLiteral("theirs.txt")));
        }

        // The teammate follows on their next Sync and ends on exactly what is online.
        runOk(other.sync());
        QCOMPARE(gitThere({QStringLiteral("rev-parse"), QStringLiteral("HEAD")}).value(0).toLatin1(), onlineHead());
        QCOMPARE(onlineHead(), head());
        QVERIFY(gitThere({QStringLiteral("status"), QStringLiteral("--porcelain")}).isEmpty());
        QCOMPARE(QFile::exists(QDir(otherRoot).filePath(QStringLiteral("theirs.txt"))), keepOnlineSnapshots);
        QVERIFY(QFile::exists(QDir(otherRoot).filePath(QStringLiteral("mine.txt"))));
    }

    void syncShowsWhoOfTheTeamIsOnline()
    {
        runOk(m_service->publishProject(m_onlineUrl));
        QTemporaryDir otherDir;
        const QString otherRoot = QDir(otherDir.path()).filePath(QStringLiteral("ikinci"));
        GitService other(GitExecutable{TempRepo::gitPath(), m_platform.get()});
        runOk(other.cloneProject(m_onlineUrl, otherRoot));
        for (const QStringList &setting : {QStringList{QStringLiteral("user.name"), QStringLiteral("Mert")},
                                           QStringList{QStringLiteral("user.email"), QStringLiteral("mert@example.com")}}) {
            QProcess config;
            config.setWorkingDirectory(otherRoot);
            config.start(TempRepo::gitPath(), QStringList{QStringLiteral("config")} + setting);
            QVERIFY(config.waitForFinished(30000));
        }
        runOk(other.openRepository(otherRoot));
        QTemporaryDir soundDir;
        const QString soundFile = QDir(soundDir.path()).filePath(QStringLiteral("davul sesi.WAV"));
        {
            QFile sound(soundFile);
            QVERIFY(sound.open(QIODevice::WriteOnly));
            sound.write("RIFF sound");
        }
        runOk(other.publishPresence(PresenceStatus::DoNotDisturb, QByteArrayLiteral("\x89PNG picture"), soundFile));

        runOk(m_service->checkOnline());
        const QList<PresenceRecord> team = m_service->state()->presence();
        QCOMPARE(team.size(), 1);
        QCOMPARE(team.first().name, QStringLiteral("Mert"));
        QCOMPARE(team.first().status, PresenceStatus::DoNotDisturb);
        QCOMPARE(team.first().picture, QByteArrayLiteral("\x89PNG picture"));
        QCOMPARE(team.first().sound, QStringLiteral("sound.wav"));
        QVERIFY(team.first().soundPath.startsWith(m_service->state()->localFolder()));
        QFile kept(team.first().soundPath);
        QVERIFY(kept.open(QIODevice::ReadOnly));
        QCOMPARE(kept.readAll(), QByteArrayLiteral("RIFF sound"));
        kept.close();
        const QString keptPath = team.first().soundPath;

        runOk(other.publishPresence(PresenceStatus::Invisible, {}));
        runOk(m_service->checkOnline());
        QVERIFY(m_service->state()->presence().isEmpty());
        QVERIFY(!QFileInfo::exists(keptPath));
        QVERIFY(QString::fromUtf8(m_repo->git({QStringLiteral("--git-dir"), m_onlineUrl, QStringLiteral("for-each-ref"),
                                               QStringLiteral("refs/heads")})).trimmed().count(QLatin1Char('\n')) == 0);
    }

    void syncSharesNotesAndSettingsWithoutSnapshots()
    {
        runOk(m_service->publishProject(m_onlineUrl));
        const QByteArray published = onlineHead();
        const Snapshot first = loadHistory().rows.first().snapshot;
        QTemporaryDir otherDir;
        const QString otherRoot = QDir(otherDir.path()).filePath(QStringLiteral("ikinci"));
        GitService other(GitExecutable{TempRepo::gitPath(), m_platform.get()});
        runOk(other.cloneProject(m_onlineUrl, otherRoot));
        for (const QStringList &setting : {QStringList{QStringLiteral("user.name"), QStringLiteral("Mert")},
                                           QStringList{QStringLiteral("user.email"), QStringLiteral("mert@example.com")}}) {
            QProcess config;
            config.setWorkingDirectory(otherRoot);
            config.start(TempRepo::gitPath(), QStringList{QStringLiteral("config")} + setting);
            QVERIFY(config.waitForFinished(30000));
        }
        runOk(other.openRepository(otherRoot));

        // Both change notes and settings at the same time: this computer can't reach the server meanwhile.
        m_repo->git({QStringLiteral("remote"), QStringLiteral("set-url"), QStringLiteral("origin"), m_repo->path(QStringLiteral("../nowhere.git"))});
        runOk(m_service->addNote(first, {}, QStringLiteral("From Ada")));
        runOk(m_service->saveVersionColor(QStringLiteral("main"), 2));
        QTRY_VERIFY_WITH_TIMEOUT(!m_service->queue()->isBusy(), 30000);
        m_repo->git({QStringLiteral("remote"), QStringLiteral("set-url"), QStringLiteral("origin"), m_onlineUrl});
        runOk(other.addNote(first, {}, QStringLiteral("From Mert")));
        runOk(other.saveVersionColor(QStringLiteral("art"), 5));
        QTRY_VERIFY_WITH_TIMEOUT(!other.queue()->isBusy(), 30000);
        QVERIFY(!m_repo->git({QStringLiteral("--git-dir"), m_onlineUrl, QStringLiteral("for-each-ref"), QString(SharedRecords::kRef)}).isEmpty());

        runOk(m_service->sync());
        runOk(other.checkOnline());
        for (GitService *service : {m_service.get(), &other}) {
            NoteSources sources;
            runOk(service->loadNotes([&sources](const NoteSources &result) { sources = result; }));
            QStringList texts;
            for (const Note &note : groupNotes(sources.files, sources.addedIn, {first}).value(first.id))
                texts.append(note.text);
            texts.sort();
            QCOMPARE(texts, (QStringList{QStringLiteral("From Ada"), QStringLiteral("From Mert")}));
            QFile config(SharedRecords::settingsFile(service->state()->root(), QStringLiteral("config.json")));
            QVERIFY(config.open(QIODevice::ReadOnly));
            const QHash<QString, int> colours = ProjectConfig::versionColors(config.readAll());
            QCOMPARE(colours.value(QStringLiteral("main")), 2);
            QCOMPARE(colours.value(QStringLiteral("art")), 5);
        }
        QVERIFY(!m_repo->git({QStringLiteral("--git-dir"), m_onlineUrl, QStringLiteral("rev-list"), QStringLiteral("--merges"),
                              QString(SharedRecords::kRef)}).trimmed().isEmpty()); // put together, not one side lost
        QCOMPARE(onlineHead(), published); // no snapshot for any of it
        QCOMPARE(head(), published);
        QCOMPARE(loadHistory().rows.size(), 1);
    }

    void syncFollowsAVersionRenamedForEveryone()
    {
        runOk(m_service->publishProject(m_onlineUrl));
        runOk(m_service->createVersion(QStringLiteral("idea")));
        m_repo->writeFile(QStringLiteral("idea.txt"), "idea\n");
        m_repo->commitAll(QStringLiteral("Idea"));
        refresh();
        runOk(m_service->sync());

        QTemporaryDir otherDir;
        const QString otherRoot = QDir(otherDir.path()).filePath(QStringLiteral("ikinci"));
        GitService other(GitExecutable{TempRepo::gitPath(), m_platform.get()});
        runOk(other.cloneProject(m_onlineUrl, otherRoot));
        const auto gitIn = [&otherRoot](const QStringList &arguments) {
            QProcess git;
            git.setWorkingDirectory(otherRoot);
            git.start(TempRepo::gitPath(), arguments);
            git.waitForFinished(30000);
            return git.readAllStandardOutput();
        };
        gitIn({QStringLiteral("config"), QStringLiteral("user.name"), QStringLiteral("Mert")});
        gitIn({QStringLiteral("config"), QStringLiteral("user.email"), QStringLiteral("mert@example.com")});
        runOk(other.openRepository(otherRoot));
        runOk(other.switchVersion(QStringLiteral("idea")));

        runOk(m_service->renameVersion(QStringLiteral("idea"), QStringLiteral("concept")));
        QCOMPARE(state().versionName, QStringLiteral("concept"));
        QCOMPARE(state().upstream, QStringLiteral("origin/concept"));
        const QString online = QString::fromUtf8(m_repo->git({QStringLiteral("--git-dir"), m_onlineUrl, QStringLiteral("for-each-ref"),
                                                              QStringLiteral("--format=%(refname)"), QStringLiteral("refs/heads")}));
        QVERIFY(online.contains(QStringLiteral("refs/heads/concept")));
        QVERIFY(!online.contains(QStringLiteral("refs/heads/idea")));
        QVERIFY(!QString::fromUtf8(m_repo->git({QStringLiteral("--git-dir"), m_onlineUrl, QStringLiteral("for-each-ref"),
                                                QStringLiteral("refs/gitease/renames")})).trimmed().isEmpty());
        QVERIFY(!QString::fromUtf8(m_repo->git({QStringLiteral("for-each-ref"), QStringLiteral("refs/gitease/before-rename")})).trimmed().isEmpty());

        runOk(other.checkOnline());
        QCOMPARE(other.state()->status().versionName, QStringLiteral("concept"));
        QCOMPARE(other.state()->followedRenames().size(), 1);
        QCOMPARE(other.state()->followedRenames().first().byName, QStringLiteral("GitEase Test"));
        QCOMPARE(other.state()->followedRenames().first().from, QStringLiteral("idea"));

        // Their next upload goes to the new name, and the old one never comes back.
        QFile more(QDir(otherRoot).filePath(QStringLiteral("more.txt")));
        QVERIFY(more.open(QIODevice::WriteOnly));
        more.write("more\n");
        more.close();
        gitIn({QStringLiteral("add"), QStringLiteral("more.txt")});
        gitIn({QStringLiteral("commit"), QStringLiteral("-q"), QStringLiteral("-m"), QStringLiteral("More")});
        runOk(other.refreshStatus());
        runOk(other.sync());
        QCOMPARE(QString::fromUtf8(m_repo->git({QStringLiteral("--git-dir"), m_onlineUrl, QStringLiteral("log"), QStringLiteral("-1"),
                                                QStringLiteral("--format=%s"), QStringLiteral("concept")})).trimmed(),
                 QStringLiteral("More"));
        QVERIFY(!QString::fromUtf8(m_repo->git({QStringLiteral("--git-dir"), m_onlineUrl, QStringLiteral("for-each-ref"),
                                                QStringLiteral("--format=%(refname)"), QStringLiteral("refs/heads")}))
                     .contains(QStringLiteral("refs/heads/idea")));

        // A teammate whose Sync comes first (no check in between) follows it too.
        runOk(m_service->sync());
        runOk(m_service->renameVersion(QStringLiteral("concept"), QStringLiteral("final")));
        runOk(other.sync());
        QCOMPARE(other.state()->status().versionName, QStringLiteral("final"));
    }

    void syncFirstBeforeRenamingOnline()
    {
        runOk(m_service->publishProject(m_onlineUrl));
        runOk(m_service->createVersion(QStringLiteral("idea")));
        m_repo->writeFile(QStringLiteral("idea.txt"), "idea\n");
        m_repo->commitAll(QStringLiteral("Idea"));
        refresh();
        runOk(m_service->sync());
        m_repo->writeFile(QStringLiteral("idea.txt"), "better idea\n");
        m_repo->commitAll(QStringLiteral("Better idea"));
        refresh();

        const auto refused = track(m_service->renameVersion(QStringLiteral("idea"), QStringLiteral("concept")));
        QTRY_VERIFY_WITH_TIMEOUT(refused->finished, 60000);
        QCOMPARE(refused->error.id, QStringLiteral("guard_syncBeforeRenaming"));
        refresh();
        QCOMPARE(state().versionName, QStringLiteral("idea"));
        QVERIFY(QString::fromUtf8(m_repo->git({QStringLiteral("--git-dir"), m_onlineUrl, QStringLiteral("for-each-ref"),
                                               QStringLiteral("--format=%(refname)"), QStringLiteral("refs/heads")}))
                    .contains(QStringLiteral("refs/heads/idea")));

        const auto main = track(m_service->renameVersion(QStringLiteral("main"), QStringLiteral("trunk")));
        QTRY_VERIFY_WITH_TIMEOUT(main->finished, 60000);
        QCOMPARE(main->error.id, QStringLiteral("guard_renameMainOnline"));
    }

    void syncFollowsARenameTheHostMade()
    {
        runOk(m_service->publishProject(m_onlineUrl));
        runOk(m_service->createVersion(QStringLiteral("idea")));
        m_repo->writeFile(QStringLiteral("idea.txt"), "idea\n");
        m_repo->commitAll(QStringLiteral("Idea"));
        refresh();
        runOk(m_service->sync());
        m_repo->git({QStringLiteral("--git-dir"), m_onlineUrl, QStringLiteral("branch"), QStringLiteral("-m"), QStringLiteral("idea"),
                     QStringLiteral("concept")});

        runOk(m_service->renameVersion(QStringLiteral("idea"), QStringLiteral("concept")));
        QCOMPARE(state().versionName, QStringLiteral("concept"));
        QCOMPARE(state().upstream, QStringLiteral("origin/concept"));
        QVERIFY(!QString::fromUtf8(m_repo->git({QStringLiteral("--git-dir"), m_onlineUrl, QStringLiteral("for-each-ref"),
                                                QStringLiteral("refs/gitease/renames")})).trimmed().isEmpty());
        runOk(m_service->sync());
    }

    void syncGoesThroughTheChosenServer()
    {
        runOk(m_service->publishProject(m_onlineUrl));
        const QString originTip = onlineHead();
        const QString studioUrl = QDir(m_onlineDir->path()).filePath(QStringLiteral("stüdyo kopyası.git"));
        m_repo->git({QStringLiteral("init"), QStringLiteral("-q"), QStringLiteral("--bare"), QStringLiteral("--initial-branch=main"), studioUrl});
        QString studio;
        runOk(m_service->addServer(studioUrl, QStringLiteral("Stüdyo"), [&studio](const QString &remote) { studio = remote; }));
        QVERIFY(!studio.isEmpty() && studio != QLatin1StringView("origin"));
        QList<ServerInfo> servers;
        runOk(m_service->loadServers([&servers](const QList<ServerInfo> &found) { servers = found; }));
        QCOMPARE(servers.size(), 2);
        QCOMPARE(servers.at(0).remote, QStringLiteral("origin"));
        QVERIFY(servers.at(0).chosen);
        QCOMPARE(servers.at(1).label, QStringLiteral("Stüdyo"));

        // Unsaved work belongs to this server's version: switching waits until it's saved.
        m_repo->writeFile(QStringLiteral("unsaved.txt"), "not yet\n");
        refresh();
        const auto refused = track(m_service->switchServer(studio));
        QTRY_VERIFY_WITH_TIMEOUT(refused->finished, 60000);
        QCOMPARE(refused->error.id, QStringLiteral("guard_saveBeforeSwitchingServer"));
        QFile::remove(QDir(m_repo->root()).filePath(QStringLiteral("unsaved.txt")));
        refresh();

        // An empty server starts with the version in front; Sync uploads it there alone.
        runOk(m_service->switchServer(studio));
        QCOMPARE(m_service->state()->server(), studio);
        QCOMPARE(state().versionName, QStringLiteral("main"));
        QCOMPARE(state().remoteUrl, studioUrl);
        m_repo->writeFile(QStringLiteral("studio.txt"), "only for the studio\n");
        m_repo->commitAll(QStringLiteral("Studio work"));
        refresh();
        runOk(m_service->sync());
        QCOMPARE(QString::fromUtf8(m_repo->git({QStringLiteral("--git-dir"), studioUrl, QStringLiteral("log"), QStringLiteral("-1"),
                                                QStringLiteral("--format=%s"), QStringLiteral("main")})).trimmed(),
                 QStringLiteral("Studio work"));
        QCOMPARE(onlineHead(), originTip); // the other team is left alone
        QCOMPARE(state().upstream, studio + QStringLiteral("/main"));
        // The team's records come from the chosen server alone, kept apart from origin's.
        runOk(m_service->publishPresence(PresenceStatus::Online, {}));
        QVERIFY(!QString::fromUtf8(m_repo->git({QStringLiteral("--git-dir"), studioUrl, QStringLiteral("for-each-ref"),
                                                QStringLiteral("refs/gitease/presence")})).trimmed().isEmpty());
        QVERIFY(QString::fromUtf8(m_repo->git({QStringLiteral("--git-dir"), m_onlineUrl, QStringLiteral("for-each-ref"),
                                               QStringLiteral("refs/gitease/presence")})).trimmed().isEmpty());

        // Back on origin: its own copy, without the studio's snapshot; a Sync there doesn't carry it over.
        runOk(m_service->switchServer(QStringLiteral("origin")));
        QCOMPARE(state().versionName, QStringLiteral("main"));
        QCOMPARE(head(), originTip);
        QVERIFY(!QFileInfo::exists(QDir(m_repo->root()).filePath(QStringLiteral("studio.txt"))));
        runOk(m_service->sync());
        QCOMPARE(onlineHead(), originTip);

        // The deliberate way the two teams' work meets: bring the studio's main into origin's.
        BringInPreview preview;
        runOk(m_service->previewBringIn(Servers::joinSource(studio, QStringLiteral("main")), [&preview](const BringInPreview &found) { preview = found; }));
        QCOMPARE(preview.snapshots.size(), 1);
        QCOMPARE(preview.snapshots.first().subject, QStringLiteral("Studio work"));
        runOk(m_service->bringInVersion(Servers::joinSource(studio, QStringLiteral("main"))));
        QVERIFY(QFileInfo::exists(QDir(m_repo->root()).filePath(QStringLiteral("studio.txt"))));
        runOk(m_service->sync());
        QVERIFY(onlineHead() != originTip);
        QVERIFY(QString::fromUtf8(m_repo->git({QStringLiteral("--git-dir"), m_onlineUrl, QStringLiteral("log"), QStringLiteral("--format=%s"),
                                               QStringLiteral("main")}))
                    .contains(QStringLiteral("Studio work")));
        // The choice is remembered for the next opening.
        runOk(m_service->switchServer(studio));
        runOk(m_service->openRepository(m_repo->root()));
        QCOMPARE(m_service->state()->server(), studio);
        QCOMPARE(state().remoteUrl, studioUrl);
        runOk(m_service->sync()); // the studio's copy is behind nothing it hasn't got

        // Removing: never the one in use or the first; another one goes once nothing is only on this computer.
        const auto inUse = track(m_service->removeServer(studio));
        QTRY_VERIFY_WITH_TIMEOUT(inUse->finished, 60000);
        QCOMPARE(inUse->error.id, QStringLiteral("guard_serverInUse"));
        runOk(m_service->switchServer(QStringLiteral("origin")));
        runOk(m_service->removeServer(studio));
        runOk(m_service->loadServers([&servers](const QList<ServerInfo> &found) { servers = found; }));
        QCOMPARE(servers.size(), 1);
        QVERIFY(QString::fromUtf8(m_repo->git({QStringLiteral("for-each-ref"), QStringLiteral("refs/heads")})).count(QLatin1Char('@')) == 0);
        // Nothing was deleted online.
        QCOMPARE(QString::fromUtf8(m_repo->git({QStringLiteral("--git-dir"), studioUrl, QStringLiteral("log"), QStringLiteral("-1"),
                                                QStringLiteral("--format=%s"), QStringLiteral("main")})).trimmed(),
                 QStringLiteral("Studio work"));
    }

    void syncKeepsABackupCopyUpToDate()
    {
        runOk(m_service->publishProject(m_onlineUrl));
        const QString backupUrl = QDir(m_onlineDir->path()).filePath(QStringLiteral("yedek.git"));
        m_repo->git({QStringLiteral("init"), QStringLiteral("-q"), QStringLiteral("--bare"), QStringLiteral("--initial-branch=main"), backupUrl});
        QString backup;
        runOk(m_service->addServer(backupUrl, QStringLiteral("Yedek"), [&backup](const QString &remote) { backup = remote; }));
        runOk(m_service->setServerCopyOnly(backup, true));
        QList<ServerInfo> servers;
        runOk(m_service->loadServers([&servers](const QList<ServerInfo> &found) { servers = found; }));
        QVERIFY(servers.at(1).copyOnly);
        const auto refused = track(m_service->switchServer(backup));
        QTRY_VERIFY_WITH_TIMEOUT(refused->finished, 60000);
        QCOMPARE(refused->error.id, QStringLiteral("guard_serverIsCopy"));

        m_repo->writeFile(QStringLiteral("backed.txt"), "kept twice\n");
        m_repo->commitAll(QStringLiteral("Backed up"));
        refresh();
        runOk(m_service->sync());
        const auto backupHead = [&] {
            return QString::fromUtf8(m_repo->git({QStringLiteral("--git-dir"), backupUrl, QStringLiteral("rev-parse"), QStringLiteral("main")})).trimmed();
        };
        QCOMPARE(backupHead(), head());
        QVERIFY(m_service->state()->skippedCopies().isEmpty());

        // Someone changed the copy elsewhere: it is never forced, only left alone and named.
        TempRepo stranger(QStringLiteral("yabancı"));
        stranger.git({QStringLiteral("remote"), QStringLiteral("add"), QStringLiteral("origin"), backupUrl});
        stranger.git({QStringLiteral("fetch"), QStringLiteral("-q"), QStringLiteral("origin")});
        stranger.git({QStringLiteral("reset"), QStringLiteral("-q"), QStringLiteral("--hard"), QStringLiteral("origin/main")});
        stranger.writeFile(QStringLiteral("elsewhere.txt"), "x\n");
        stranger.commitAll(QStringLiteral("Changed on the copy"));
        stranger.git({QStringLiteral("push"), QStringLiteral("-q"), QStringLiteral("origin"), QStringLiteral("HEAD:main")});
        const QString theirs = backupHead();
        m_repo->writeFile(QStringLiteral("backed.txt"), "kept twice, again\n");
        m_repo->commitAll(QStringLiteral("More"));
        refresh();
        runOk(m_service->sync());
        QCOMPARE(onlineHead(), head());          // the server in use got it
        QCOMPARE(backupHead(), theirs);          // the copy was left as it was
        QCOMPARE(m_service->state()->skippedCopies(), QStringList{QStringLiteral("Yedek")});
    }

    void serverNamesAndLabels()
    {
        QCOMPARE(Servers::defaultLabel(QStringLiteral("https://github.com/a/b.git")), QStringLiteral("GitHub"));
        QCOMPARE(Servers::defaultLabel(QStringLiteral("git@gitlab.com:a/b.git")), QStringLiteral("GitLab"));
        QCOMPARE(Servers::defaultLabel(QStringLiteral("https://git.studio.example/a/b.git")), QStringLiteral("git.studio.example"));
        QCOMPARE(Servers::remoteNameFor(QStringLiteral("https://gitlab.com/a/b.git"), {QStringLiteral("origin")}), QStringLiteral("gitlab"));
        QCOMPARE(Servers::remoteNameFor(QStringLiteral("https://git.studio.example/a/b.git"), {}), QStringLiteral("studio"));
        QCOMPARE(Servers::remoteNameFor(QStringLiteral("https://gitlab.com/c/d.git"), {QStringLiteral("gitlab")}), QStringLiteral("gitlab-2"));
        QCOMPARE(Servers::remoteNameFor(QStringLiteral("https://origin.example/a.git"), {}), QStringLiteral("server"));
    }

    void theFirstServerIsOriginElseTheFirstRemoteWithAnAddress()
    {
        const QString urls = QStringLiteral("remote.GitHub.url https://github.com/a/b.git\nremote.studio.url https://git.studio.example/b.git\n");
        const QStringList remotes = Servers::remotesWithAddress(urls + QStringLiteral("remote.empty.url\n"));
        QCOMPARE(remotes, (QStringList{QStringLiteral("GitHub"), QStringLiteral("studio")}));
        QCOMPARE(Servers::firstServer(remotes), QStringLiteral("GitHub"));
        QCOMPARE(Servers::firstServer(remotes + QStringList{QStringLiteral("origin")}), QStringLiteral("origin"));
        QCOMPARE(Servers::firstServer({}), QString());
        QCOMPARE(Servers::inUse(remotes, QStringLiteral("studio")), QStringLiteral("studio"));
        QCOMPARE(Servers::inUse(remotes, QStringLiteral("origin")), QStringLiteral("GitHub"));
        QCOMPARE(Servers::inUse(remotes, QString()), QStringLiteral("GitHub"));

        const QString config = QStringLiteral("remote.GitHub.url https://github.com/a/b.git\n"
                                              "remote.GitHub.fetch +refs/heads/*:refs/remotes/GitHub/*\n"
                                              "remote.origin.fetch +refs/gitease/lock/*:refs/gitease/online/lock/*\n"
                                              "remote.origin.fetch +refs/gitease/shared/*:refs/gitease/online/shared/*\n"
                                              "remote.mine.fetch +refs/heads/*:refs/remotes/mine/*\n");
        QCOMPARE(Servers::abandonedRemotes(config), QStringList{QStringLiteral("origin")});
    }

    void syncWorksWhenTheOnlyRemoteIsNotOrigin()
    {
        m_repo->git({QStringLiteral("remote"), QStringLiteral("add"), QStringLiteral("GitHub"), m_onlineUrl});
        m_repo->git({QStringLiteral("push"), QStringLiteral("-q"), QStringLiteral("GitHub"), QStringLiteral("HEAD:refs/heads/main")});
        // What an older GitEase left behind: origin with only its own fetch rules, and a copy named after the server.
        m_repo->git({QStringLiteral("config"), QStringLiteral("--add"), QStringLiteral("remote.origin.fetch"),
                     QStringLiteral("+refs/gitease/lock/*:refs/gitease/online/lock/*")});
        const QString id = m_service->state()->personalId();
        m_repo->git({QStringLiteral("switch"), QStringLiteral("-q"), QStringLiteral("-c"),
                     QStringLiteral("gitease/%1@GitHub/main").arg(id)});
        m_repo->writeFile(QStringLiteral("later.txt"), "later\n");
        m_repo->commitAll(QStringLiteral("Later"));
        runOk(m_service->openRepository(m_repo->root()));

        QCOMPARE(m_service->state()->server(), QStringLiteral("GitHub"));
        QCOMPARE(state().versionName, QStringLiteral("main"));
        QCOMPARE(state().branch, QStringLiteral("gitease/%1/main").arg(id));
        QVERIFY(!QString::fromUtf8(m_repo->git({QStringLiteral("remote")})).contains(QStringLiteral("origin")));
        runOk(m_service->sync());
        QCOMPARE(onlineHead(), head());
    }

    void syncAsksBeforeUploadingAVersionRemovedOnline()
    {
        runOk(m_service->publishProject(m_onlineUrl));
        runOk(m_service->createVersion(QStringLiteral("idea")));
        m_repo->writeFile(QStringLiteral("idea.txt"), "idea\n");
        m_repo->commitAll(QStringLiteral("Idea"));
        refresh();
        runOk(m_service->sync());
        m_repo->git({QStringLiteral("--git-dir"), m_onlineUrl, QStringLiteral("branch"), QStringLiteral("-D"), QStringLiteral("idea")});

        const auto stopped = track(m_service->sync());
        QTRY_VERIFY_WITH_TIMEOUT(stopped->finished, 60000);
        QVERIFY(!stopped->succeeded());
        QCOMPARE(stopped->error.id, QStringLiteral("guard_versionGoneOnline"));
        QVERIFY(m_repo->git({QStringLiteral("--git-dir"), m_onlineUrl, QStringLiteral("for-each-ref"), QStringLiteral("refs/heads/idea")}).trimmed().isEmpty());

        runOk(m_service->uploadVersionAgain());
        QVERIFY(!m_repo->git({QStringLiteral("--git-dir"), m_onlineUrl, QStringLiteral("for-each-ref"), QStringLiteral("refs/heads/idea")}).trimmed().isEmpty());
    }

    void syncedCopiesCanBeTidiedAway()
    {
        runOk(m_service->publishProject(m_onlineUrl));
        runOk(m_service->createVersion(QStringLiteral("idea")));
        runOk(m_service->sync());
        runOk(m_service->createVersion(QStringLiteral("mine")));
        m_repo->writeFile(QStringLiteral("mine.txt"), "mine\n");
        m_repo->commitAll(QStringLiteral("Mine"));
        refresh();
        runOk(m_service->switchVersion(QStringLiteral("main")));

        QStringList candidates;
        runOk(m_service->loadTidyCandidates([&candidates](const QStringList &found) { candidates = found; }));
        QCOMPARE(candidates, QStringList{QStringLiteral("idea")});
        runOk(m_service->forgetCopies({QStringLiteral("idea"), QStringLiteral("mine")}));
        QVERIFY(m_repo->git({QStringLiteral("for-each-ref"), QStringLiteral("refs/heads/") + copyOf(QStringLiteral("idea"))}).trimmed().isEmpty());
        QVERIFY(!m_repo->git({QStringLiteral("for-each-ref"), QStringLiteral("refs/heads/") + copyOf(QStringLiteral("mine"))}).trimmed().isEmpty());
        runOk(m_service->switchVersion(QStringLiteral("idea")));
        QCOMPARE(state().versionName, QStringLiteral("idea"));
    }

    void publishThenCompareTheProjectFiles()
    {
        ProjectFiles online;
        runOk(m_service->loadProjectFiles(ProjectSide::Online, [&online](const ProjectFiles &files) { online = files; }));
        QVERIFY(!online.available);

        runOk(m_service->publishProject(m_onlineUrl));
        m_repo->writeFile(QStringLiteral("story.txt"), "line one\nchanged here\nline three\n");
        m_repo->writeFile(QStringLiteral("yeni dosya.txt"), "new\n");
        refresh();
        teammateSaves(QStringLiteral("only online.txt"), "theirs\n", QStringLiteral("Teammate file"));
        runOk(m_service->checkOnline());

        runOk(m_service->loadProjectFiles(ProjectSide::Online, [&online](const ProjectFiles &files) { online = files; }));
        QVERIFY(online.available);
        QStringList onlinePaths;
        for (const ProjectFile &file : online.files)
            onlinePaths.append(file.path);
        onlinePaths.sort();
        QCOMPARE(onlinePaths, (QStringList{QStringLiteral("only online.txt"), QStringLiteral("story.txt")}));
        QCOMPARE(online.files.at(online.files.at(0).path == QStringLiteral("story.txt") ? 0 : 1).size, 29);

        ProjectFiles here;
        runOk(m_service->loadProjectFiles(ProjectSide::ThisComputer, [&here](const ProjectFiles &files) { here = files; }));
        QStringList herePaths;
        for (const ProjectFile &file : here.files)
            herePaths.append(file.path);
        herePaths.sort();
        QCOMPARE(herePaths, (QStringList{QStringLiteral("story.txt"), QStringLiteral("yeni dosya.txt")}));

        QList<FileChange> differences;
        runOk(m_service->loadOnlineDifferences([&differences](const QList<FileChange> &files) { differences = files; }));
        QHash<QString, ChangeKind> kinds;
        for (const FileChange &file : differences)
            kinds.insert(file.path, file.kind);
        QCOMPARE(kinds.size(), 3);
        QCOMPARE(kinds.value(QStringLiteral("story.txt")), ChangeKind::Modified);
        QCOMPARE(kinds.value(QStringLiteral("yeni dosya.txt")), ChangeKind::New);
        QCOMPARE(kinds.value(QStringLiteral("only online.txt")), ChangeKind::Deleted);

        FileDiff preview;
        const FileChange story{QStringLiteral("story.txt"), {}, ChangeKind::Modified, '.', 'M'};
        runOk(m_service->loadProjectFilePreview(story, ProjectSide::Online, false, [&preview](const FileDiff &diff) { preview = diff; }));
        QVERIFY(preview.asFile);
        QCOMPARE(preview.kind, FileDiff::Kind::Text);
        runOk(m_service->loadProjectFilePreview(story, ProjectSide::ThisComputer, true, [&preview](const FileDiff &diff) { preview = diff; }));
        QVERIFY(!preview.asFile);
        QCOMPARE(preview.kind, FileDiff::Kind::Text);
        QVERIFY(!preview.hunks.isEmpty());
    }

    void syncReplaysUnpublishedSnapshotsAfterTheOnlineOnes()
    {
        runOk(m_service->publishProject(m_onlineUrl));
        teammateSaves(QStringLiteral("notes.txt"), "from the teammate\n", QStringLiteral("Teammate notes"));
        m_repo->writeFile(QStringLiteral("story.txt"), "line one\nline two changed here\nline three\n");
        m_repo->commitAll(QStringLiteral("My story edit"));
        m_repo->writeFile(QStringLiteral("draft.txt"), "unsaved idea\n"); // unsaved work must survive
        refresh();

        runOk(m_service->sync());
        QCOMPARE(head(), onlineHead());
        QCOMPARE(m_repo->git({QStringLiteral("rev-list"), QStringLiteral("--merges"), QStringLiteral("--count"), QStringLiteral("HEAD")}).trimmed(),
                 QByteArray("0")); // one straight line: no merge snapshot
        QCOMPARE(subjectOf(QStringLiteral("HEAD")), QStringLiteral("My story edit"));
        QCOMPARE(subjectOf(QStringLiteral("HEAD~1")), QStringLiteral("Teammate notes"));
        QCOMPARE(m_repo->readFile(QStringLiteral("draft.txt")), QByteArray("unsaved idea\n"));
        QVERIFY(!state().needsDecisions());
        QVERIFY(!m_repo->git({QStringLiteral("for-each-ref"), QStringLiteral("refs/gitease/before-sync/")}).isEmpty());
    }

    void syncWaitsForDecisionsThenContinues()
    {
        runOk(m_service->publishProject(m_onlineUrl));
        teammateSaves(QStringLiteral("story.txt"), "line one\nline two by the teammate\nline three\n", QStringLiteral("Teammate story"));
        m_repo->writeFile(QStringLiteral("story.txt"), "line one\nline two by me\nline three\n");
        m_repo->commitAll(QStringLiteral("My story"));
        refresh();

        runOk(m_service->sync());
        QVERIFY(state().replaying);
        QVERIFY(state().needsDecisions());
        QVERIFY(state().hasConflicts());
        QCOMPARE(state().versionName, QStringLiteral("main"));
        QCOMPARE(state().syncVersion, QStringLiteral("main"));
        QVERIFY(!state().isVisiting());

        FileDiff preview;
        const FileChange conflicted = state().files.first();
        runOk(m_service->loadDiff(conflicted, [&](const FileDiff &diff) { preview = diff; }));
        const auto containsText = [&](const char *text, DiffLine::Type type) {
            for (const DiffHunk &hunk : preview.hunks) {
                for (const DiffLine &line : hunk.lines) {
                    if (line.type == type && line.text.contains(QLatin1StringView(text)))
                        return true;
                }
            }
            return false;
        };
        QVERIFY(containsText("by me", DiffLine::Type::Removed));        // left side: yours
        QVERIFY(containsText("by the teammate", DiffLine::Type::Added)); // right side: theirs

        runOk(m_service->resolveConflict(QStringLiteral("story.txt"), ConflictChoice::Mine));
        runOk(m_service->finishDecisions());
        QVERIFY(!state().needsDecisions());
        QVERIFY(state().syncVersion.isEmpty());
        QCOMPARE(m_repo->readFile(QStringLiteral("story.txt")), QByteArray("line one\nline two by me\nline three\n"));
        QCOMPARE(head(), onlineHead());
        QCOMPARE(subjectOf(QStringLiteral("HEAD~1")), QStringLiteral("Teammate story")); // theirs is kept in history
    }

    void syncCanBeCancelledWhileDeciding()
    {
        runOk(m_service->publishProject(m_onlineUrl));
        teammateSaves(QStringLiteral("story.txt"), "line one\nline two by the teammate\nline three\n", QStringLiteral("Teammate story"));
        m_repo->writeFile(QStringLiteral("story.txt"), "line one\nline two by me\nline three\n");
        m_repo->commitAll(QStringLiteral("My story"));
        const QByteArray before = head();
        m_repo->writeFile(QStringLiteral("draft.txt"), "unsaved idea\n");
        refresh();

        runOk(m_service->sync());
        QVERIFY(state().replaying);
        QVERIFY(!m_repo->exists(QStringLiteral("draft.txt"))); // put aside while syncing
        runOk(m_service->cancelDecisions());
        QVERIFY(!state().needsDecisions());
        QVERIFY(state().syncVersion.isEmpty());
        QCOMPARE(head(), before);
        QCOMPARE(m_repo->readFile(QStringLiteral("draft.txt")), QByteArray("unsaved idea\n"));
        QCOMPARE(state().behindCount, 1); // their snapshot is still waiting online
    }

    void syncPublishesANewVersion()
    {
        runOk(m_service->publishProject(m_onlineUrl));
        runOk(m_service->createVersion(QStringLiteral("cover-ideas")));
        m_repo->writeFile(QStringLiteral("cover.txt"), "orange\n");
        m_repo->commitAll(QStringLiteral("Orange cover"));
        refresh();
        runOk(m_service->sync());
        QCOMPARE(m_repo->git({QStringLiteral("rev-parse"), QStringLiteral("refs/remotes/origin/cover-ideas")}).trimmed(), head());
        QCOMPARE(state().upstream, QStringLiteral("origin/cover-ideas"));
    }

    // ---- Lining versions up ----

    void syncLineUpPutsEveryVersionOnOneSnapshotAndUploadsThem()
    {
        runOk(m_service->publishProject(m_onlineUrl));
        for (const QString &version : {QStringLiteral("art"), QStringLiteral("dev")}) {
            runOk(m_service->createVersion(version));
            m_repo->writeFile(version + QStringLiteral(".txt"), version.toUtf8() + "\n");
            m_repo->commitAll(QStringLiteral("Work on ") + version);
            refresh();
            runOk(m_service->sync());
            runOk(m_service->switchVersion(QStringLiteral("main")));
        }
        m_repo->writeFile(QStringLiteral("main.txt"), "main\n");
        m_repo->commitAll(QStringLiteral("Work on main"));
        m_repo->writeFile(QStringLiteral("story.txt"), "unsaved while lining up\n");
        refresh();
        const QString tipsBefore = state().versionTips;

        runOk(m_service->lineUpVersions({QStringLiteral("art"), QStringLiteral("dev")}, true));
        QVERIFY(!state().needsDecisions());
        QVERIFY(state().lineUpPending.isEmpty());
        QVERIFY(!tipsBefore.isEmpty());
        QVERIFY(state().versionTips != tipsBefore);
        for (const QString &version : {QStringLiteral("art"), QStringLiteral("dev")}) {
            QCOMPARE(m_repo->git({QStringLiteral("rev-parse"), copyOf(version)}).trimmed(), head());
            QCOMPARE(m_repo->git({QStringLiteral("--git-dir"), m_onlineUrl, QStringLiteral("rev-parse"), version}).trimmed(), head());
        }
        QCOMPARE(onlineHead(), head());
        for (const char *file : {"art.txt", "dev.txt", "main.txt"})
            QVERIFY(m_repo->exists(QString::fromLatin1(file)));
        QCOMPARE(m_repo->readFile(QStringLiteral("story.txt")), QByteArray("unsaved while lining up\n"));
        // art and dev were uploaded, so they are joined; main's own snapshot went on top of art's.
        QCOMPARE(m_repo->git({QStringLiteral("rev-list"), QStringLiteral("--count"), QStringLiteral("--merges"), QStringLiteral("HEAD")}).trimmed(),
                 QByteArray("1"));
        QVERIFY(m_service->state()->putAside().isEmpty());
    }

    void syncLineUpWaitsForDecisionsThenCarriesOn()
    {
        runOk(m_service->publishProject(m_onlineUrl));
        runOk(m_service->createVersion(QStringLiteral("art")));
        m_repo->writeFile(QStringLiteral("story.txt"), "line one\nart's line two\nline three\n");
        m_repo->commitAll(QStringLiteral("Art's line"));
        refresh();
        runOk(m_service->sync());
        runOk(m_service->switchVersion(QStringLiteral("main")));
        runOk(m_service->createVersion(QStringLiteral("dev")));
        m_repo->writeFile(QStringLiteral("dev.txt"), "dev\n");
        m_repo->commitAll(QStringLiteral("Dev work"));
        refresh();
        runOk(m_service->switchVersion(QStringLiteral("main")));
        m_repo->writeFile(QStringLiteral("story.txt"), "line one\nmain's line two\nline three\n");
        m_repo->commitAll(QStringLiteral("Main's line"));
        refresh();

        runOk(m_service->lineUpVersions({QStringLiteral("art"), QStringLiteral("dev")}, true));
        QVERIFY(state().hasConflicts());
        QCOMPARE(state().bringInVersion, QStringLiteral("art"));
        QVERIFY(!state().lineUpPending.isEmpty());

        runOk(m_service->resolveConflict(QStringLiteral("story.txt"), ConflictChoice::Mine));
        runOk(m_service->finishDecisions());
        QVERIFY(!state().needsDecisions());
        QVERIFY(state().lineUpPending.isEmpty());
        QCOMPARE(m_repo->readFile(QStringLiteral("story.txt")), QByteArray("line one\nmain's line two\nline three\n"));
        QVERIFY(m_repo->exists(QStringLiteral("dev.txt")));
        for (const QString &version : {QStringLiteral("art"), QStringLiteral("dev")}) {
            QCOMPARE(m_repo->git({QStringLiteral("rev-parse"), copyOf(version)}).trimmed(), head());
            QCOMPARE(m_repo->git({QStringLiteral("--git-dir"), m_onlineUrl, QStringLiteral("rev-parse"), version}).trimmed(), head());
        }
        QCOMPARE(onlineHead(), head());
    }

    void syncLineUpCancelledKeepsWhatWasDone()
    {
        runOk(m_service->publishProject(m_onlineUrl));
        runOk(m_service->createVersion(QStringLiteral("art")));
        m_repo->writeFile(QStringLiteral("story.txt"), "line one\nart's line two\nline three\n");
        m_repo->commitAll(QStringLiteral("Art's line"));
        refresh();
        runOk(m_service->sync());
        runOk(m_service->switchVersion(QStringLiteral("main")));
        m_repo->writeFile(QStringLiteral("story.txt"), "line one\nmain's line two\nline three\n");
        m_repo->commitAll(QStringLiteral("Main's line"));
        m_repo->writeFile(QStringLiteral("notes.txt"), "unsaved\n");
        refresh();
        const QByteArray before = head();

        runOk(m_service->lineUpVersions({QStringLiteral("art")}, true));
        QVERIFY(state().hasConflicts());
        runOk(m_service->cancelDecisions());
        QVERIFY(!state().needsDecisions());
        QVERIFY(state().lineUpPending.isEmpty());
        QVERIFY(state().bringInVersion.isEmpty());
        QCOMPARE(head(), before);
        QCOMPARE(m_repo->readFile(QStringLiteral("notes.txt")), QByteArray("unsaved\n"));
        QVERIFY(m_service->state()->putAside().isEmpty());
    }

    void lineUpPlanOrder()
    {
        const QSet<QString> refs{QStringLiteral("refs/heads/me/main"), QStringLiteral("refs/heads/me/art"), QStringLiteral("refs/remotes/origin/main"),
                                 QStringLiteral("refs/remotes/origin/art"), QStringLiteral("refs/remotes/origin/dev")};
        const auto branch = [](const QString &version) { return QStringLiteral("me/") + version; };
        const LineUpPlan plan = planLineUp({QStringLiteral("dev"), QStringLiteral("art"), QStringLiteral("main"), QStringLiteral("gone")},
                                           QStringLiteral("main"), refs, branch, QStringLiteral("origin"), true);
        QCOMPARE(plan.versions, QStringList({QStringLiteral("main"), QStringLiteral("dev"), QStringLiteral("art"), QStringLiteral("gone")}));
        QCOMPARE(plan.refs, QStringList({QStringLiteral("refs/remotes/origin/main"), QStringLiteral("refs/remotes/origin/dev"),
                                         QStringLiteral("refs/heads/me/art"), QStringLiteral("refs/remotes/origin/art")}));
        QCOMPARE(plan.names, QStringList({QStringLiteral("main"), QStringLiteral("dev"), QStringLiteral("art"), QStringLiteral("art")}));
        QCOMPARE(LineUpPlan::fromText(plan.toText()), plan);
        QVERIFY(LineUpPlan::fromText(QStringLiteral("not json")).isEmpty());
    }

private:
    void setUpProjects()
    {
        m_onlineDir = std::make_unique<QTemporaryDir>();
        QVERIFY(m_onlineDir->isValid());
        m_onlineUrl = QDir(m_onlineDir->path()).filePath(QStringLiteral("çevrimiçi kopya.git"));
        m_repo = std::make_unique<TempRepo>(QStringLiteral("yerel proje"));
        QVERIFY(m_repo->isValid());
        m_repo->git({QStringLiteral("init"), QStringLiteral("-q"), QStringLiteral("--bare"), QStringLiteral("--initial-branch=main"), m_onlineUrl});
        m_repo->writeFile(QStringLiteral("story.txt"), "line one\nline two\nline three\n");
        m_repo->commitAll(QStringLiteral("First snapshot"));
        m_service = std::make_unique<GitService>(GitExecutable{TempRepo::gitPath(), m_platform.get()});
        runOk(m_service->openRepository(m_repo->root()));
    }

    // A teammate downloads the project, saves one snapshot and uploads it.
    void teammateSaves(const QString &path, const QByteArray &content, const QString &message)
    {
        m_teammate = std::make_unique<TempRepo>(QStringLiteral("takım arkadaşı"));
        m_teammate->git({QStringLiteral("remote"), QStringLiteral("add"), QStringLiteral("origin"), m_onlineUrl});
        m_teammate->git({QStringLiteral("fetch"), QStringLiteral("-q"), QStringLiteral("origin")});
        m_teammate->git({QStringLiteral("reset"), QStringLiteral("-q"), QStringLiteral("--hard"), QStringLiteral("origin/main")});
        m_teammate->writeFile(path, content);
        m_teammate->commitAll(message);
        m_teammate->git({QStringLiteral("push"), QStringLiteral("-q"), QStringLiteral("origin"), QStringLiteral("HEAD:main")});
    }

    /// This person's copy of `version` (docs/03), as GitEase adopted it when the project opened.
    QString copyOf(const QString &version) const
    {
        const QString id = QString::fromUtf8(m_repo->git({QStringLiteral("config"), QStringLiteral("gitease.personalid")})).trimmed();
        return QStringLiteral("gitease/") + id + QLatin1Char('/') + version;
    }

    /// Puts a history lock held by `person` until `expires` straight into the online copy, as their GitEase would.
    void pushLock(const QString &person, const QDateTime &expires)
    {
        HistoryLock lock;
        lock.ownerId = QStringLiteral("mert");
        lock.ownerName = person;
        lock.version = QStringLiteral("main");
        lock.acquiredAt = expires.addSecs(-600);
        lock.expiresAt = expires;
        const QString json = m_repo->path(QStringLiteral("../lock.json"));
        QFile file(json);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(Coordination::serializeLock(lock));
        file.close();
        const QString blob = QString::fromUtf8(m_repo->git({QStringLiteral("--git-dir"), m_onlineUrl, QStringLiteral("hash-object"), QStringLiteral("-w"), json})).trimmed();
        QProcess mktree;
        mktree.start(TempRepo::gitPath(), {QStringLiteral("--git-dir"), m_onlineUrl, QStringLiteral("mktree")});
        mktree.write(QStringLiteral("100644 blob %1\tlock.json\n").arg(blob).toUtf8());
        mktree.closeWriteChannel();
        QVERIFY(mktree.waitForFinished(30000));
        const QString tree = QString::fromUtf8(mktree.readAllStandardOutput()).trimmed();
        const QString commit = QString::fromUtf8(m_repo->git({QStringLiteral("--git-dir"), m_onlineUrl, QStringLiteral("-c"), QStringLiteral("user.name=Mert"),
                                                              QStringLiteral("-c"), QStringLiteral("user.email=mert@example.com"), QStringLiteral("commit-tree"), tree,
                                                              QStringLiteral("-m"), QStringLiteral("lock")})).trimmed();
        m_repo->git({QStringLiteral("--git-dir"), m_onlineUrl, QStringLiteral("update-ref"), QStringLiteral("refs/gitease/lock/history"), commit});
    }

    const RepoStatus &state() const { return m_service->state()->status(); }
    QByteArray head() const { return m_repo->git({QStringLiteral("rev-parse"), QStringLiteral("HEAD")}).trimmed(); }
    QByteArray onlineHead() const
    {
        return m_repo->git({QStringLiteral("--git-dir"), m_onlineUrl, QStringLiteral("rev-parse"), QStringLiteral("main")}).trimmed();
    }
    QString subjectOf(const QString &revision) const
    {
        return QString::fromUtf8(m_repo->git({QStringLiteral("log"), QStringLiteral("-1"), QStringLiteral("--format=%s"), revision})).trimmed();
    }

    void refresh() { runOk(m_service->refreshStatus()); }

    /// The current version's history, as the Timeline rail loads it.
    Timeline loadHistory()
    {
        Timeline loaded;
        runOk(m_service->loadTimeline(false, [&loaded](const Timeline &timeline) { loaded = timeline; }));
        return loaded;
    }

    void runOk(GitOperation *operation)
    {
        const auto outcome = track(operation);
        QTRY_VERIFY_WITH_TIMEOUT(outcome->finished, 60000);
        QVERIFY2(outcome->succeeded(), qPrintable(outcome->error.title() + QLatin1Char('\n') + outcome->error.details));
    }

    QTemporaryDir m_configDir;
    std::unique_ptr<platform::IPlatform> m_platform;
    std::unique_ptr<QTemporaryDir> m_onlineDir;
    QString m_onlineUrl;
    std::unique_ptr<TempRepo> m_repo;
    std::unique_ptr<TempRepo> m_teammate;
    std::unique_ptr<GitService> m_service;
};

QTEST_GUILESS_MAIN(TestOnline)
#include "tst_online.moc"
