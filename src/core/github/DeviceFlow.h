#pragma once

#include "core/github/HttpClient.h"

#include <QObject>
#include <QString>
#include <QUrl>

#include <functional>

namespace gitease::core {

// "Sign in with GitHub" without typing a password into GitEase (OAuth device flow):
// GitEase gets a short code, the user enters it on github.com, and GitEase waits for approval.
class DeviceFlow final : public QObject {
    Q_OBJECT
public:
    enum class Failure {
        Offline,  // GitHub couldn't be reached
        Denied,   // the user clicked "Cancel" on github.com
        Expired,  // the code wasn't entered in time
        Other,    // GitHub refused (e.g. device flow disabled); see the message
    };
    Q_ENUM(Failure)

    // Runs `callback` after `milliseconds` unless `context` is gone. Replaceable for tests.
    using Scheduler = std::function<void(int milliseconds, QObject *context, std::function<void()> callback)>;

    DeviceFlow(IHttpClient &http, QString clientId, QString scopes, QObject *parent = nullptr);

    void setScheduler(Scheduler scheduler) { m_schedule = std::move(scheduler); }

    void start();
    void cancel();
    bool isRunning() const { return m_running; }

signals:
    void codeReady(const QString &userCode, const QUrl &verificationUrl);
    void succeeded(const QString &token);
    void failed(gitease::core::DeviceFlow::Failure failure, const QString &message);

private:
    void poll();
    void schedulePoll();
    void fail(Failure failure, const QString &message);

    IHttpClient &m_http;
    QString m_clientId;
    QString m_scopes;
    Scheduler m_schedule;
    QString m_deviceCode;
    int m_intervalSeconds = 5;
    int m_networkRetries = 0;
    int m_generation = 0; // stale answers from a cancelled or restarted flow are ignored
    bool m_running = false;
};

} // namespace gitease::core
