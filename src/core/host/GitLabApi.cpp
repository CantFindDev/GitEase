#include "core/host/GitLabApi.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>

namespace gitease::core {
namespace {

constexpr int kPageSize = 100;
constexpr int kMaxPages = 5;

/// `path` as the single URL segment GitLab takes for a project or branch ("group/sub/name" → "group%2Fsub%2Fname").
QString segment(const QString &path)
{
    return QString::fromLatin1(QUrl::toPercentEncoding(path));
}

/// Every message in a GitLab error body, flattened: {"message": {"name": ["has already been taken"]}}.
QString messageOf(const QJsonValue &value)
{
    if (value.isString())
        return value.toString();
    QStringList parts;
    if (value.isArray()) {
        for (const QJsonValue &item : value.toArray())
            parts.append(messageOf(item));
    } else if (value.isObject()) {
        const QJsonObject object = value.toObject();
        for (auto it = object.begin(); it != object.end(); ++it)
            parts.append(it.key() + QLatin1Char(' ') + messageOf(it.value()));
    }
    return parts.join(QStringLiteral("; "));
}

} // namespace

GitLabApi::GitLabApi(IHttpClient &http, QUrl address, QString token)
    : m_http(http)
    , m_address(std::move(address))
    , m_token(std::move(token))
{
}

HttpRequest GitLabApi::request(const QByteArray &method, const QString &path, const QByteArray &body) const
{
    HttpRequest request;
    request.method = method;
    // The path holds percent-encoded segments ("group%2Fname") that must reach GitLab as they are.
    const QString base = m_address.toString(QUrl::RemovePath | QUrl::RemoveQuery | QUrl::StripTrailingSlash);
    request.url = QUrl::fromEncoded((base + QStringLiteral("/api/v4") + path).toUtf8());
    request.headers.emplaceBack("Accept", "application/json");
    request.headers.emplaceBack("Authorization", "Bearer " + m_token.toUtf8());
    if (!body.isEmpty())
        request.headers.emplaceBack("Content-Type", "application/json");
    request.body = body;
    return request;
}

HostError GitLabApi::errorFrom(const HttpResponse &response)
{
    if (!response.reachedServer())
        return {HostError::Kind::Offline, response.networkError};
    if (response.ok())
        return {};
    const QJsonObject object = QJsonDocument::fromJson(response.body).object();
    QString message = messageOf(object.value(QStringLiteral("message")));
    if (message.isEmpty())
        message = object.value(QStringLiteral("error_description")).toString(object.value(QStringLiteral("error")).toString());
    switch (response.status) {
    case 401:
        return {HostError::Kind::SignedOut, message};
    case 403:
        return {HostError::Kind::NoPermission, message};
    case 404:
        return {HostError::Kind::NotFound, message};
    case 400:
        if (message.contains(QLatin1StringView("has already been taken"), Qt::CaseInsensitive))
            return {HostError::Kind::NameTaken, message};
        break;
    default:
        break;
    }
    return {HostError::Kind::Other, message.isEmpty() ? QStringLiteral("HTTP %1").arg(response.status) : message};
}

HostAccount GitLabApi::parseUser(const QByteArray &json, const QString &host)
{
    const QJsonObject object = QJsonDocument::fromJson(json).object();
    HostAccount user;
    user.id = qint64(object.value(QStringLiteral("id")).toDouble());
    user.login = object.value(QStringLiteral("username")).toString();
    user.name = object.value(QStringLiteral("name")).toString();
    user.email = object.value(QStringLiteral("commit_email")).toString();
    if (user.email.isEmpty())
        user.email = object.value(QStringLiteral("public_email")).toString();
    if (user.email.isEmpty())
        user.email = object.value(QStringLiteral("email")).toString();
    user.avatarUrl = object.value(QStringLiteral("avatar_url")).toString();
    if (user.isValid())
        user.noReplyAddress = QStringLiteral("%1-%2@users.noreply.%3").arg(user.id).arg(user.login, host);
    return user;
}

HostRepository GitLabApi::parseRepository(const QByteArray &json)
{
    const QJsonObject object = QJsonDocument::fromJson(json).object();
    HostRepository repository;
    repository.name = object.value(QStringLiteral("name")).toString();
    repository.fullName = object.value(QStringLiteral("path_with_namespace")).toString();
    repository.description = object.value(QStringLiteral("description")).toString();
    repository.cloneUrl = object.value(QStringLiteral("http_url_to_repo")).toString();
    repository.htmlUrl = object.value(QStringLiteral("web_url")).toString();
    repository.isPrivate = object.value(QStringLiteral("visibility")).toString() != QLatin1StringView("public");
    repository.pushedAt = QDateTime::fromString(object.value(QStringLiteral("last_activity_at")).toString(), Qt::ISODateWithMs);
    return repository;
}

QList<HostRepository> GitLabApi::parseRepositories(const QByteArray &json)
{
    QList<HostRepository> repositories;
    for (const QJsonValue &value : QJsonDocument::fromJson(json).array()) {
        HostRepository repository = parseRepository(QJsonDocument(value.toObject()).toJson(QJsonDocument::Compact));
        if (!repository.cloneUrl.isEmpty())
            repositories.append(repository);
    }
    return repositories;
}

void GitLabApi::fetchUser(QObject *context, std::function<void(const HostAccount &, const HostError &)> onResult)
{
    const QString host = m_address.host().toLower();
    m_http.send(request("GET", QStringLiteral("/user")), context, [host, onResult](const HttpResponse &response) {
        const HostError error = errorFrom(response);
        if (error.isError())
            onResult({}, error);
        else
            onResult(parseUser(response.body, host), {});
    });
}

void GitLabApi::listRepositories(QObject *context,
                                 std::function<void(const QList<HostRepository> &, const HostError &)> onResult)
{
    listPage(1, {}, context, std::move(onResult));
}

void GitLabApi::listPage(int page, QList<HostRepository> collected, QObject *context,
                         std::function<void(const QList<HostRepository> &, const HostError &)> onResult)
{
    const QString path = QStringLiteral("/projects?membership=true&simple=false&order_by=last_activity_at&per_page=%1&page=%2")
                             .arg(kPageSize)
                             .arg(page);
    // A copy of this API goes with the request, so the answer can ask for the next page by itself.
    auto self = std::make_shared<GitLabApi>(m_http, m_address, m_token);
    m_http.send(request("GET", path), context,
                [self, page, collected = std::move(collected), context, onResult](const HttpResponse &response) mutable {
        const HostError error = errorFrom(response);
        if (error.isError()) {
            onResult({}, error);
            return;
        }
        const QList<HostRepository> repositories = parseRepositories(response.body);
        collected += repositories;
        if (repositories.size() == kPageSize && page < kMaxPages) {
            self->listPage(page + 1, std::move(collected), context, std::move(onResult));
            return;
        }
        std::stable_sort(collected.begin(), collected.end(),
                         [](const HostRepository &a, const HostRepository &b) { return a.pushedAt > b.pushedAt; });
        onResult(collected, {});
    });
}

void GitLabApi::createRepository(const QString &name, const QString &description, bool isPrivate, QObject *context,
                                 std::function<void(const HostRepository &, const HostError &)> onResult)
{
    const QJsonObject body{{QStringLiteral("name"), name},
                           {QStringLiteral("description"), description},
                           {QStringLiteral("visibility"), isPrivate ? QStringLiteral("private") : QStringLiteral("public")},
                           {QStringLiteral("initialize_with_readme"), false}};
    m_http.send(request("POST", QStringLiteral("/projects"), QJsonDocument(body).toJson(QJsonDocument::Compact)), context,
                [onResult](const HttpResponse &response) {
        const HostError error = errorFrom(response);
        if (error.isError())
            onResult({}, error);
        else
            onResult(parseRepository(response.body), {});
    });
}

void GitLabApi::renameBranch(const QString &fullName, const QString &from, const QString &to, QObject *context,
                             std::function<void(const HostError &)> onResult)
{
    const QString project = QStringLiteral("/projects/") + segment(fullName);
    auto self = std::make_shared<GitLabApi>(m_http, m_address, m_token);
    // 1. Which branch the project opens on.
    m_http.send(request("GET", project), context, [self, project, from, to, context, onResult](const HttpResponse &info) {
        const HostError error = errorFrom(info);
        if (error.isError()) {
            onResult(error);
            return;
        }
        const bool wasMain = QJsonDocument::fromJson(info.body).object().value(QStringLiteral("default_branch")).toString() == from;
        // 2. The new name at the same snapshot.
        const QString create = project + QStringLiteral("/repository/branches?branch=%1&ref=%2").arg(segment(to), segment(from));
        self->m_http.send(self->request("POST", create), context, [self, project, from, to, wasMain, context, onResult](const HttpResponse &made) {
            const HostError notMade = errorFrom(made);
            if (notMade.isError()) {
                onResult(notMade);
                return;
            }
            const auto removeOld = [self, project, from, to, wasMain, context, onResult] {
                // 4. The old name goes; if GitLab refuses (a protected branch), everything is put back.
                self->m_http.send(self->request("DELETE", project + QStringLiteral("/repository/branches/") + segment(from)), context,
                                  [self, project, from, to, wasMain, context, onResult](const HttpResponse &removed) {
                    const HostError notRemoved = errorFrom(removed);
                    if (!notRemoved.isError()) {
                        onResult({});
                        return;
                    }
                    const auto dropNew = [self, project, to, context, onResult, notRemoved] {
                        self->m_http.send(self->request("DELETE", project + QStringLiteral("/repository/branches/") + segment(to)), context,
                                          [onResult, notRemoved](const HttpResponse &) { onResult(notRemoved); });
                    };
                    if (!wasMain) {
                        dropNew();
                        return;
                    }
                    const QByteArray back = QJsonDocument(QJsonObject{{QStringLiteral("default_branch"), from}}).toJson(QJsonDocument::Compact);
                    self->m_http.send(self->request("PUT", project, back), context, [dropNew](const HttpResponse &) { dropNew(); });
                });
            };
            if (!wasMain) {
                removeOld();
                return;
            }
            // 3. The project opens on the new name from now on.
            const QByteArray main = QJsonDocument(QJsonObject{{QStringLiteral("default_branch"), to}}).toJson(QJsonDocument::Compact);
            self->m_http.send(self->request("PUT", project, main), context, [self, project, to, context, onResult, removeOld](const HttpResponse &moved) {
                const HostError notMoved = errorFrom(moved);
                if (!notMoved.isError()) {
                    removeOld();
                    return;
                }
                self->m_http.send(self->request("DELETE", project + QStringLiteral("/repository/branches/") + segment(to)), context,
                                  [onResult, notMoved](const HttpResponse &) { onResult(notMoved); });
            });
        });
    });
}

} // namespace gitease::core
