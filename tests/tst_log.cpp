#include "core/log/Log.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

using namespace gitease::core;

// The log: what it writes, what it refuses to write, and that it keeps older runs.
// Redaction gets the most attention here, because a log is a file people paste into chat windows.
class TestLog : public QObject
{
    Q_OBJECT

private slots:
    void cleanup() { Log::stop(); }

    void hidesAPasswordInAnAddress();
    void hidesAnythingNamedLikeASecret();
    void hidesATokenWithNoLabel();
    void leavesOrdinaryTextAlone();
    void describesACommandReadably();
    void keepsGitFormatStringsIntact();

    void writesWhatWasLogged();
    void quietLevelsAreLeftOut();
    void keepsOlderRuns();
    void readsALevelByName();
    void survivesAFolderItCannotWrite();

private:
    QString logText(const QString &folder) const
    {
        QFile file(QDir(folder).filePath(QStringLiteral("gitease.log")));
        return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString();
    }
};

void TestLog::hidesAPasswordInAnAddress()
{
    const QString line = Log::redact(
        QStringLiteral("push https://ada:ghp_abcdefghijklmnopqrst@github.com/ada/book.git"));
    QVERIFY2(!line.contains(QStringLiteral("ghp_abcdefghijklmnopqrst")), qPrintable(line));
    // The person's own name is not a secret and is worth keeping, or the line stops being useful.
    QVERIFY2(line.contains(QStringLiteral("ada")), qPrintable(line));
    QVERIFY2(line.contains(QStringLiteral("github.com/ada/book.git")), qPrintable(line));
}

void TestLog::hidesAnythingNamedLikeASecret()
{
    for (const QString &line : {QStringLiteral("token=abc123def456"),
                                QStringLiteral("\"password\": \"hunter2\""),
                                QStringLiteral("Authorization: Bearer abcdef123456"),
                                QStringLiteral("api_key = zzzz9999")}) {
        const QString hidden = Log::redact(line);
        for (const QString &secret : {QStringLiteral("abc123def456"), QStringLiteral("hunter2"),
                                      QStringLiteral("abcdef123456"), QStringLiteral("zzzz9999")}) {
            if (line.contains(secret))
                QVERIFY2(!hidden.contains(secret), qPrintable(hidden));
        }
        QVERIFY2(hidden.contains(QStringLiteral("<hidden>")), qPrintable(hidden));
    }
}

void TestLog::hidesATokenWithNoLabel()
{
    const QString line = Log::redact(QStringLiteral("remote said: ghp_ABCDEFGHIJKLMNOPQRSTUVWX is invalid"));
    QVERIFY2(!line.contains(QStringLiteral("ghp_ABCDEFGHIJKLMNOPQRSTUVWX")), qPrintable(line));
    QVERIFY2(line.contains(QStringLiteral("is invalid")), qPrintable(line));
    const QString gitLab = Log::redact(QStringLiteral("remote said: glpat-ABCDEFGHIJKLMNOPQRST is invalid"));
    QVERIFY2(!gitLab.contains(QStringLiteral("ABCDEFGHIJKLMNOPQRST")), qPrintable(gitLab));
}

void TestLog::leavesOrdinaryTextAlone()
{
    // Over-eager hiding would make the log useless, which is the other way to get this wrong.
    const QString line = QStringLiteral("commit -m \"Rewrote the opening\" -- chapter-1.txt");
    QCOMPARE(Log::redact(line), line);
}

void TestLog::describesACommandReadably()
{
    const QString line = Log::describeCommand(
        QStringLiteral("C:/Program Files/Git/cmd/git.exe"),
        {QStringLiteral("commit"), QStringLiteral("-m"), QStringLiteral("two words")});
    // The whole path to git is noise; its name is not.
    QVERIFY2(!line.contains(QStringLiteral("Program Files")), qPrintable(line));
    QCOMPARE(line, QStringLiteral("git.exe commit -m \"two words\""));
}

void TestLog::keepsGitFormatStringsIntact()
{
    // git format strings are full of %(refname) and %00. Composing a log line with QString::arg()
    // would substitute into those and quietly corrupt whatever came after, so the line is built by
    // joining instead. This pins the shape that caught it.
    const QString what = Log::describeCommand(
        QStringLiteral("git"),
        {QStringLiteral("for-each-ref"),
         QStringLiteral("--format=%(refname)%00%(objectname)%00%(contents:subject)")});
    QVERIFY2(what.contains(QStringLiteral("%(refname)")), qPrintable(what));
    QVERIFY2(what.contains(QStringLiteral("%00")), qPrintable(what));

    const QString line = what + QStringLiteral(" -> exit ") + QString::number(128)
                       + QStringLiteral(" in ") + QString::number(7) + QStringLiteral(" ms");
    QVERIFY2(line.endsWith(QStringLiteral("-> exit 128 in 7 ms")), qPrintable(line));
}

void TestLog::writesWhatWasLogged()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(Log::start(dir.path()));
    Log::setLevel(QtDebugMsg);
    QCOMPARE(Log::folder(), dir.path());

    qCWarning(logGit).noquote() << QStringLiteral("push failed with token=supersecret");
    Log::stop();

    const QString written = logText(dir.path());
    QVERIFY2(written.contains(QStringLiteral("push failed")), qPrintable(written));
    QVERIFY2(written.contains(QStringLiteral("gitease.git")), qPrintable(written));
    QVERIFY2(written.contains(QStringLiteral("WARN")), qPrintable(written));
    // Everything on its way to the file is redacted, not only what a caller remembered to redact.
    QVERIFY2(!written.contains(QStringLiteral("supersecret")), qPrintable(written));
}

void TestLog::quietLevelsAreLeftOut()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(Log::start(dir.path()));
    Log::setLevel(QtWarningMsg);

    qCDebug(logGit).noquote() << QStringLiteral("a chatty line");
    qCWarning(logGit).noquote() << QStringLiteral("a line that matters");
    Log::stop();

    const QString written = logText(dir.path());
    QVERIFY2(!written.contains(QStringLiteral("a chatty line")), qPrintable(written));
    QVERIFY2(written.contains(QStringLiteral("a line that matters")), qPrintable(written));
}

void TestLog::keepsOlderRuns()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    QVERIFY(Log::start(dir.path()));
    qCWarning(logGit).noquote() << QStringLiteral("the first run");
    Log::stop();

    QVERIFY(Log::start(dir.path()));
    qCWarning(logGit).noquote() << QStringLiteral("the second run");
    Log::stop();

    // The run that just finished is the live file; the one before it is kept beside it, because
    // "it broke, then I restarted" is exactly when the older file is the one worth reading.
    QVERIFY2(logText(dir.path()).contains(QStringLiteral("the second run")), "newest run");
    QFile older(QDir(dir.path()).filePath(QStringLiteral("gitease-1.log")));
    QVERIFY2(older.open(QIODevice::ReadOnly), "the previous run should be kept");
    QVERIFY(QString::fromUtf8(older.readAll()).contains(QStringLiteral("the first run")));
}

void TestLog::readsALevelByName()
{
    QtMsgType level = QtInfoMsg;
    QVERIFY(Log::levelFromName(QStringLiteral("debug"), &level));
    QCOMPARE(level, QtDebugMsg);
    QVERIFY(Log::levelFromName(QStringLiteral("  WARNING "), &level));
    QCOMPARE(level, QtWarningMsg);
    QVERIFY(!Log::levelFromName(QStringLiteral("loud"), &level));
    QCOMPARE(level, QtWarningMsg); // an unknown name leaves the level alone
}

void TestLog::survivesAFolderItCannotWrite()
{
    // GitEase must still start when the log cannot: a missing log is not a reason to refuse to run.
    // A folder under an ordinary file can be made on no system ("Z:/..." is just relative on Unix).
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QFile blocker(dir.filePath(QStringLiteral("a file")));
    QVERIFY(blocker.open(QIODevice::WriteOnly));
    blocker.close();
    QVERIFY(!Log::start(blocker.fileName() + QStringLiteral("/gitease")));
    QVERIFY(Log::currentFile().isEmpty());
    qCWarning(logGit).noquote() << QStringLiteral("this should simply go nowhere");
}

QTEST_MAIN(TestLog)
#include "tst_log.moc"
