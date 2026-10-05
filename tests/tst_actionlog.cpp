#include "core/local/ActionLog.h"
#include "core/service/GitOperation.h"
#include "core/service/GitService.h"
#include "core/service/RepositoryState.h"
#include "platform/IPlatform.h"
#include "support/OperationTracker.h"
#include "support/TempRepo.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

#include <memory>

using namespace gitease;
using namespace gitease::core;
using gitease::test::TempRepo;
using gitease::test::track;

namespace {

/// A record with `what` at `secondsAgo` before now.
ActionRecord record(const QString &what, int secondsAgo = 0)
{
    ActionRecord made;
    made.when = QDateTime::currentDateTime().addSecs(-secondsAgo);
    made.when = made.when.addMSecs(-made.when.time().msec());
    made.what = what;
    return made;
}

} // namespace

class TestActionLog : public QObject {
    Q_OBJECT
private slots:
    void initTestCase()
    {
        QVERIFY2(!TempRepo::gitPath().isEmpty(), "git must be installed to run these tests");
        m_platform = platform::createPlatform();
    }

    void init() { m_service = std::make_unique<GitService>(GitExecutable{TempRepo::gitPath(), m_platform.get()}); }
    void cleanup() { m_service.reset(); }

    void readsBackWhatWasWrittenNewestFirst()
    {
        QTemporaryDir dir;
        const QString folder = dir.filePath(QStringLiteral("gitease"));
        ActionRecord first = record(QStringLiteral("Saving a snapshot"), 60);
        first.version = QStringLiteral("main");
        first.before = QStringLiteral("aaa");
        first.after = QStringLiteral("bbb");
        ActionRecord second = record(QStringLiteral("Syncing"));
        second.succeeded = false;
        second.errorCode = QStringLiteral("GE-408");
        second.backups = {QStringLiteral("refs/gitease/backup/1-sync")};
        QVERIFY(ActionLog::append(folder, first));
        QVERIFY(ActionLog::append(folder, second));

        const QList<ActionRecord> read = ActionLog::read(folder);
        QCOMPARE(read.size(), 2);
        QCOMPARE(read.at(0), second);
        QCOMPARE(read.at(1), first);
        QCOMPARE(ActionLog::read(folder, 1).size(), 1);
    }

    void skipsLinesItCannotRead()
    {
        QTemporaryDir dir;
        QVERIFY(ActionLog::append(dir.path(), record(QStringLiteral("One"))));
        QFile file(QDir(dir.path()).filePath(QStringLiteral("actions.jsonl")));
        QVERIFY(file.open(QIODevice::Append));
        file.write("not json\n{\"what\":\"no time\"}\n");
        file.close();
        QVERIFY(ActionLog::append(dir.path(), record(QStringLiteral("Two"))));
        const QList<ActionRecord> read = ActionLog::read(dir.path());
        QCOMPARE(read.size(), 2);
        QCOMPARE(read.at(0).what, QStringLiteral("Two"));
    }

    void keepsOnlyTheNewestOnceTheFileGrows()
    {
        QTemporaryDir dir;
        ActionRecord big = record(QStringLiteral("x"));
        big.what = QString(400, QLatin1Char('x'));
        for (int i = 0; i < ActionLog::kKept + 400; ++i) {
            big.version = QString::number(i);
            QVERIFY(ActionLog::append(dir.path(), big));
        }
        const QList<ActionRecord> read = ActionLog::read(dir.path());
        QVERIFY(read.size() <= ActionLog::kKept + 400);
        QVERIFY(read.size() >= ActionLog::kKept);
        QCOMPARE(read.constFirst().version, QString::number(ActionLog::kKept + 399));
        QVERIFY(QFileInfo(QDir(dir.path()).filePath(QStringLiteral("actions.jsonl"))).size() < 1024 * 1024);
    }

    void recordsWhatChangedTheProjectAndNothingElse()
    {
        TempRepo repo(QStringLiteral("günlük"));
        QVERIFY(repo.isValid());
        repo.writeFile(QStringLiteral("notes.txt"), "hello\n");
        repo.commitAll(QStringLiteral("First"));
        repo.writeFile(QStringLiteral("cache.tmp"), "x");
        open(repo.root());
        const QString before = QString::fromUtf8(repo.git({QStringLiteral("rev-parse"), QStringLiteral("HEAD")})).trimmed();

        run(m_service->refreshStatus());
        QVERIFY(ActionLog::read(m_service->state()->localFolder()).isEmpty());

        run(m_service->ignorePath(QStringLiteral("*.tmp"), false));
        const QList<ActionRecord> read = ActionLog::read(m_service->state()->localFolder());
        QCOMPARE(read.size(), 1);
        QVERIFY(read.constFirst().succeeded);
        QCOMPARE(read.constFirst().before, before);
        QCOMPARE(read.constFirst().after, QString::fromUtf8(repo.git({QStringLiteral("rev-parse"), QStringLiteral("HEAD")})).trimmed());
        QVERIFY(!read.constFirst().version.isEmpty());
        QVERIFY(!repo.exists(QStringLiteral("actions.jsonl")));
    }

private:
    void open(const QString &root)
    {
        const auto outcome = track(m_service->openRepository(root));
        [&] { QTRY_VERIFY_WITH_TIMEOUT(outcome->finished, 30000); }();
        if (outcome->state != GitOperation::State::Succeeded)
            QTest::qFail(qPrintable(outcome->error.details), __FILE__, __LINE__);
    }

    void run(GitOperation *operation)
    {
        const auto outcome = track(operation);
        [&] { QTRY_VERIFY_WITH_TIMEOUT(outcome->finished, 60000); }();
        if (outcome->state != GitOperation::State::Succeeded) {
            QTest::qFail(qPrintable(outcome->error.title() + QStringLiteral(" / ") + outcome->error.details),
                         __FILE__, __LINE__);
        }
    }

    std::unique_ptr<platform::IPlatform> m_platform;
    std::unique_ptr<GitService> m_service;
};

QTEST_GUILESS_MAIN(TestActionLog)
#include "tst_actionlog.moc"
