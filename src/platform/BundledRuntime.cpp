#include "platform/BundledRuntime.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QProcessEnvironment>

namespace gitease::platform::BundledRuntime {
namespace {

QString firstExistingDirectory(const QStringList &candidates)
{
    for (const QString &candidate : candidates) {
        if (QFileInfo(candidate).isDir())
            return QDir::cleanPath(candidate);
    }
    return {};
}

} // namespace

QString directory()
{
    const QDir next(QCoreApplication::applicationDirPath());
    return firstExistingDirectory({
        next.filePath(QStringLiteral("runtime")),               // Windows and Linux: beside the program
        next.filePath(QStringLiteral("../Resources/runtime")),  // macOS: inside the bundle
    });
}

QString gitDirectory()
{
    const QString root = directory();
    if (root.isEmpty())
        return {};
    const QDir runtime(root);
    // MinGit keeps git.exe in cmd/; a plain copy may keep it in bin/ or at the top.
    return firstExistingDirectory({
        runtime.filePath(QStringLiteral("git/cmd")),
        runtime.filePath(QStringLiteral("git/bin")),
        runtime.filePath(QStringLiteral("git")),
    });
}

QString gitLfsDirectory()
{
    const QString root = directory();
    if (root.isEmpty())
        return {};
    return firstExistingDirectory({QDir(root).filePath(QStringLiteral("git-lfs"))});
}

void addToPath(QProcessEnvironment &environment)
{
    QStringList add;
    for (const QString &dir : {gitDirectory(), gitLfsDirectory()}) {
        if (!dir.isEmpty())
            add.append(QDir::toNativeSeparators(dir));
    }
    if (add.isEmpty())
        return;

    const QString key = QStringLiteral("PATH");
    QStringList path = environment.value(key).split(QDir::listSeparator(), Qt::SkipEmptyParts);
    for (const QString &dir : std::as_const(add)) {
        if (!path.contains(dir, Qt::CaseInsensitive))
            path.append(dir); // last: whatever the computer already has keeps winning
    }
    environment.insert(key, path.join(QDir::listSeparator()));
}

} // namespace gitease::platform::BundledRuntime
