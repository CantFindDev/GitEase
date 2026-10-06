#include "core/github/DeviceFlow.h"

#include <QDateTime>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTimer>
#include <QUrlQuery>

#include <algorithm>

namespace gitease::core {
namespace {

constexpr int kMaxNetworkRetries = 3;

HttpRequest formPost(const QUrl &url, const QUrlQuery &form)
{
    HttpRequest request;
    request.method = "POST";
    request.url = url;
    request.headers.emplaceBack("Accept", "application/json");
    request.headers.emplaceBack("Content-Type", "application/x-www-form-urlencoded");
    // Strictly percent-encoded (QUrlQuery leaves ':' and '/' as they are).
    QByteArrayList pairs;
    for (const auto &[key, value] : form.queryItems(QUrl::FullyDecoded))
        pairs.append(QUrl::toPercentEncoding(key) + '=' + QUrl::toPercentEncoding(value));
    request.body = pairs.join('&');
    return request;
}

} // namespace

DeviceFlow::DeviceFlow(IHttpClient &http, Host host, QObject *parent)
    : QObject(parent)
    , m_http(http)
    , m_host(std::move(host))
    , m_schedule([](int milliseconds, QObject *context, std::function<void()> callback) {
        QTimer::singleShot(milliseconds, context, std::move(callback));
    })
{
}

void DeviceFlow::start()
{
    const int generation = ++m_generation;
    m_running = true;
    m_networkRetries = 0;
    QUrlQuery form;
    form.addQueryItem(QStringLiteral("client_id"), m_host.clientId());
    form.addQueryItem(QStringLiteral("scope"), m_host.scopes());
    m_http.send(formPost(m_host.deviceCodeUrl(), form), this,
                [this, generation](const HttpResponse &response) {
        if (generation != m_generation || !m_running)
            return;
        if (!response.reachedServer()) {
            fail(Failure::Offline, response.networkError);
            return;
        }
        const QJsonObject answer = QJsonDocument::fromJson(response.body).object();
        const QString userCode = answer.value(QStringLiteral("user_code")).toString();
        m_deviceCode = answer.value(QStringLiteral("device_code")).toString();
        if (!response.ok() || userCode.isEmpty() || m_deviceCode.isEmpty()) {
            fail(Failure::Other, answer.value(QStringLiteral("error_description")).toString(QString::fromUtf8(response.body)));
            return;
        }
        m_intervalSeconds = std::max(1, answer.value(QStringLiteral("interval")).toInt(5));
        const QString shown = answer.value(QStringLiteral("verification_uri")).toString();
        emit codeReady(userCode, shown.isEmpty() ? m_host.verificationUrl() : QUrl(shown));
        schedulePoll();
    });
}

void DeviceFlow::cancel()
{
    m_running = false;
    ++m_generation;
}

void DeviceFlow::schedulePoll()
{
    const int generation = m_generation;
    m_schedule(m_intervalSeconds * 1000, this, [this, generation] {
        if (generation == m_generation && m_running)
            poll();
    });
}

void DeviceFlow::poll()
{
    const int generation = m_generation;
    QUrlQuery form;
    form.addQueryItem(QStringLiteral("client_id"), m_host.clientId());
    form.addQueryItem(QStringLiteral("device_code"), m_deviceCode);
    form.addQueryItem(QStringLiteral("grant_type"), QStringLiteral("urn:ietf:params:oauth:grant-type:device_code"));
    m_http.send(formPost(m_host.tokenUrl(), form), this,
                [this, generation](const HttpResponse &response) {
        if (generation != m_generation || !m_running)
            return;
        if (!response.reachedServer()) {
            // A short network hiccup while waiting shouldn't end the sign-in.
            if (++m_networkRetries > kMaxNetworkRetries)
                fail(Failure::Offline, response.networkError);
            else
                schedulePoll();
            return;
        }
        m_networkRetries = 0;
        const QJsonObject answer = QJsonDocument::fromJson(response.body).object();
        const HostToken token = Host::tokenFromAnswer(response.body, QDateTime::currentDateTimeUtc());
        if (!token.isEmpty()) {
            m_running = false;
            emit succeeded(token);
            return;
        }
        const QString error = answer.value(QStringLiteral("error")).toString();
        if (error == QLatin1StringView("authorization_pending")) {
            schedulePoll();
        } else if (error == QLatin1StringView("slow_down")) {
            m_intervalSeconds = std::max(m_intervalSeconds + 5, answer.value(QStringLiteral("interval")).toInt(0));
            schedulePoll();
        } else if (error == QLatin1StringView("expired_token")) {
            fail(Failure::Expired, error);
        } else if (error == QLatin1StringView("access_denied")) {
            fail(Failure::Denied, error);
        } else {
            fail(Failure::Other, answer.value(QStringLiteral("error_description")).toString(error));
        }
    });
}

void DeviceFlow::fail(Failure failure, const QString &message)
{
    m_running = false;
    emit failed(failure, message);
}

} // namespace gitease::core
