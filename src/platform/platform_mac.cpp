#include "platform/IPlatform.h"

#include "platform/BundledRuntime.h"
#include "platform/Keychain.h"

#include <cstdio>

#include <unistd.h>

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>

namespace gitease::platform {
namespace {

/// How long prefersReducedMotion waits for the defaults tool to answer.
constexpr int kDefaultsWaitMs = 300;

const QStringList kToolDirectories = {
    QStringLiteral("/opt/homebrew/bin"), // Homebrew on Apple Silicon
    QStringLiteral("/usr/local/bin"),    // Homebrew on Intel, official installers
};

bool developerDirectoryHasGit(const QString &developerDir)
{
    return !developerDir.isEmpty()
           && QFileInfo::exists(QDir(developerDir).filePath(QStringLiteral("usr/bin/git")));
}

class MacPlatform final : public IPlatform {
public:
    QStringList extraGitSearchDirectories() const override
    {
        QStringList dirs = kToolDirectories + QStringList{QStringLiteral("/usr/bin")};
        // Last: a Git shipped inside the bundle, if this build has one.
        if (const QString bundled = BundledRuntime::gitDirectory(); !bundled.isEmpty())
            dirs << bundled;
        return dirs;
    }

    bool wouldTriggerInstallPrompt(const QString &gitPath) const override
    {
        if (QFileInfo(gitPath).absoluteFilePath() != QStringLiteral("/usr/bin/git"))
            return false;

        // /usr/bin/git is a shim that forwards to the active developer directory.
        // If none has git, running it opens the "install Command Line Tools" dialog.
        if (developerDirectoryHasGit(qEnvironmentVariable("DEVELOPER_DIR")))
            return false;
        const QFileInfo selectLink(QStringLiteral("/var/db/xcode_select_link"));
        if (selectLink.isSymLink() && developerDirectoryHasGit(selectLink.symLinkTarget()))
            return false;
        return !developerDirectoryHasGit(QStringLiteral("/Library/Developer/CommandLineTools"))
               && !developerDirectoryHasGit(
                   QStringLiteral("/Applications/Xcode.app/Contents/Developer"));
    }

    GitInstallHelp gitInstallHelp() const override
    {
        return {QStringLiteral("mac"), QUrl(QStringLiteral("https://git-scm.com/download/mac"))};
    }

    void prepareGitProcess(QProcess &process) const override
    {
        // Apps started from Finder get a minimal PATH, so git couldn't find git-lfs or
        // credential helpers installed by Homebrew. Add those folders if they are missing.
        QProcessEnvironment env = process.processEnvironment();
        if (env.isEmpty())
            env = QProcessEnvironment::systemEnvironment();
        QStringList path = env.value(QStringLiteral("PATH")).split(QLatin1Char(':'), Qt::SkipEmptyParts);
        for (const QString &dir : kToolDirectories) {
            if (!path.contains(dir) && QFileInfo(dir).isDir())
                path.append(dir);
        }
        env.insert(QStringLiteral("PATH"), path.join(QLatin1Char(':')));
        BundledRuntime::addToPath(env); // the git-lfs shipped with GitEase, after anything installed
        process.setProcessEnvironment(env);
    }

    void lowerPriority(QProcess &process) const override
    {
        process.setChildProcessModifier([] { (void)::nice(10); });
    }

    int legacyMaxPathLength() const override { return 0; }

    bool isFileInUse(const QString &) const override { return false; }

    void revealInFileManager(const QString &absolutePath) const override
    {
        QProcess::startDetached(QStringLiteral("/usr/bin/open"), {QStringLiteral("-R"), absolutePath});
    }

    QString preferredWidgetStyle() const override { return {}; }

    /// Accessibility's "Reduce motion", read from its preference; false when macOS keeps it from GitEase.
    /// Asks the defaults tool and waits for it briefly, so it is for startup and settings changes only.
    bool prefersReducedMotion() const override
    {
        QProcess defaults;
        defaults.start(QStringLiteral("/usr/bin/defaults"),
                       {QStringLiteral("read"), QStringLiteral("com.apple.universalaccess"), QStringLiteral("reduceMotion")});
        if (!defaults.waitForFinished(kDefaultsWaitMs) || defaults.exitCode() != 0)
            return false;
        return defaults.readAllStandardOutput().trimmed() == "1";
    }
    bool usesCustomTitleBar() const override { return false; }
    bool installCustomFrame(quintptr, CustomFrame) const override { return false; }

    std::optional<SystemPicture> systemThumbnail(const QString &, int) const override
    {
        // TODO: QLThumbnailGenerator (QuickLookThumbnailing) needs an Objective-C++ file; until then macOS gets the embedded previews and kind icons.
        return std::nullopt;
    }

    void prepareApplication() const override {}

    bool storeSecret(const QString &service, const QString &account, const QByteArray &secret) const override
    {
        return keychain::store(service, account, secret);
    }

    std::optional<QByteArray> readSecret(const QString &service, const QString &account) const override
    {
        return keychain::read(service, account);
    }

    void deleteSecret(const QString &service, const QString &account) const override
    {
        keychain::remove(service, account);
    }

    void writeStandardOutput(const QByteArray &data) const override
    {
        std::fwrite(data.constData(), 1, size_t(data.size()), stdout);
        std::fflush(stdout);
    }
};

} // namespace

std::unique_ptr<IPlatform> createPlatform()
{
    return std::make_unique<MacPlatform>();
}

} // namespace gitease::platform
