#pragma once

#include <QByteArray>
#include <QList>
#include <QObject>
#include <QString>

#include <optional>

class QLocalServer;
class QLocalSocket;

namespace gitease::core {

/// How GitEase, started by git to answer a password question, gets the GitHub token from the GitEase
/// that is running: over a local socket only this user can open, after giving a random key made for
/// this launch. The token is read from the keychain once by the running app and kept in memory, so
/// macOS asks about the keychain at most once a launch instead of at every git command. The token
/// itself is never put in the environment, on a command line or on disk; only the socket's name and
/// the key are handed to git's children.
class CredentialChannel final : public QObject {
    Q_OBJECT
public:
    static CredentialChannel &instance();

    /// Starts listening; false when the socket could not be made (the helper then reads the keychain).
    bool listen();
    bool isListening() const;
    /// The token to hand out, or empty to hand out nothing (signed out, or the keychain said no).
    /// Answers every helper that was waiting for it.
    void setToken(const QString &token);
    /// The token is being read from the keychain: helpers that ask now wait for setToken (up to a
    /// minute) instead of being told there is none, so nothing reads the keychain a second time.
    void setWaiting();

    QString serverName() const { return m_serverName; }
    QByteArray key() const { return m_key; }

    /// The helper's side: asks the running GitEase at `serverName` with `key`. Nothing when it can't
    /// be reached within `timeoutMs`, the key is wrong, or no one is signed in.
    static std::optional<QString> request(const QString &serverName, const QByteArray &key, int timeoutMs = 90000);

    // Environment variables that carry the socket's name and the key to the helper.
    static constexpr const char *kServerVariable = "GITEASE_ASKPASS_CHANNEL";
    static constexpr const char *kKeyVariable = "GITEASE_ASKPASS_KEY";

private:
    CredentialChannel() = default;
    /// Answers one connection: the token after the right key, an empty line otherwise.
    void answerNext();
    /// Writes the answer to `socket` (the token when `trusted`) and closes it.
    void reply(QLocalSocket *socket, bool trusted);

    QLocalServer *m_server = nullptr;
    QString m_serverName;
    QByteArray m_key;
    QByteArray m_token;
    bool m_waiting = false;             ///< setWaiting: the token isn't known yet
    QList<QLocalSocket *> m_held;       ///< helpers with the right key, waiting for the token
};

} // namespace gitease::core
