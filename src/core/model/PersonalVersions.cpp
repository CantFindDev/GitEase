#include "core/model/PersonalVersions.h"

#include "core/local/ProjectConfig.h"

namespace gitease::core::PersonalVersions {

namespace {

/// What every personal copy's name starts with.
const QLatin1StringView kRoot{"gitease/"};

/// Whether `server` is the one whose copies keep the original names.
bool isFirst(const QString &server)
{
    return server.isEmpty() || server == kFirstServer;
}

} // namespace

QString prefix(const QString &id, const QString &server)
{
    return QString(kRoot) + id + (isFirst(server) ? QString() : QLatin1Char('@') + server) + QLatin1Char('/');
}

QString localBranch(const QString &id, const QString &version, const QString &server)
{
    if (id.isEmpty())
        return isFirst(server) ? version : QString();
    return prefix(id, server) + version;
}

QString versionOf(const QString &id, const QString &branch, const QString &server)
{
    if (!isPersonal(branch))
        return isFirst(server) ? branch : QString(); // a plain branch belongs to the first server
    const QString mine = prefix(id, server);
    return !id.isEmpty() && branch.startsWith(mine) ? branch.mid(mine.size()) : QString();
}

bool isPersonal(const QString &branch)
{
    return branch.startsWith(kRoot) && branch.indexOf(QLatin1Char('/'), kRoot.size()) > int(kRoot.size());
}

QString idFor(const QString &name)
{
    const QString id = ProjectConfig::tagIdFor(name);
    return id.isEmpty() ? QStringLiteral("me") : id;
}

QStringList toAdopt(const QString &id, const QStringList &branches)
{
    QStringList adopt;
    if (id.isEmpty())
        return adopt;
    for (const QString &branch : branches) {
        if (isPersonal(branch) || branches.contains(localBranch(id, branch)))
            continue;
        adopt.append(branch);
    }
    return adopt;
}

} // namespace gitease::core::PersonalVersions
