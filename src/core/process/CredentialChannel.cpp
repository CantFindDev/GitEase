#include "core/process/CredentialChannel.h"

#include <QLocalServer>
#include <QLocalSocket>
#include <QRandomGenerator>
#include <QTimer>

#include <utility>

namespace gitease::core {
namespace {

/// `length` random bytes from the system's generator, as hex.
QByteArray randomHex(int length)
{
    QByteArray bytes(length, Qt::Uninitialized);
    QRandomGenerator::system()->generate(bytes.begin(), bytes.end());
    return bytes.toHex();
}

/// Compares in a time that doesn't depend on where the two first differ.
bool sameKey(const QByteArray &a, const QByteArray &b)
{
    if (a.size() != b.size())
        return false;
    unsigned char difference = 0;
    for (qsizetype i = 0; i < a.size(); ++i)
        difference |= static_cast<unsigned char>(a.at(i) ^ b.at(i));
    return difference == 0;
}

} // namespace

CredentialChannel &CredentialChannel::instance()
{
    static CredentialChannel channel;
    return channel;
}

bool CredentialChannel::listen()
{
    if (isListening())
        return true;
    m_key = randomHex(32);
    m_serverName = QStringLiteral("gitease-askpass-") + QString::fromLatin1(randomHex(8));
    m_server = new QLocalServer(this);
    m_server->setSocketOptions(QLocalServer::UserAccessOption);
    connect(m_server, &QLocalServer::newConnection, this, &CredentialChannel::answerNext);
    if (!m_server->listen(m_serverName)) {
        delete m_server;
        m_server = nullptr;
        m_serverName.clear();
        return false;
    }
    return true;
}

bool CredentialChannel::isListening() const
{
    return m_server && m_server->isListening();
}

void CredentialChannel::setToken(const QString &token)
{
    m_token = token.toUtf8();
    m_waiting = false;
    const QList<QLocalSocket *> held = std::exchange(m_held, {});
    for (QLocalSocket *socket : held)
        reply(socket, true);
}

void CredentialChannel::setWaiting()
{
    m_waiting = true;
}

void CredentialChannel::reply(QLocalSocket *socket, bool trusted)
{
    socket->write((trusted ? m_token : QByteArray()) + '\n');
    socket->flush();
    socket->disconnectFromServer();
}

void CredentialChannel::answerNext()
{
    while (QLocalSocket *socket = m_server->nextPendingConnection()) {
        connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
        connect(socket, &QLocalSocket::readyRead, socket, [this, socket] {
            if (!socket->canReadLine())
                return;
            const QByteArray asked = socket->readLine().trimmed();
            const bool trusted = sameKey(asked, m_key);
            if (trusted && m_waiting) {
                // Held until the keychain has answered the app, never longer than a minute.
                m_held.append(socket);
                QTimer::singleShot(60000, socket, [this, socket] {
                    if (m_held.removeAll(socket) > 0)
                        reply(socket, false);
                });
                connect(socket, &QObject::destroyed, this, [this, socket] { m_held.removeAll(socket); });
                return;
            }
            reply(socket, trusted);
        });
    }
}

std::optional<QString> CredentialChannel::request(const QString &serverName, const QByteArray &key, int timeoutMs)
{
    if (serverName.isEmpty() || key.isEmpty())
        return std::nullopt;
    QLocalSocket socket;
    socket.connectToServer(serverName);
    if (!socket.waitForConnected(timeoutMs))
        return std::nullopt;
    socket.write(key + '\n');
    if (!socket.waitForBytesWritten(timeoutMs))
        return std::nullopt;
    while (!socket.canReadLine()) {
        if (!socket.waitForReadyRead(timeoutMs))
            return std::nullopt;
    }
    const QByteArray token = socket.readLine().trimmed();
    if (token.isEmpty())
        return std::nullopt;
    return QString::fromUtf8(token);
}

} // namespace gitease::core
