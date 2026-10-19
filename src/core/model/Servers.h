#pragma once

#include <QList>
#include <QString>
#include <QStringList>

namespace gitease::core {

/// One server a project is online at (docs/14): a git remote, with the name people see.
struct ServerInfo {
    QString remote;  ///< the git remote ("origin", "gitlab")
    QString url;
    QString label;   ///< what people see: chosen by them, else from the address ("GitHub", "GitLab", a host name)
    bool chosen = false; ///< the one this computer syncs with
    bool first = false;  ///< the first server (Servers::firstServer), which can't be removed
    QStringList versions; ///< its versions as last fetched, for "Bring in from…"
    bool copyOnly = false; ///< a backup: Sync sends to it after the server in use, never takes from it

    bool operator==(const ServerInfo &) const = default;
};

/// Names and labels for a project's servers. Pure.
namespace Servers {

/// Where GitEase keeps a server's label in the project's git config: `gitease-server.<remote>.label`.
QString labelKey(const QString &remote);
/// Where a server is marked copy only: `gitease-server.<remote>.copyonly`.
QString copyOnlyKey(const QString &remote);

/// What a server at `url` is called until someone names it: "GitHub", "GitLab", else the host name.
QString defaultLabel(const QString &url);

/// A new git remote name for a server at `url` that isn't one of `taken`: "github", "gitlab", or the
/// host's first part ("studio" for git.studio.example → "git"… → its most telling part), lowercase
/// letters, digits and dashes only, with "-2", "-3"… when needed. Never "origin".
QString remoteNameFor(const QString &url, const QStringList &taken);

/// What to bring in from another server, written "<remote>:<version>" (git never allows ':' in a
/// version's name, so a plain version can't be mistaken for one). Empty remote for a plain version.
struct BringInSource {
    QString remote;
    QString version;
};
BringInSource splitSource(const QString &source);
QString joinSource(const QString &remote, const QString &version);

/// The servers in `git config --get-regexp` output for `^remote\..*\.url$` ("remote.<name>.url <url>"
/// per line) and for `^gitease-server\.` (labels and copy-only marks), with `chosen` marked; origin first.
QList<ServerInfo> parse(const QString &urls, const QString &labels, const QString &chosen);

/// The remotes in the same `^remote\..*\.url$` output that have an address, in the order git lists them.
/// A remote with only fetch rules and no address can't be reached and is left out.
QStringList remotesWithAddress(const QString &urls);

/// The server whose personal copies keep the plain names (PersonalVersions): "origin" when it is among
/// `remotes`, else the first of them, so a project whose only remote has another name still works. Empty without remotes.
QString firstServer(const QStringList &remotes);

/// The server this computer syncs with: `chosen` while it is among `remotes`, else firstServer().
QString inUse(const QStringList &remotes, const QString &chosen);

/// The remotes in `git config --get-regexp ^remote\.` output that have no address and nothing but
/// GitEase's own fetch rules (`+refs/gitease/...`): left behind by GitEase, safe to remove.
QStringList abandonedRemotes(const QString &remoteConfig);

} // namespace Servers

} // namespace gitease::core
