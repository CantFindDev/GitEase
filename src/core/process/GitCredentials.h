#pragma once

#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>

class QUrl;

#include <functional>
#include <optional>

namespace gitease::core {

// How git gets a host's sign-in without any setup. For every host GitEase looks after (github.com
// always, and each GitLab the profile is connected to), git ignores other credential helpers and, while
// signed in, asks GitEase itself: GIT_ASKPASS points at the GitEase executable, which gets the token from
// the running GitEase over CredentialChannel, or reads it from the OS keychain when that can't be
// reached. Git LFS inherits this. The token is never put on a command line, in the environment or on disk.
class GitCredentials {
public:
    /// One host GitEase looks after: its host name (with the port when it isn't the usual one,
    /// "192.168.1.10:3000"), the user name git sends with the token ("oauth2" on GitLab), the account's
    /// login (empty while signed out there), and whether it is reached over plain http.
    struct Account {
        QString host;
        QString gitUser;
        QString login;
        bool plainHttp = false;

        bool signedIn() const { return !login.isEmpty(); }
        bool operator==(const Account &) const = default;
    };

    // The program git runs to ask for a user name / password (the GitEase executable).
    static void setAskPassProgram(const QString &program);

    /// Looks after `host` ("gitlab.com", "192.168.1.10:3000"): signed in as `login` with git user name
    /// `gitUser`, or signed out there when `login` is empty. `plainHttp`: the server is reached over
    /// http, so git may be given the password there too (never for an https one).
    static void setAccount(const QString &host, const QString &login, const QString &gitUser, bool plainHttp = false);
    /// How `url`'s host is named here: lowercase, with the port when it isn't the scheme's usual one.
    static QString hostKey(const QUrl &url);
    /// Stops looking after `host` (its connection was removed); github.com is always looked after.
    static void removeHost(const QString &host);
    /// The login signed in at `host`, or empty.
    static QString loginFor(const QString &host);
    /// The GitHub account: shorthands for setAccount / loginFor on github.com.
    static void setGitHubLogin(const QString &login);
    static QString gitHubLogin();
    static QList<Account> accounts();

    // Added in front of every git command's own arguments. A host signed out gets no way to ask for a
    // password at all (no helper, no prompt), so nothing opens a password window in the background;
    // its requests then fail quietly until the person signs in.
    static QStringList configArguments();
    /// Whether the online copy at `remoteUrl` needs a sign-in in GitEase that isn't there: an https
    /// address on a host GitEase looks after while signed out there. SSH addresses and other hosts don't.
    static bool needsSignIn(const QString &remoteUrl);
    // Added to every git command's environment.
    static QMap<QString, QString> environment();

    // ---- The askpass side (GitEase started by git) ----

    // Environment variable that marks "GitEase was started by git to answer a question".
    static constexpr const char *kAskPassMarker = "GITEASE_ASKPASS";
    /// The signed-in accounts, "host,gitUser,login[,http];host,gitUser,login".
    static constexpr const char *kAccountsVariable = "GITEASE_ACCOUNTS";
    static QString accountsValue(const QList<Account> &accounts);
    static QList<Account> parseAccounts(const QString &value);

    // The answer to git's prompt ("Username for 'https://gitlab.com': " / "Password for
    // 'https://oauth2@gitlab.com': "), or nothing for prompts about hosts no account here is for.
    // `readToken` gets the account asked about.
    static std::optional<QString> answer(const QString &prompt, const QList<Account> &accounts,
                                         const std::function<std::optional<QString>(const Account &)> &readToken);
};

} // namespace gitease::core
