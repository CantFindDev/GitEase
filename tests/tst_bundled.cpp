// The Git and Git LFS GitEase ships with, so somebody who has never installed a developer tool can
// still use it. Everything here is skipped when this build has no bundled copy
// (tools/fetch-runtime.ps1 puts one there); CI and release builds do have one.

#include "core/parsing/VersionParser.h"
#include "platform/BundledRuntime.h"
#include "platform/IPlatform.h"

#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>
#include <QStandardPaths>
#include <QTest>

using namespace gitease;
using namespace gitease::core;
namespace BundledRuntime = gitease::platform::BundledRuntime;

namespace {

QString executable(const QString &folder, const QString &name)
{
    if (folder.isEmpty())
        return {};
#ifdef Q_OS_WIN
    const QString file = QDir(folder).filePath(name + QStringLiteral(".exe"));
#else
    const QString file = QDir(folder).filePath(name);
#endif
    return QFileInfo(file).isExecutable() ? file : QString();
}

// Runs the given program with no reliance on anything the computer has installed.
QString runFor(const QString &program, const QStringList &arguments)
{
    QProcess process;
    process.setProgram(program);
    process.setArguments(arguments);
    process.start();
    if (!process.waitForFinished(30000) || process.exitCode() != 0)
        return {};
    return QString::fromUtf8(process.readAllStandardOutput()).trimmed();
}

} // namespace

class TestBundled : public QObject {
    Q_OBJECT
private slots:
    void initTestCase()
    {
        m_runtime = BundledRuntime::directory();
        if (m_runtime.isEmpty())
            QSKIP("This build ships no Git of its own (run tools/fetch-runtime.ps1 to add one)");
    }

    void theShippedGitRunsAndIsNewEnough()
    {
#ifndef Q_OS_WIN
        if (BundledRuntime::gitDirectory().isEmpty())
            QSKIP("Git itself is only shipped on Windows; macOS and Linux always have one");
#endif
        const QString git = executable(BundledRuntime::gitDirectory(), QStringLiteral("git"));
        QVERIFY2(!git.isEmpty(), qPrintable(BundledRuntime::gitDirectory()));

        const QString answer = runFor(git, {QStringLiteral("--version")});
        QVERIFY2(answer.startsWith(QStringLiteral("git version")), qPrintable(answer));
        const QVersionNumber version = parseGitVersion(answer.toUtf8());
        QVERIFY2(!version.isNull() && version >= kMinimumGitVersion, qPrintable(answer));
    }

    // The point of shipping Git LFS: `git lfs` has to answer without anything being installed.
    void theShippedGitFindsTheShippedGitLfs()
    {
        const QString git = executable(BundledRuntime::gitDirectory(), QStringLiteral("git"));
        if (git.isEmpty())
            QSKIP("no Git is shipped on this platform");
        QVERIFY(!executable(BundledRuntime::gitLfsDirectory(), QStringLiteral("git-lfs")).isEmpty());

        const QString answer = runFor(git, {QStringLiteral("lfs"), QStringLiteral("version")});
        QVERIFY2(answer.startsWith(QStringLiteral("git-lfs/")), qPrintable(answer));
    }

    // A git process started by GitEase can reach the shipped Git LFS even when the computer's own
    // Git is the one being used, because the shipped folders are added to its PATH.
    void theShippedToolsAreAddedToPathLast()
    {
        QProcessEnvironment environment;
        environment.insert(QStringLiteral("PATH"), QStringLiteral("/somewhere/first"));
        BundledRuntime::addToPath(environment);

        const QStringList path = environment.value(QStringLiteral("PATH"))
                                     .split(QDir::listSeparator(), Qt::SkipEmptyParts);
        QCOMPARE(path.constFirst(), QStringLiteral("/somewhere/first")); // installed tools keep winning
        QVERIFY(path.size() > 1);
        QVERIFY(path.contains(QDir::toNativeSeparators(BundledRuntime::gitLfsDirectory())));

        // Asking twice doesn't pile the same folders up again.
        const int size = path.size();
        BundledRuntime::addToPath(environment);
        QCOMPARE(environment.value(QStringLiteral("PATH")).split(QDir::listSeparator(), Qt::SkipEmptyParts).size(), size);
    }

private:
    QString m_runtime;
};

QTEST_GUILESS_MAIN(TestBundled)
#include "tst_bundled.moc"
