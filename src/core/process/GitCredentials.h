#pragma once

#include <QMap>
#include <QString>
#include <QStringList>

#include <functional>
#include <optional>

namespace gitease::core {

// How git gets the GitHub sign-in without any setup: while signed in, every git command GitEase runs
// ignores other credential helpers for https://github.com and asks GitEase itself (GIT_ASKPASS points
// at the GitEase executable, which gets the token from the running GitEase over CredentialChannel, or
// reads it from the OS keychain when that can't be reached). Git LFS inherits this.
// The token is never put on a command line, in the environment or on disk.
class GitCredentials {
public:
    // The program git runs to ask for a user name / password (the GitEase executable).
    static void setAskPassProgram(const QString &program);
    // The signed-in GitHub login, or empty when signed out (then git uses the user's own setup).
    static void setGitHubLogin(const QString &login);
    static QString gitHubLogin();

    // Added in front of every git command's own arguments. Signed out, git gets no way to ask for a
    // GitHub password at all (no helper, no prompt), so nothing opens a password window in the
    // background; GitHub requests then fail quietly until the person signs in.
    static QStringList configArguments();
    /// Whether the online copy at `remoteUrl` needs a GitHub sign-in in GitEase that isn't there:
    /// an https GitHub address while signed out. SSH addresses and other hosts don't.
    static bool needsSignIn(const QString &remoteUrl);
    // Added to every git command's environment.
    static QMap<QString, QString> environment();

    // ---- The askpass side (GitEase started by git) ----

    // Environment variable that marks "GitEase was started by git to answer a question".
    static constexpr const char *kAskPassMarker = "GITEASE_ASKPASS";
    static constexpr const char *kLoginVariable = "GITEASE_GITHUB_LOGIN";

    // The answer to git's prompt ("Username for 'https://github.com': " / "Password for
    // 'https://login@github.com': "), or nothing for prompts about other servers.
    static std::optional<QString> answer(const QString &prompt, const QString &login,
                                         const std::function<std::optional<QString>()> &readToken);
};

} // namespace gitease::core
