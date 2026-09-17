#pragma once

#include <QByteArray>
#include <QList>
#include <QObject>
#include <QString>
#include <QUrl>

#include <functional>
#include <utility>

class QNetworkAccessManager;

namespace gitease::core {

struct HttpRequest {
    QByteArray method = "GET";
    QUrl url;
    QList<std::pair<QByteArray, QByteArray>> headers;
    QByteArray body;
};

struct HttpResponse {
    int status = 0;            // HTTP status; 0 when the server couldn't be reached
    QByteArray body;
    QString networkError;      // set when there was no HTTP answer at all

    bool reachedServer() const { return status != 0; }
    bool ok() const { return status >= 200 && status < 300; }
};

// The web requests GitEase makes (GitHub sign-in and API). An interface so tests can answer instead.
class IHttpClient {
public:
    virtual ~IHttpClient() = default;

    // Calls `onResponse` once, from the event loop, unless `context` is destroyed first.
    virtual void send(const HttpRequest &request, QObject *context, std::function<void(const HttpResponse &)> onResponse) = 0;
};

// IHttpClient over QNetworkAccessManager.
class QtHttpClient final : public IHttpClient {
public:
    explicit QtHttpClient(const QString &userAgent);
    ~QtHttpClient() override;

    void send(const HttpRequest &request, QObject *context, std::function<void(const HttpResponse &)> onResponse) override;

private:
    QString m_userAgent;
    QNetworkAccessManager *m_network;
};

} // namespace gitease::core
