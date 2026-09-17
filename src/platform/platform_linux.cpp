#include "platform/IPlatform.h"

#include <QCoreApplication>
#include <QDesktopServices>
#include <QFileInfo>
#include <QProcess>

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
        return {QStringLiteral("/usr/bin"), QStringLiteral("/usr/local/bin")};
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

    void prepareGitProcess(QProcess &) const override {}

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
};

} // namespace

std::unique_ptr<IPlatform> createPlatform()
{
    return std::make_unique<LinuxPlatform>();
}

} // namespace gitease::platform
