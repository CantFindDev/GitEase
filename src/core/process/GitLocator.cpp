#include "core/process/GitLocator.h"

#include "core/parsing/VersionParser.h"
#include "platform/IPlatform.h"

#include <QFileInfo>
#include <QStandardPaths>

namespace gitease::core {

GitLocator::GitLocator(const platform::IPlatform &platform, QObject *parent)
    : QObject(parent)
    , m_platform(platform)
{
}

QStringList GitLocator::candidates() const
{
    QStringList found;
    const auto addIfUsable = [&](const QString &path) {
        if (path.isEmpty())
            return;
        const QString absolute = QFileInfo(path).absoluteFilePath();
        if (!found.contains(absolute) && !m_platform.wouldTriggerInstallPrompt(absolute))
            found.append(absolute);
    };

    addIfUsable(QStandardPaths::findExecutable(QStringLiteral("git")));
    for (const QString &dir : m_platform.extraGitSearchDirectories())
        addIfUsable(QStandardPaths::findExecutable(QStringLiteral("git"), {dir}));
    return found;
}

void GitLocator::locate()
{
    m_pending = candidates();
    tryNextCandidate();
}

void GitLocator::tryNextCandidate()
{
    if (m_pending.isEmpty()) {
        emit finished({});
        return;
    }

    const QString path = m_pending.takeFirst();
    auto *process = GitExecutable{path, &m_platform}.createProcess(
        GitCommand{{QStringLiteral("--version")}}, this);
    connect(process, &GitProcess::finished, this, [this, process, path](const GitResult &result) {
        process->deleteLater();
        const QVersionNumber version = result.succeeded() ? parseGitVersion(result.standardOutput)
                                                          : QVersionNumber();
        if (version.isNull()) {
            tryNextCandidate();
            return;
        }
        GitInstallation installation;
        installation.gitPath = path;
        installation.gitVersion = version;
        installation.status = version < kMinimumGitVersion ? GitInstallation::Status::TooOld
                                                           : GitInstallation::Status::Found;
        checkLfs(installation);
    });
    process->start();
}

void GitLocator::checkLfs(GitInstallation installation)
{
    auto *process = GitExecutable{installation.gitPath, &m_platform}.createProcess(
        GitCommand{{QStringLiteral("lfs"), QStringLiteral("version")}}, this);
    connect(process, &GitProcess::finished, this,
            [this, process, installation](const GitResult &result) mutable {
                process->deleteLater();
                if (result.succeeded())
                    installation.lfsVersion = parseLfsVersion(result.standardOutput);
                emit finished(installation);
            });
    process->start();
}

} // namespace gitease::core
