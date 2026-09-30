#include "platform/IPlatform.h"

#include "platform/BundledRuntime.h"
#include "platform/Keychain.h"

#include <QCoreApplication>
#include <QDir>
#include <QFont>
#include <QFontDatabase>
#include <QProcess>
#include <QProcessEnvironment>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <shobjidl.h>

namespace gitease::platform {
namespace {

/// The pixels of `bitmap` as 32-bit premultiplied ARGB, top row first. Shell thumbnails without
/// transparency come with every alpha at 0, so those are made opaque.
std::optional<SystemPicture> bitmapPixels(HBITMAP bitmap)
{
    BITMAP info{};
    if (GetObjectW(bitmap, sizeof(info), &info) == 0 || info.bmWidth <= 0 || info.bmHeight == 0)
        return std::nullopt;
    SystemPicture picture;
    picture.width = info.bmWidth;
    picture.height = info.bmHeight < 0 ? -info.bmHeight : info.bmHeight;
    picture.pixels.resize(qsizetype(picture.width) * picture.height * 4);
    BITMAPINFO layout{};
    layout.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    layout.bmiHeader.biWidth = picture.width;
    layout.bmiHeader.biHeight = -picture.height;
    layout.bmiHeader.biPlanes = 1;
    layout.bmiHeader.biBitCount = 32;
    layout.bmiHeader.biCompression = BI_RGB;
    HDC screen = GetDC(nullptr);
    const int rows = GetDIBits(screen, bitmap, 0, UINT(picture.height), picture.pixels.data(), &layout, DIB_RGB_COLORS);
    ReleaseDC(nullptr, screen);
    if (rows != picture.height)
        return std::nullopt;
    auto *words = reinterpret_cast<quint32 *>(picture.pixels.data());
    const qsizetype count = qsizetype(picture.width) * picture.height;
    bool anyAlpha = false;
    for (qsizetype i = 0; i < count && !anyAlpha; ++i)
        anyAlpha = (words[i] >> 24) != 0;
    if (!anyAlpha) {
        for (qsizetype i = 0; i < count; ++i)
            words[i] |= 0xff000000u;
    }
    return picture;
}


class WindowsPlatform final : public IPlatform {
public:
    QStringList extraGitSearchDirectories() const override
    {
        QStringList dirs;
        // Resolve Program Files through the environment instead of assuming a drive letter.
        for (const char *variable : {"ProgramW6432", "ProgramFiles"}) {
            const QString root = qEnvironmentVariable(variable);
            if (!root.isEmpty())
                dirs << QDir(root).filePath(QStringLiteral("Git/cmd"));
        }
        const QString localAppData = qEnvironmentVariable("LOCALAPPDATA");
        if (!localAppData.isEmpty())
            dirs << QDir(localAppData).filePath(QStringLiteral("Programs/Git/cmd"));
        // Last: the Git that came with GitEase, for a computer that has none of its own.
        if (const QString bundled = BundledRuntime::gitDirectory(); !bundled.isEmpty())
            dirs << bundled;
        dirs.removeDuplicates();
        return dirs;
    }

    bool wouldTriggerInstallPrompt(const QString &) const override { return false; }

    GitInstallHelp gitInstallHelp() const override
    {
        return {QStringLiteral("windows"), QUrl(QStringLiteral("https://git-scm.com/download/win"))};
    }

    void prepareGitProcess(QProcess &process) const override
    {
        // git.exe is a console program: without this a console window flashes on every call.
        process.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments *args) {
            args->flags |= CREATE_NO_WINDOW;
        });
        // So `git lfs` works on a computer where only git itself is installed.
        QProcessEnvironment env = process.processEnvironment();
        if (env.isEmpty())
            env = QProcessEnvironment::systemEnvironment();
        BundledRuntime::addToPath(env);
        process.setProcessEnvironment(env);
    }

    int legacyMaxPathLength() const override { return MAX_PATH; }

    bool isFileInUse(const QString &absolutePath) const override
    {
        const std::wstring path = QDir::toNativeSeparators(absolutePath).toStdWString();
        // Asking for exclusive access fails with a sharing violation while another program has it open.
        HANDLE handle = CreateFileW(path.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING,
                                    FILE_ATTRIBUTE_NORMAL, nullptr);
        if (handle != INVALID_HANDLE_VALUE) {
            CloseHandle(handle);
            return false;
        }
        const DWORD error = GetLastError();
        return error == ERROR_SHARING_VIOLATION || error == ERROR_LOCK_VIOLATION;
    }

    void revealInFileManager(const QString &absolutePath) const override
    {
        QProcess explorer;
        explorer.setProgram(QStringLiteral("explorer.exe"));
        // Explorer only understands /select when the path is quoted after the comma.
        explorer.setNativeArguments(
            QStringLiteral("/select,\"%1\"").arg(QDir::toNativeSeparators(absolutePath)));
        explorer.startDetached();
    }

    std::optional<SystemPicture> systemThumbnail(const QString &absolutePath, int side) const override
    {
        const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        const bool ownsCom = SUCCEEDED(com);
        std::optional<SystemPicture> picture;
        IShellItemImageFactory *factory = nullptr;
        const std::wstring path = QDir::toNativeSeparators(absolutePath).toStdWString();
        if (SUCCEEDED(SHCreateItemFromParsingName(path.c_str(), nullptr, IID_PPV_ARGS(&factory))) && factory) {
            HBITMAP bitmap = nullptr;
            if (SUCCEEDED(factory->GetImage(SIZE{side, side}, SIIGBF_BIGGERSIZEOK | SIIGBF_THUMBNAILONLY, &bitmap)) && bitmap) {
                picture = bitmapPixels(bitmap);
                DeleteObject(bitmap);
            }
            factory->Release();
        }
        if (ownsCom)
            CoUninitialize();
        return picture;
    }

    QString preferredWidgetStyle() const override
    {
        // The Windows 11 style is the native-looking style that also supports dark mode.
        return QStringLiteral("windows11");
    }

    bool usesCustomTitleBar() const override { return true; }

    bool prefersReducedMotion() const override
    {
        // Windows calls it "Show animations in Windows"; when it is off, nothing should move.
        BOOL animations = TRUE;
        if (!SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animations, 0))
            return false;
        return animations == FALSE;
    }

    void prepareApplication() const override
    {
        // The Windows 11 style draws check marks and arrows with the "Segoe Fluent Icons" font,
        // which Windows 10 doesn't have. "Segoe MDL2 Assets" uses the same symbol codes.
        const QString fluent = QStringLiteral("Segoe Fluent Icons");
        const QString mdl2 = QStringLiteral("Segoe MDL2 Assets");
        if (!QFontDatabase::hasFamily(fluent) && QFontDatabase::hasFamily(mdl2))
            QFont::insertSubstitution(fluent, mdl2);
    }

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
        // A GUI program's C runtime may not be connected to the pipe git gave it; the handle is.
        const HANDLE output = GetStdHandle(STD_OUTPUT_HANDLE);
        if (output == nullptr || output == INVALID_HANDLE_VALUE)
            return;
        DWORD written = 0;
        WriteFile(output, data.constData(), DWORD(data.size()), &written, nullptr);
    }
};

} // namespace

std::unique_ptr<IPlatform> createPlatform()
{
    return std::make_unique<WindowsPlatform>();
}

} // namespace gitease::platform
