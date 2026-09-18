#include "platform/IPlatform.h"

#include "platform/BundledRuntime.h"

#include "platform/Keychain.h"

#include <cstdio>

#include <QCoreApplication>
#include <QDesktopServices>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>

namespace gitease::platform {
namespace {

QString tr(const char *text)
{
    return QCoreApplication::translate("LinuxPlatform", text);
}

class LinuxPlatform final : public IPlatform {
public:
    QStringList extraGitSearchDirectories() const override
    {
        QStringList dirs{QStringLiteral("/usr/bin"), QStringLiteral("/usr/local/bin")};
        // Last: a Git shipped next to GitEase, if this build has one.
        if (const QString bundled = BundledRuntime::gitDirectory(); !bundled.isEmpty())
            dirs << bundled;
        return dirs;
    }

    bool wouldTriggerInstallPrompt(const QString &) const override { return false; }

    GitInstallHelp gitInstallHelp() const override
    {
        return {tr("GitEase needs Git"),
                {tr("Open your Software Center (or a terminal)."),
                 tr("Install the \"git\" and \"git-lfs\" packages. On Ubuntu or Debian: "
                    "sudo apt install git git-lfs"),
                 tr("Come back here and click \"Check again\".")},
                QUrl(QStringLiteral("https://git-scm.com/download/linux"))};
    }

    void prepareGitProcess(QProcess &process) const override
    {
        // So `git lfs` works on a computer where only git itself is installed.
        QProcessEnvironment env = process.processEnvironment();
        if (env.isEmpty())
            env = QProcessEnvironment::systemEnvironment();
        BundledRuntime::addToPath(env);
        process.setProcessEnvironment(env);
    }

    int legacyMaxPathLength() const override { return 0; }

    bool isFileInUse(const QString &) const override { return false; }

    void revealInFileManager(const QString &absolutePath) const override
    {
        // There is no universal "select this file" call on Linux; open the containing folder.
        const QFileInfo info(absolutePath);
        const QString folder = info.isDir() ? info.absoluteFilePath() : info.absolutePath();
        QDesktopServices::openUrl(QUrl::fromLocalFile(folder));
    }

    QString preferredWidgetStyle() const override { return {}; }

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
    return std::make_unique<LinuxPlatform>();
}

} // namespace gitease::platform
