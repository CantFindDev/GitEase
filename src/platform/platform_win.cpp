#include "platform/IPlatform.h"

#include "platform/BundledRuntime.h"
#include "platform/Keychain.h"

#include <QAbstractNativeEventFilter>
#include <QCoreApplication>
#include <QHash>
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
#include <windowsx.h>
#include <dwmapi.h>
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


/// The styles that give a frameless window the system's moving, snapping and resizing.
constexpr LONG_PTR kFrameStyles = WS_THICKFRAME | WS_CAPTION | WS_SYSMENU | WS_MAXIMIZEBOX | WS_MINIMIZEBOX;

/// A window with GitEase's own title bar, and whether the pointer is over its maximise button.
struct FramedWindow {
    CustomFrame frame;
    bool overMaximize = false;
    bool pressingMaximize = false; ///< the left button went down on the maximise button
};

QHash<HWND, FramedWindow> &framedWindows()
{
    static QHash<HWND, FramedWindow> windows;
    return windows;
}

/// How thick the invisible resize border of `hwnd` is, in device pixels.
int frameThickness(HWND hwnd)
{
    const UINT dpi = GetDpiForWindow(hwnd);
    return GetSystemMetricsForDpi(SM_CXSIZEFRAME, dpi) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);
}

/// Answers the non-client messages of framed windows: no visible frame, the system's own resize
/// edges, the UI's caption and maximise button, so Windows moves, snaps and offers snap layouts.
/// Mouse messages arrive from the event loop with no `result`; the maximise button's hover, press
/// and release are answered there, because the button is not one the system draws or presses.
class FrameFilter final : public QAbstractNativeEventFilter {
public:
    bool nativeEventFilter(const QByteArray &eventType, void *message, qintptr *result) override
    {
        if (eventType != "windows_generic_MSG")
            return false;
        const MSG *msg = static_cast<const MSG *>(message);
        const auto found = framedWindows().find(msg->hwnd);
        if (found == framedWindows().end())
            return false;
        FramedWindow &framed = found.value();
        const HWND hwnd = msg->hwnd;
        switch (msg->message) {
        case WM_NCCALCSIZE:
            if (msg->wParam == TRUE && result) {
                if (IsZoomed(hwnd)) {
                    auto *params = reinterpret_cast<NCCALCSIZE_PARAMS *>(msg->lParam);
                    const int inset = frameThickness(hwnd);
                    params->rgrc[0].left += inset;
                    params->rgrc[0].top += inset;
                    params->rgrc[0].right -= inset;
                    params->rgrc[0].bottom -= inset;
                }
                *result = 0;
                return true;
            }
            return false;
        case WM_NCHITTEST: {
            if (!result)
                return false;
            const POINT screen{GET_X_LPARAM(msg->lParam), GET_Y_LPARAM(msg->lParam)};
            RECT window;
            GetWindowRect(hwnd, &window);
            if (!IsZoomed(hwnd)) {
                const int border = frameThickness(hwnd);
                const bool left = screen.x < window.left + border;
                const bool right = screen.x >= window.right - border;
                const bool top = screen.y < window.top + border;
                const bool bottom = screen.y >= window.bottom - border;
                if (top && left) { *result = HTTOPLEFT; return true; }
                if (top && right) { *result = HTTOPRIGHT; return true; }
                if (bottom && left) { *result = HTBOTTOMLEFT; return true; }
                if (bottom && right) { *result = HTBOTTOMRIGHT; return true; }
                if (left) { *result = HTLEFT; return true; }
                if (right) { *result = HTRIGHT; return true; }
                if (top) { *result = HTTOP; return true; }
                if (bottom) { *result = HTBOTTOM; return true; }
            }
            POINT client = screen;
            ScreenToClient(hwnd, &client);
            const FrameHit hit = framed.frame.hitAt ? framed.frame.hitAt(QPoint(client.x, client.y)) : FrameHit::Client;
            *result = hit == FrameHit::Caption ? HTCAPTION : hit == FrameHit::MaximizeButton ? HTMAXBUTTON : HTCLIENT;
            return true;
        }
        case WM_NCMOUSEMOVE: {
            const bool over = msg->wParam == HTMAXBUTTON;
            if (over) {
                TRACKMOUSEEVENT track{sizeof(TRACKMOUSEEVENT), TME_LEAVE | TME_NONCLIENT, hwnd, 0};
                TrackMouseEvent(&track);
            }
            setOverMaximize(framed, over);
            return false;
        }
        case WM_NCMOUSELEAVE:
        case WM_MOUSEMOVE:
            setOverMaximize(framed, false);
            return false;
        case WM_NCLBUTTONDOWN:
        case WM_NCLBUTTONDBLCLK:
            if (msg->wParam != HTMAXBUTTON)
                return false;
            framed.pressingMaximize = true;
            if (result)
                *result = 0;
            return true;
        case WM_NCLBUTTONUP: {
            const bool click = framed.pressingMaximize && msg->wParam == HTMAXBUTTON;
            framed.pressingMaximize = false;
            if (!click)
                return false;
            ShowWindow(hwnd, IsZoomed(hwnd) ? SW_RESTORE : SW_MAXIMIZE);
            if (result)
                *result = 0;
            return true;
        }
        case WM_LBUTTONUP:
            framed.pressingMaximize = false;
            return false;
        case WM_NCACTIVATE:
            if (!result)
                return false;
            *result = DefWindowProcW(hwnd, WM_NCACTIVATE, msg->wParam, -1);
            return true;
        case WM_STYLECHANGING:
            if (msg->wParam == WPARAM(GWL_STYLE)) {
                auto *styles = reinterpret_cast<STYLESTRUCT *>(msg->lParam);
                styles->styleNew |= DWORD(kFrameStyles);
            }
            return false;
        case WM_NCDESTROY:
            framedWindows().erase(found);
            return false;
        default:
            return false;
        }
    }

private:
    static void setOverMaximize(FramedWindow &framed, bool over)
    {
        if (framed.overMaximize == over)
            return;
        framed.overMaximize = over;
        if (framed.frame.maximizeHovered)
            framed.frame.maximizeHovered(over);
    }
};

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

    void lowerPriority(QProcess &process) const override
    {
        // Replaces prepareGitProcess's modifier, so it keeps the hidden console too.
        process.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments *args) {
            args->flags |= CREATE_NO_WINDOW | BELOW_NORMAL_PRIORITY_CLASS;
        });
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

    bool installCustomFrame(quintptr window, CustomFrame frame) const override
    {
        static FrameFilter filter;
        static const bool installed = [] {
            QCoreApplication::instance()->installNativeEventFilter(&filter);
            return true;
        }();
        Q_UNUSED(installed);
        const HWND hwnd = reinterpret_cast<HWND>(window);
        if (!hwnd)
            return false;
        framedWindows().insert(hwnd, {std::move(frame), false});
        SetWindowLongPtrW(hwnd, GWL_STYLE, GetWindowLongPtrW(hwnd, GWL_STYLE) | kFrameStyles);
        const MARGINS shadow{0, 0, 1, 0};
        DwmExtendFrameIntoClientArea(hwnd, &shadow);
        SetWindowPos(hwnd, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        return true;
    }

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
