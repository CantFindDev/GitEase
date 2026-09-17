#include "support/TempRepo.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QStandardPaths>
#include <QTest>

namespace gitease::test {

TempRepo::TempRepo(const QString &folderName)
{
    if (!m_tempDir.isValid())
        return;
    m_root = QDir::cleanPath(m_tempDir.filePath(folderName));
    if (!QDir().mkpath(m_root))
        return;

    git({QStringLiteral("init"), QStringLiteral("--initial-branch=main")});
    // Local config only, so tests don't depend on (or touch) the machine's git setup.
    git({QStringLiteral("config"), QStringLiteral("user.name"), QStringLiteral("GitEase Test")});
    git({QStringLiteral("config"), QStringLiteral("user.email"), QStringLiteral("test@gitease.invalid")});
    git({QStringLiteral("config"), QStringLiteral("commit.gpgsign"), QStringLiteral("false")});
    git({QStringLiteral("config"), QStringLiteral("core.autocrlf"), QStringLiteral("false")});
    m_valid = QFileInfo(QDir(m_root).filePath(QStringLiteral(".git"))).isDir();
}

QString TempRepo::gitPath()
{
    return QStandardPaths::findExecutable(QStringLiteral("git"));
}

QString TempRepo::path(const QString &relative) const
{
    return QDir(m_root).filePath(relative);
}

QByteArray TempRepo::git(const QStringList &arguments) const
{
    QProcess process;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("LC_ALL"), QStringLiteral("C"));
    env.insert(QStringLiteral("GIT_TERMINAL_PROMPT"), QStringLiteral("0"));
    process.setProcessEnvironment(env);
    process.setWorkingDirectory(m_root);
    process.start(gitPath(), arguments);
    const bool finished = process.waitForFinished(60000);
    if (!finished || process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) {
        QTest::qFail(qPrintable(QStringLiteral("git %1 failed: %2")
                                    .arg(arguments.join(QLatin1Char(' ')),
                                         QString::fromUtf8(process.readAllStandardError()))),
                     __FILE__, __LINE__);
    }
    return process.readAllStandardOutput();
}

void TempRepo::writeFile(const QString &relative, const QByteArray &content) const
{
    const QString absolute = path(relative);
    QDir().mkpath(QFileInfo(absolute).absolutePath());
    QFile file(absolute);
    if (!file.open(QIODevice::WriteOnly) || file.write(content) != content.size())
        QTest::qFail(qPrintable(QStringLiteral("could not write %1").arg(absolute)), __FILE__, __LINE__);
}

QByteArray TempRepo::readFile(const QString &relative) const
{
    QFile file(path(relative));
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

bool TempRepo::exists(const QString &relative) const
{
    return QFileInfo::exists(path(relative));
}

void TempRepo::commitAll(const QString &message) const
{
    git({QStringLiteral("add"), QStringLiteral("--all")});
    git({QStringLiteral("commit"), QStringLiteral("--quiet"), QStringLiteral("-m"), message});
}

} // namespace gitease::test
