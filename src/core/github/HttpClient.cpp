#include "core/github/HttpClient.h"

#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>

namespace gitease::core {

QtHttpClient::QtHttpClient(const QString &userAgent)
    : m_userAgent(userAgent)
    , m_network(new QNetworkAccessManager)
{
}

QtHttpClient::~QtHttpClient()
{
    delete m_network;
}

void QtHttpClient::send(const HttpRequest &request, QObject *context, std::function<void(const HttpResponse &)> onResponse)
{
    QNetworkRequest networkRequest(request.url);
    networkRequest.setHeader(QNetworkRequest::UserAgentHeader, m_userAgent);
    networkRequest.setTransferTimeout(30000);
    for (const auto &[name, value] : request.headers)
        networkRequest.setRawHeader(name, value);

    QNetworkReply *reply = m_network->sendCustomRequest(networkRequest, request.method, request.body);
    QPointer<QObject> guard(context);
    QObject::connect(reply, &QNetworkReply::finished, reply, [reply, guard, onResponse = std::move(onResponse)] {
        reply->deleteLater();
        if (!guard)
            return;
        HttpResponse response;
        response.status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        response.body = reply->readAll();
        if (response.status == 0)
            response.networkError = reply->errorString();
        onResponse(response);
    });
}

} // namespace gitease::core
