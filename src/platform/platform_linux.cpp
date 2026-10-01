#include "platform/IPlatform.h"

#include "platform/BundledRuntime.h"

#include "platform/Keychain.h"

#include <cstdio>

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QImage>
#include <QUrl>
#include <QDesktopServices>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>

namespace gitease::platform {
namespace {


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
        return {QStringLiteral("linux"), QUrl(QStringLiteral("https://git-scm.com/download/linux"))};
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

    // The desktops disagree about where this setting lives (GNOME, KDE and the rest each have
    // their own); until one of them is a platform GitEase ships to, the Settings switch decides.
    bool prefersReducedMotion() const override { return false; }
    bool usesCustomTitleBar() const override { return true; }
    bool installCustomFrame(quintptr, CustomFrame) const override { return false; }

    std::optional<SystemPicture> systemThumbnail(const QString &absolutePath, int side) const override
    {
        const QByteArray uri = QUrl::fromLocalFile(absolutePath).toEncoded();
        const QString name = QString::fromLatin1(QCryptographicHash::hash(uri, QCryptographicHash::Md5).toHex()) + QStringLiteral(".png");
        const QString cache = qEnvironmentVariable("XDG_CACHE_HOME", QDir::homePath() + QStringLiteral("/.cache"));
        const QStringList sizes = side > 256 ? QStringList{QStringLiteral("xx-large"), QStringLiteral("x-large"), QStringLiteral("large")}
                                             : QStringList{QStringLiteral("large"), QStringLiteral("x-large"), QStringLiteral("normal")};
        for (const QString &size : sizes) {
            const QImage image(cache + QStringLiteral("/thumbnails/") + size + QLatin1Char('/') + name);
            if (image.isNull())
                continue;
            const QImage argb = image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
            SystemPicture picture;
            picture.width = argb.width();
            picture.height = argb.height();
            for (int row = 0; row < argb.height(); ++row)
                picture.pixels.append(reinterpret_cast<const char *>(argb.constScanLine(row)), argb.width() * 4);
            return picture;
        }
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
    return std::make_unique<LinuxPlatform>();
}

} // namespace gitease::platform
