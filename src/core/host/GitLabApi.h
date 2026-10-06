#pragma once

#include "core/host/Host.h"

namespace gitease::core {

/// The GitLab REST API (v4) calls GitEase needs, on gitlab.com or a server of the person's own.
/// Parsing is separate and pure so it can be tested.
class GitLabApi final : public IHostApi {
public:
    /// Talks to the GitLab at `address` ("https://gitlab.com") through `http` with `token`.
    GitLabApi(IHttpClient &http, QUrl address, QString token);

    void fetchUser(QObject *context, std::function<void(const HostAccount &, const HostError &)> onResult) override;
    void listRepositories(QObject *context,
                          std::function<void(const QList<HostRepository> &, const HostError &)> onResult) override;
    void createRepository(const QString &name, const QString &description, bool isPrivate, QObject *context,
                          std::function<void(const HostRepository &, const HostError &)> onResult) override;
    /// GitLab has no rename: makes `to` at `from`'s snapshot, makes it the project's main branch when
    /// `from` was, then removes `from`. A failed removal puts everything back as it was.
    void renameBranch(const QString &fullName, const QString &from, const QString &to, QObject *context,
                      std::function<void(const HostError &)> onResult) override;

    static HostError errorFrom(const HttpResponse &response);
    /// The account in `json` from GET /user; its private address uses `host` (GitLab's own form).
    static HostAccount parseUser(const QByteArray &json, const QString &host);
    static HostRepository parseRepository(const QByteArray &json);
    static QList<HostRepository> parseRepositories(const QByteArray &json);

private:
    HttpRequest request(const QByteArray &method, const QString &path, const QByteArray &body = {}) const;
    /// Fetches page `page` of the projects and the ones after it, then answers with all of them.
    void listPage(int page, QList<HostRepository> collected, QObject *context,
                  std::function<void(const QList<HostRepository> &, const HostError &)> onResult);

    IHttpClient &m_http;
    QUrl m_address;
    QString m_token;
};

} // namespace gitease::core
