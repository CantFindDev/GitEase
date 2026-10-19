#include "core/model/Servers.h"

#include <QRegularExpression>
#include <QUrl>

#include <algorithm>

namespace gitease::core::Servers {
namespace {

/// The host of an https, ssh or "git@host:path" address, lowercase; empty when there is none.
QString hostOf(const QString &url)
{
    static const QRegularExpression scp(QStringLiteral("^[^@/]+@([^:/]+):"));
    const QRegularExpressionMatch match = scp.match(url.trimmed());
    if (match.hasMatch())
        return match.captured(1).toLower();
    return QUrl(url.trimmed()).host().toLower();
}

} // namespace

QString labelKey(const QString &remote)
{
    return QStringLiteral("gitease-server.%1.label").arg(remote);
}

QString copyOnlyKey(const QString &remote)
{
    return QStringLiteral("gitease-server.%1.copyonly").arg(remote);
}

QString defaultLabel(const QString &url)
{
    const QString host = hostOf(url);
    if (host == QLatin1StringView("github.com"))
        return QStringLiteral("GitHub");
    if (host == QLatin1StringView("gitlab.com"))
        return QStringLiteral("GitLab");
    return host.isEmpty() ? url.trimmed() : host;
}

QString remoteNameFor(const QString &url, const QStringList &taken)
{
    const QString host = hostOf(url);
    // The most telling part of the host: not "www", "git" or "gitlab" when something better follows.
    QStringList parts = host.split(QLatin1Char('.'), Qt::SkipEmptyParts);
    if (parts.size() > 1)
        parts.removeLast(); // the "com" / "example"
    static const QStringList plain{QStringLiteral("www"), QStringLiteral("git"), QStringLiteral("gitlab"), QStringLiteral("code")};
    QString base = parts.isEmpty() ? QStringLiteral("server") : parts.constLast();
    for (const QString &part : std::as_const(parts)) {
        if (!plain.contains(part) || parts.size() == 1) {
            base = part;
            break;
        }
    }
    if (host == QLatin1StringView("github.com"))
        base = QStringLiteral("github");
    else if (host == QLatin1StringView("gitlab.com"))
        base = QStringLiteral("gitlab");
    base = base.toLower();
    base.replace(QRegularExpression(QStringLiteral("[^a-z0-9-]+")), QStringLiteral("-"));
    if (base.isEmpty() || base == QLatin1StringView("origin"))
        base = QStringLiteral("server");
    QString name = base;
    for (int n = 2; taken.contains(name); ++n)
        name = base + QLatin1Char('-') + QString::number(n);
    return name;
}

BringInSource splitSource(const QString &source)
{
    const qsizetype colon = source.indexOf(QLatin1Char(':'));
    if (colon <= 0)
        return {QString(), source};
    return {source.left(colon), source.mid(colon + 1)};
}

QString joinSource(const QString &remote, const QString &version)
{
    return remote + QLatin1Char(':') + version;
}

QList<ServerInfo> parse(const QString &urls, const QString &labels, const QString &chosen)
{
    QList<ServerInfo> servers;
    for (const QString &line : urls.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
        const qsizetype space = line.indexOf(QLatin1Char(' '));
        const QString key = line.left(space);
        if (space < 0 || !key.startsWith(QLatin1StringView("remote.")) || !key.endsWith(QLatin1StringView(".url")))
            continue;
        ServerInfo server;
        server.remote = key.mid(7, key.size() - 11);
        server.url = line.mid(space + 1).trimmed();
        server.label = defaultLabel(server.url);
        server.chosen = server.remote == (chosen.isEmpty() ? QStringLiteral("origin") : chosen);
        servers.append(server);
    }
    for (const QString &line : labels.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
        const qsizetype space = line.indexOf(QLatin1Char(' '));
        const QString key = line.left(space);
        const QString value = line.mid(space + 1).trimmed();
        if (space < 0 || value.isEmpty())
            continue;
        for (ServerInfo &server : servers) {
            if (key.compare(labelKey(server.remote), Qt::CaseInsensitive) == 0)
                server.label = value;
            else if (key.compare(copyOnlyKey(server.remote), Qt::CaseInsensitive) == 0)
                server.copyOnly = value == QLatin1StringView("true") && !server.chosen;
        }
    }
    std::stable_sort(servers.begin(), servers.end(), [](const ServerInfo &a, const ServerInfo &b) {
        return a.remote == QLatin1StringView("origin") && b.remote != QLatin1StringView("origin");
    });
    return servers;
}

QStringList remotesWithAddress(const QString &urls)
{
    QStringList remotes;
    for (const QString &line : urls.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
        const qsizetype space = line.indexOf(QLatin1Char(' '));
        const QString key = line.left(space);
        if (space < 0 || !key.startsWith(QLatin1StringView("remote.")) || !key.endsWith(QLatin1StringView(".url"))
            || line.mid(space + 1).trimmed().isEmpty())
            continue;
        const QString remote = key.mid(7, key.size() - 11);
        if (!remote.isEmpty() && !remotes.contains(remote))
            remotes.append(remote);
    }
    return remotes;
}

QString firstServer(const QStringList &remotes)
{
    if (remotes.contains(QLatin1StringView("origin")))
        return QStringLiteral("origin");
    return remotes.isEmpty() ? QString() : remotes.constFirst();
}

QString inUse(const QStringList &remotes, const QString &chosen)
{
    return !chosen.isEmpty() && remotes.contains(chosen) ? chosen : firstServer(remotes);
}

QStringList abandonedRemotes(const QString &remoteConfig)
{
    QStringList seen;
    QStringList kept;
    for (const QString &line : remoteConfig.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
        const qsizetype space = line.indexOf(QLatin1Char(' '));
        const QString key = space < 0 ? line : line.left(space);
        const QString value = space < 0 ? QString() : line.mid(space + 1).trimmed();
        const qsizetype dot = key.lastIndexOf(QLatin1Char('.'));
        if (!key.startsWith(QLatin1StringView("remote.")) || dot <= 7)
            continue;
        const QString remote = key.mid(7, dot - 7);
        const QString name = key.mid(dot + 1);
        if (!seen.contains(remote))
            seen.append(remote);
        const bool ownRule = name.compare(QLatin1StringView("fetch"), Qt::CaseInsensitive) == 0
                             && value.startsWith(QLatin1StringView("+refs/gitease/"));
        if (!ownRule && !kept.contains(remote))
            kept.append(remote);
    }
    QStringList abandoned;
    for (const QString &remote : std::as_const(seen)) {
        if (!kept.contains(remote))
            abandoned.append(remote);
    }
    return abandoned;
}

} // namespace gitease::core::Servers
