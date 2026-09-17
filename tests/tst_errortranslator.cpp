#include "core/errors/GitErrorTranslator.h"

#include <QTest>

using namespace gitease::core;
using Kind = UserFacingError::Kind;

Q_DECLARE_METATYPE(gitease::core::UserFacingError::Kind)

namespace {

GitResult failure(const char *stderrText)
{
    GitResult result;
    result.started = true;
    result.exitCode = 128;
    result.standardError = QString::fromUtf8(stderrText);
    return result;
}

} // namespace

class TestErrorTranslator : public QObject {
    Q_OBJECT
private slots:
    void classification_data()
    {
        QTest::addColumn<QByteArray>("stderrText");
        QTest::addColumn<Kind>("kind");

        QTest::newRow("not a repo")
            << QByteArray("fatal: not a git repository (or any of the parent directories): .git") << Kind::NotARepository;
        QTest::newRow("dubious ownership")
            << QByteArray("fatal: detected dubious ownership in repository at 'D:/shared'\nTo add an exception "
                          "for this directory, call:\n\n\tgit config --global --add safe.directory D:/shared")
            << Kind::UntrustedFolder;
        QTest::newRow("windows long path")
            << QByteArray("error: unable to create file art/very/deep/file.png: Filename too long") << Kind::PathTooLong;
        QTest::newRow("index lock")
            << QByteArray("fatal: Unable to create 'C:/p/.git/index.lock': File exists.\n\nAnother git process "
                          "seems to be running in this repository")
            << Kind::RepositoryBusy;
        QTest::newRow("file in use (windows)")
            << QByteArray("error: unable to unlink old 'Assets/Level.unity': Invalid argument") << Kind::FileInUse;
        QTest::newRow("file in use (permission)")
            << QByteArray("error: unable to create file cover.psd: Permission denied") << Kind::FileInUse;
        QTest::newRow("ssh key rejected")
            << QByteArray("git@github.com: Permission denied (publickey).\nfatal: Could not read from remote repository.")
            << Kind::SignInFailed;
        QTest::newRow("https auth")
            << QByteArray("fatal: could not read Username for 'https://github.com': terminal prompts disabled")
            << Kind::SignInFailed;
        QTest::newRow("offline")
            << QByteArray("fatal: unable to access 'https://github.com/a/b.git/': Could not resolve host: github.com")
            << Kind::NetworkUnavailable;
        QTest::newRow("unknown") << QByteArray("fatal: something brand new happened") << Kind::Unknown;
    }

    void classification()
    {
        QFETCH(QByteArray, stderrText);
        QFETCH(Kind, kind);
        const GitCommand command{{QStringLiteral("status")}, QStringLiteral("/tmp/p")};
        const UserFacingError error = GitErrorTranslator::translate(command, failure(stderrText.constData()));
        QCOMPARE(error.kind, kind);
        QVERIFY(!error.title.isEmpty());
        QVERIFY(!error.suggestion.isEmpty());
    }

    void gitThatDidNotStart()
    {
        GitResult result;
        result.launchError = QStringLiteral("No such file or directory");
        const UserFacingError error = GitErrorTranslator::translate(GitCommand{{QStringLiteral("status")}}, result);
        QCOMPARE(error.kind, Kind::GitNotRunnable);
        QVERIFY(error.details.contains(QStringLiteral("No such file or directory")));
    }

    void detailsKeepRawOutputOutOfTheMessage()
    {
        const GitCommand command{{QStringLiteral("status"), QStringLiteral("--porcelain=v2")}, QStringLiteral("/p")};
        const UserFacingError error = GitErrorTranslator::translate(command, failure("fatal: weird internal thing"));
        QVERIFY(!error.message.contains(QStringLiteral("fatal")));
        QVERIFY(error.details.contains(QStringLiteral("git status --porcelain=v2")));
        QVERIFY(error.details.contains(QStringLiteral("fatal: weird internal thing")));
        QVERIFY(error.details.contains(QStringLiteral("exit code: 128")));
    }
};

QTEST_GUILESS_MAIN(TestErrorTranslator)
#include "tst_errortranslator.moc"
