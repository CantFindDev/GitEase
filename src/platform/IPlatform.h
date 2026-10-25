#pragma once

#include <QByteArray>
#include <QPoint>
#include <QString>
#include <QStringList>
#include <QUrl>

#include <functional>
#include <memory>
#include <optional>

class QProcess;

namespace gitease::platform {

// How to install Git on this computer. The sentences are not here: `id` says which set of steps
// applies ("windows", "mac", "linux") and the UI reads them from the wording files, because
// platform sits below core and cannot look a sentence up.
struct GitInstallHelp {
    QString id;
    QUrl downloadUrl;
};

/// A picture handed across the platform layer as plain pixels, so the interface needs no Qt Gui:
/// 32-bit premultiplied ARGB words in the machine's byte order, rows from the top down.
struct SystemPicture {
    int width = 0;
    int height = 0;
    QByteArray pixels;
};

/// What lies under a point of a window whose title bar GitEase draws itself.
enum class FrameHit { Client, Caption, MaximizeButton };

/// The UI's half of a custom title bar: what is under a point (device pixels from the top-left of
/// the window's client area), and when the pointer comes onto or leaves the maximise button.
struct CustomFrame {
    std::function<FrameHit(const QPoint &devicePoint)> hitAt;
    std::function<void(bool over)> maximizeHovered;
};

// Everything that differs between Windows, macOS and Linux lives behind this interface.
// Exactly one implementation (platform_win/mac/linux.cpp) is compiled in, chosen by CMake.
class IPlatform {
public:
    virtual ~IPlatform() = default;

    // Folders searched for git after PATH (GUI apps on macOS don't inherit the shell PATH).
    virtual QStringList extraGitSearchDirectories() const = 0;

    // True if running this git would pop up an OS install dialog instead of running git
    // (the macOS /usr/bin/git stub without Command Line Tools). Must not execute the file.
    virtual bool wouldTriggerInstallPrompt(const QString &gitPath) const = 0;

    virtual GitInstallHelp gitInstallHelp() const = 0;

    // Called right before a git process starts, after its environment is set.
    virtual void prepareGitProcess(QProcess &process) const = 0;

    // Called after prepareGitProcess for work that may wait: the process runs below normal priority.
    virtual void lowerPriority(QProcess &process) const = 0;

    // Classic path length limit (260 on Windows), or 0 when there is no practical limit.
    virtual int legacyMaxPathLength() const = 0;

    // True if another program holds the file open so git can't replace it.
    virtual bool isFileInUse(const QString &absolutePath) const = 0;

    virtual void revealInFileManager(const QString &absolutePath) const = 0;

    /// The thumbnail the operating system keeps or makes for a file, about `side` pixels across,
    /// or nothing. Runs on a worker thread, never shows a window, and never falls back to an icon.
    virtual std::optional<SystemPicture> systemThumbnail(const QString &absolutePath, int side) const = 0;

    // Widget style key to use (empty = Qt's default for this OS). Must support light and dark.
    virtual QString preferredWidgetStyle() const = 0;

    // Whether the person has asked their computer for less movement on screen. GitEase then plays
    // no animations at all, which docs/07 requires.
    virtual bool prefersReducedMotion() const = 0;

    /// Whether GitEase draws its own title bar (Apple-style buttons in the menu bar) instead of the
    /// system's. False on macOS, whose own title bar already looks that way.
    virtual bool usesCustomTitleBar() const = 0;
    /// Keeps the system's own moving (live), snapping, resizing, shadow and snap layouts for a
    /// window whose title bar GitEase draws; `window` is its native handle (QWindow::winId). False
    /// where the platform has no such hook, and the title bar uses QWindow::startSystemMove instead.
    virtual bool installCustomFrame(quintptr window, CustomFrame frame) const = 0;

    // Called once after the QApplication exists, before any window is shown.
    virtual void prepareApplication() const = 0;

    // ---- OS keychain: Windows Credential Manager, macOS Keychain, Linux Secret Service ----
    // Synchronous; may briefly block (or show the system's unlock prompt on Linux).
    virtual bool storeSecret(const QString &service, const QString &account, const QByteArray &secret) const = 0;
    virtual std::optional<QByteArray> readSecret(const QString &service, const QString &account) const = 0;
    virtual void deleteSecret(const QString &service, const QString &account) const = 0;

    // Writes to this process's standard output, also for GUI programs started by another program
    // (GitEase answering git's sign-in question). Works without a QApplication.
    virtual void writeStandardOutput(const QByteArray &data) const = 0;
};

std::unique_ptr<IPlatform> createPlatform();

} // namespace gitease::platform
