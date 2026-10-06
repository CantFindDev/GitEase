#include "core/host/Host.h"

#include "core/github/GitHub.h"
#include "core/host/GitLabApi.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QUrlQuery>

namespace gitease::core {
namespace {

/// GitEase's application on gitlab.com (device sign-in enabled, not confidential, no secret). Public by
/// design, like GitHub's client id: the device flow needs no secret.
constexpr const char *kGitLabComClientId = "4cbc929644e7db7d9aeed16ab0fe07ec9a0819420fa6a92830ab6c4b948c4abf";
constexpr const char *kGitLabScopes = "api read_user write_repository";

/// `form` as a strictly percent-encoded POST to `url` (QUrlQuery leaves ':' and '/' as they are).
HttpRequest formPost(const QUrl &url, const QList<std::pair<QString, QString>> &form)
{
    HttpRequest request;
    request.method = "POST";
    request.url = url;
    request.headers.emplaceBack("Accept", "application/json");
    request.headers.emplaceBack("Content-Type", "application/x-www-form-urlencoded");
    QByteArrayList pairs;
    for (const auto &[key, value] : form)
        pairs.append(QUrl::toPercentEncoding(key) + '=' + QUrl::toPercentEncoding(value));
    request.body = pairs.join('&');
    return request;
}

/// `address` with `path` in place of its own.
QUrl withPath(const QUrl &address, const QString &path)
{
    QUrl url = address;
    url.setPath(path);
    url.setQuery(QString());
    return url;
}

} // namespace

QByteArray HostToken::serialize() const
{
    if (refresh.isEmpty() && !expiresAt.isValid())
        return access.toUtf8();
    QJsonObject object{{QStringLiteral("access"), access}, {QStringLiteral("refresh"), refresh}};
    if (expiresAt.isValid())
        object.insert(QStringLiteral("expiresAt"), expiresAt.toUTC().toString(Qt::ISODateWithMs));
    return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

HostToken HostToken::parse(const QByteArray &stored)
{
    HostToken token;
    if (!stored.startsWith('{')) {
        token.access = QString::fromUtf8(stored).trimmed();
        return token;
    }
    const QJsonObject object = QJsonDocument::fromJson(stored).object();
    token.access = object.value(QStringLiteral("access")).toString();
    token.refresh = object.value(QStringLiteral("refresh")).toString();
    token.expiresAt = QDateTime::fromString(object.value(QStringLiteral("expiresAt")).toString(), Qt::ISODateWithMs);
    return token;
}

Host Host::gitHub()
{
    Host host;
    host.m_kind = HostKind::GitHub;
    host.m_address = QUrl(QStringLiteral("https://github.com"));
    host.m_clientId = QString::fromLatin1(GitHub::kClientId);
    return host;
}

Host Host::gitLab(const QUrl &address, const QString &clientId)
{
    Host host;
    host.m_kind = HostKind::GitLab;
    // "git.studio.example/x" without a scheme reads as a bare path: take it as https.
    const QUrl full = address.scheme().isEmpty() ? QUrl(QStringLiteral("https://") + address.toString()) : address;
    const QUrl clean = full.adjusted(QUrl::RemovePath | QUrl::RemoveQuery | QUrl::RemoveFragment | QUrl::RemoveUserInfo);
    host.m_address = clean.isValid() && !clean.host().isEmpty() ? clean : QUrl();
    host.m_clientId = clientId;
    return host;
}

QString Host::gitLabComClientId()
{
    return QString::fromLatin1(kGitLabComClientId);
}

namespace {

/// Where serversNotGitLab keeps its list.
QString notGitLabPath(const QString &localFolder)
{
    return QDir(localFolder).filePath(QStringLiteral("not-gitlab.json"));
}

} // namespace

QStringList serversNotGitLab(const QString &localFolder)
{
    if (localFolder.isEmpty())
        return {};
    QFile file(notGitLabPath(localFolder));
    if (!file.open(QIODevice::ReadOnly))
        return {};
    QStringList hosts;
    for (const QJsonValue &value : QJsonDocument::fromJson(file.readAll()).object().value(QStringLiteral("servers")).toArray())
        hosts.append(value.toString().toLower());
    return hosts;
}

bool markNotGitLab(const QString &localFolder, const QString &hostId)
{
    if (localFolder.isEmpty() || hostId.isEmpty() || !QDir().mkpath(localFolder))
        return false;
    QStringList hosts = serversNotGitLab(localFolder);
    if (!hosts.contains(hostId.toLower()))
        hosts.append(hostId.toLower());
    QSaveFile file(notGitLabPath(localFolder));
    if (!file.open(QIODevice::WriteOnly))
        return false;
    file.write(QJsonDocument(QJsonObject{{QStringLiteral("servers"), QJsonArray::fromStringList(hosts)}}).toJson(QJsonDocument::Indented));
    return file.commit();
}

QString profileKindName(ProfileKind kind)
{
    switch (kind) {
    case ProfileKind::GitHub:
        return QStringLiteral("github");
    case ProfileKind::GitLab:
        return QStringLiteral("gitlab");
    case ProfileKind::Workspace:
        break;
    }
    return QStringLiteral("workspace");
}

ProfileKind profileKindFromName(const QString &name)
{
    if (name == QLatin1StringView("github"))
        return ProfileKind::GitHub;
    if (name == QLatin1StringView("gitlab"))
        return ProfileKind::GitLab;
    return ProfileKind::Workspace;
}

bool Host::allowedFor(ProfileKind kind, const QStringList &gitLabsHeld) const
{
    switch (kind) {
    case ProfileKind::Workspace:
        return isValid();
    case ProfileKind::GitHub:
        return isValid() && m_kind == HostKind::GitHub;
    case ProfileKind::GitLab:
        return isValid() && m_kind == HostKind::GitLab
               && (gitLabsHeld.isEmpty() || gitLabsHeld.contains(id(), Qt::CaseInsensitive));
    }
    return false;
}

Host Host::forRemote(const QString &remoteUrl)
{
    const QUrl url(remoteUrl.trimmed());
    if (url.scheme().compare(QLatin1StringView("https"), Qt::CaseInsensitive) != 0 || url.host().isEmpty())
        return {};
    const QString site = url.host().toLower();
    if (site == QLatin1StringView("github.com"))
        return gitHub();
    if (site == QLatin1StringView("gitlab.com"))
        return gitLab(QUrl(QStringLiteral("https://gitlab.com")), gitLabComClientId());
    return gitLab(url, QString());
}

bool Host::isKnownSite(const QString &remoteUrl)
{
    const QString site = QUrl(remoteUrl.trimmed()).host().toLower();
    return site == QLatin1StringView("github.com") || site == QLatin1StringView("gitlab.com");
}

QString Host::displayName() const
{
    if (m_kind == HostKind::GitHub)
        return QStringLiteral("GitHub");
    return id() == QLatin1StringView("gitlab.com") ? QStringLiteral("GitLab") : id();
}

QString Host::scopes() const
{
    return m_kind == HostKind::GitHub ? QString::fromLatin1(GitHub::kScopes) : QString::fromLatin1(kGitLabScopes);
}

QUrl Host::deviceCodeUrl() const
{
    return withPath(m_address, m_kind == HostKind::GitHub ? QStringLiteral("/login/device/code") : QStringLiteral("/oauth/authorize_device"));
}

QUrl Host::tokenUrl() const
{
    return withPath(m_address, m_kind == HostKind::GitHub ? QStringLiteral("/login/oauth/access_token") : QStringLiteral("/oauth/token"));
}

QUrl Host::verificationUrl() const
{
    return withPath(m_address, m_kind == HostKind::GitHub ? QStringLiteral("/login/device") : QStringLiteral("/oauth/device"));
}

QUrl Host::accessTokenPage() const
{
    if (m_kind == HostKind::GitHub)
        return withPath(m_address, QStringLiteral("/settings/tokens"));
    QUrl url = withPath(m_address, QStringLiteral("/-/user_settings/personal_access_tokens"));
    url.setQuery(QStringLiteral("name=GitEase&scopes=api,read_user,write_repository"));
    return url;
}

QString Host::keychainService() const
{
    if (m_kind == HostKind::GitHub)
        return QString::fromLatin1(GitHub::kKeychainService); // as it always was, so existing sign-ins stay
    return QStringLiteral("GitEase GitLab ") + id();
}

QString Host::gitUserName(const QString &login) const
{
    return m_kind == HostKind::GitHub ? login : QStringLiteral("oauth2");
}

bool Host::owns(const QString &remoteUrl) const
{
    const QUrl url(remoteUrl.trimmed());
    return isValid() && url.scheme().compare(QLatin1StringView("https"), Qt::CaseInsensitive) == 0
        && url.host().compare(id(), Qt::CaseInsensitive) == 0;
}

QString Host::repositoryFromUrl(const QString &remoteUrl) const
{
    if (m_kind == HostKind::GitHub)
        return GitHubApi::repositoryFromUrl(remoteUrl);
    // https://host/group/sub/name(.git), ssh://git@host/group/name.git or git@host:group/name.git
    static const QRegularExpression pattern(QStringLiteral("^(?:https?://(?:[^@/]+@)?([^/:]+)(?::\\d+)?/|ssh://[^@/]+@([^/:]+)(?::\\d+)?/|[^@/]+@([^/:]+):)(.+?)(?:\\.git)?/?$"),
                                            QRegularExpression::CaseInsensitiveOption);
    const QRegularExpressionMatch match = pattern.match(remoteUrl.trimmed());
    if (!match.hasMatch())
        return {};
    const QString host = match.captured(1) + match.captured(2) + match.captured(3);
    const QString path = match.captured(4);
    if (host.compare(id(), Qt::CaseInsensitive) != 0 || !path.contains(QLatin1Char('/')))
        return {};
    return path;
}

QUrl Host::signUpUrl() const
{
    if (m_kind == HostKind::GitHub)
        return QUrl(QString::fromLatin1(GitHub::kSignUpUrl));
    return id() == QLatin1StringView("gitlab.com") ? withPath(m_address, QStringLiteral("/users/sign_up")) : QUrl();
}

QUrl Host::profileUrl(const QString &login) const
{
    return withPath(m_address, QLatin1Char('/') + login);
}

std::unique_ptr<IHostApi> Host::api(IHttpClient &http, const QString &token) const
{
    if (m_kind == HostKind::GitHub)
        return std::make_unique<GitHubApi>(http, token);
    return std::make_unique<GitLabApi>(http, m_address, token);
}

void Host::renew(IHttpClient &http, const HostToken &token, QObject *context,
                 std::function<void(const HostToken &, const HostError &)> onResult) const
{
    if (token.refresh.isEmpty()) {
        onResult(token, {});
        return;
    }
    const QList<std::pair<QString, QString>> form{{QStringLiteral("grant_type"), QStringLiteral("refresh_token")},
                                                  {QStringLiteral("refresh_token"), token.refresh},
                                                  {QStringLiteral("client_id"), m_clientId}};
    http.send(formPost(tokenUrl(), form), context, [onResult](const HttpResponse &response) {
        if (!response.reachedServer()) {
            onResult({}, {HostError::Kind::Offline, response.networkError});
            return;
        }
        const HostToken fresh = tokenFromAnswer(response.body, QDateTime::currentDateTimeUtc());
        if (fresh.isEmpty()) {
            // invalid_grant: the refresh part was used up or revoked; a new sign-in is needed.
            const QString error = QJsonDocument::fromJson(response.body).object().value(QStringLiteral("error")).toString();
            onResult({}, {response.status == 400 || response.status == 401 ? HostError::Kind::SignedOut : HostError::Kind::Other, error});
            return;
        }
        onResult(fresh, {});
    });
}

HostToken Host::tokenFromAnswer(const QByteArray &json, const QDateTime &now)
{
    const QJsonObject answer = QJsonDocument::fromJson(json).object();
    HostToken token;
    token.access = answer.value(QStringLiteral("access_token")).toString();
    token.refresh = answer.value(QStringLiteral("refresh_token")).toString();
    const int seconds = answer.value(QStringLiteral("expires_in")).toInt(0);
    if (!token.access.isEmpty() && seconds > 0)
        token.expiresAt = now.addSecs(seconds);
    return token;
}

} // namespace gitease::core
