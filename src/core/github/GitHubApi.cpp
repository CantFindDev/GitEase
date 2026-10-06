#include "core/github/GitHub.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QUrlQuery>

#include <algorithm>

namespace gitease::core {
namespace {

constexpr int kPageSize = 100;
constexpr int kMaxPages = 5;

HttpRequest apiRequest(const QString &base, const QString &token, const QByteArray &method, const QString &pathAndQuery, const QByteArray &body)
{
    HttpRequest request;
    request.method = method;
    request.url = QUrl(base + pathAndQuery);
    request.headers.emplaceBack("Accept", "application/vnd.github+json");
    request.headers.emplaceBack("X-GitHub-Api-Version", "2022-11-28");
    request.headers.emplaceBack("Authorization", "Bearer " + token.toUtf8());
    if (!body.isEmpty())
        request.headers.emplaceBack("Content-Type", "application/json");
    request.body = body;
    return request;
}

void listPage(IHttpClient *http, const QString &base, const QString &token, int page, QList<HostRepository> collected, QObject *context,
              std::function<void(const QList<HostRepository> &, const HostError &)> onResult)
{
    const QString path = QStringLiteral("/user/repos?per_page=%1&page=%2&sort=pushed&affiliation=owner,collaborator,organization_member")
                             .arg(kPageSize)
                             .arg(page);
    http->send(apiRequest(base, token, "GET", path, {}), context,
               [http, base, token, page, collected = std::move(collected), context, onResult](const HttpResponse &response) mutable {
        const HostError error = GitHubApi::errorFrom(response);
        if (error.isError()) {
            onResult({}, error);
            return;
        }
        const QList<HostRepository> repositories = GitHubApi::parseRepositories(response.body);
        collected += repositories;
        if (repositories.size() == kPageSize && page < kMaxPages) {
            listPage(http, base, token, page + 1, std::move(collected), context, std::move(onResult));
            return;
        }
        std::stable_sort(collected.begin(), collected.end(),
                         [](const HostRepository &a, const HostRepository &b) { return a.pushedAt > b.pushedAt; });
        onResult(collected, {});
    });
}

} // namespace

GitHubApi::GitHubApi(IHttpClient &http, QString token, QString apiBase)
    : m_http(http)
    , m_token(std::move(token))
    , m_base(std::move(apiBase))
{
}

HttpRequest GitHubApi::request(const QByteArray &method, const QString &path, const QByteArray &body) const
{
    return apiRequest(m_base, m_token, method, path, body);
}

void GitHubApi::fetchUser(QObject *context, std::function<void(const HostAccount &, const HostError &)> onResult)
{
    IHttpClient *http = &m_http;
    const QString token = m_token;
    const QString base = m_base;
    m_http.send(request("GET", QStringLiteral("/user")), context, [http, base, token, context, onResult](const HttpResponse &response) {
        const HostError error = errorFrom(response);
        if (error.isError()) {
            onResult({}, error);
            return;
        }
        HostAccount user = parseUser(response.body);
        // A GitHub Enterprise Server keeps its private addresses under its own name.
        if (const QString site = QUrl(base).host(); site != QLatin1StringView("api.github.com") && user.id != 0)
            user.noReplyAddress = QStringLiteral("%1+%2@users.noreply.%3").arg(user.id).arg(user.login, site);
        if (!user.email.isEmpty()) {
            onResult(user, {});
            return;
        }
        // No public email: ask for the primary one (needs the user:email scope); fine if that fails.
        http->send(apiRequest(base, token, "GET", QStringLiteral("/user/emails"), {}), context,
                   [user, onResult](const HttpResponse &emails) mutable {
            if (emails.ok())
                user.email = parsePrimaryEmail(emails.body);
            onResult(user, {});
        });
    });
}

void GitHubApi::listRepositories(QObject *context,
                                 std::function<void(const QList<HostRepository> &, const HostError &)> onResult)
{
    listPage(&m_http, m_base, m_token, 1, {}, context, std::move(onResult));
}

void GitHubApi::createRepository(const QString &name, const QString &description, bool isPrivate, QObject *context,
                                 std::function<void(const HostRepository &, const HostError &)> onResult)
{
    QJsonObject body{{QStringLiteral("name"), name},
                     {QStringLiteral("description"), description},
                     {QStringLiteral("private"), isPrivate},
                     {QStringLiteral("auto_init"), false}};
    m_http.send(request("POST", QStringLiteral("/user/repos"), QJsonDocument(body).toJson(QJsonDocument::Compact)), context,
                [onResult](const HttpResponse &response) {
        const HostError error = errorFrom(response);
        if (error.isError())
            onResult({}, error);
        else
            onResult(parseRepository(response.body), {});
    });
}

void GitHubApi::renameBranch(const QString &fullName, const QString &from, const QString &to, QObject *context,
                             std::function<void(const HostError &)> onResult)
{
    const QString path = QStringLiteral("/repos/%1/branches/%2/rename")
                             .arg(fullName, QString::fromLatin1(QUrl::toPercentEncoding(from)));
    const QByteArray body = QJsonDocument(QJsonObject{{QStringLiteral("new_name"), to}}).toJson(QJsonDocument::Compact);
    m_http.send(request("POST", path, body), context,
                [onResult](const HttpResponse &response) { onResult(errorFrom(response)); });
}

QString GitHubApi::repositoryFromUrl(const QString &url)
{
    static const QRegularExpression pattern(QStringLiteral(
        "^(?:https?://(?:[^@/]+@)?github\\.com/|ssh://git@github\\.com/|git@github\\.com:)([^/\\s]+)/([^/\\s]+?)(?:\\.git)?/?$"),
                                            QRegularExpression::CaseInsensitiveOption);
    const QRegularExpressionMatch match = pattern.match(url.trimmed());
    return match.hasMatch() ? match.captured(1) + QLatin1Char('/') + match.captured(2) : QString();
}

HostError GitHubApi::errorFrom(const HttpResponse &response)
{
    if (!response.reachedServer())
        return {HostError::Kind::Offline, response.networkError};
    if (response.ok())
        return {};
    const QJsonObject object = QJsonDocument::fromJson(response.body).object();
    QString message = object.value(QStringLiteral("message")).toString();
    const QJsonArray errors = object.value(QStringLiteral("errors")).toArray();
    for (const QJsonValue &item : errors) {
        const QString detail = item.toObject().value(QStringLiteral("message")).toString();
        if (!detail.isEmpty())
            message += QStringLiteral(" (%1)").arg(detail);
    }
    switch (response.status) {
    case 401:
        return {HostError::Kind::SignedOut, message};
    case 403:
        return {HostError::Kind::NoPermission, message};
    case 404:
        return {HostError::Kind::NotFound, message};
    case 422:
        if (message.contains(QLatin1StringView("already exists"), Qt::CaseInsensitive))
            return {HostError::Kind::NameTaken, message};
        break;
    default:
        break;
    }
    return {HostError::Kind::Other, message.isEmpty() ? QStringLiteral("HTTP %1").arg(response.status) : message};
}

HostAccount GitHubApi::parseUser(const QByteArray &json)
{
    const QJsonObject object = QJsonDocument::fromJson(json).object();
    HostAccount user;
    user.id = qint64(object.value(QStringLiteral("id")).toDouble());
    user.login = object.value(QStringLiteral("login")).toString();
    user.name = object.value(QStringLiteral("name")).toString();
    user.email = object.value(QStringLiteral("email")).toString();
    user.avatarUrl = object.value(QStringLiteral("avatar_url")).toString();
    if (user.isValid())
        user.noReplyAddress = QStringLiteral("%1+%2@users.noreply.github.com").arg(user.id).arg(user.login);
    return user;
}

QString GitHubApi::parsePrimaryEmail(const QByteArray &json)
{
    const QJsonArray emails = QJsonDocument::fromJson(json).array();
    for (const QJsonValue &value : emails) {
        const QJsonObject email = value.toObject();
        if (email.value(QStringLiteral("primary")).toBool() && email.value(QStringLiteral("verified")).toBool())
            return email.value(QStringLiteral("email")).toString();
    }
    return {};
}

HostRepository GitHubApi::parseRepository(const QByteArray &json)
{
    const QJsonObject object = QJsonDocument::fromJson(json).object();
    HostRepository repository;
    repository.name = object.value(QStringLiteral("name")).toString();
    repository.fullName = object.value(QStringLiteral("full_name")).toString();
    repository.description = object.value(QStringLiteral("description")).toString();
    repository.cloneUrl = object.value(QStringLiteral("clone_url")).toString();
    repository.htmlUrl = object.value(QStringLiteral("html_url")).toString();
    repository.isPrivate = object.value(QStringLiteral("private")).toBool();
    repository.pushedAt = QDateTime::fromString(object.value(QStringLiteral("pushed_at")).toString(), Qt::ISODate);
    return repository;
}

QList<HostRepository> GitHubApi::parseRepositories(const QByteArray &json)
{
    QList<HostRepository> repositories;
    const QJsonArray array = QJsonDocument::fromJson(json).array();
    for (const QJsonValue &value : array) {
        HostRepository repository = parseRepository(QJsonDocument(value.toObject()).toJson(QJsonDocument::Compact));
        if (!repository.cloneUrl.isEmpty())
            repositories.append(repository);
    }
    return repositories;
}

} // namespace gitease::core
