#include "core/model/PersonalVersions.h"

#include "core/local/ProjectConfig.h"

namespace gitease::core::PersonalVersions {

namespace {

/// What every personal copy's name starts with.
const QLatin1StringView kRoot{"gitease/"};

} // namespace

QString prefix(const QString &id)
{
    return QString(kRoot) + id + QLatin1Char('/');
}

QString localBranch(const QString &id, const QString &version)
{
    return id.isEmpty() ? version : prefix(id) + version;
}

QString versionOf(const QString &id, const QString &branch)
{
    if (!isPersonal(branch))
        return branch;
    const QString mine = prefix(id);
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
