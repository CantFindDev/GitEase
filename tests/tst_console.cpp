#include "core/console/AnsiText.h"
#include "core/console/CommandSafety.h"
#include "core/local/ConsoleHistory.h"
#include "core/service/GitService.h"
#include "core/service/RepositoryState.h"
#include "platform/IPlatform.h"
#include "support/OperationTracker.h"
#include "support/TempRepo.h"

#include <QTemporaryDir>
#include <QTest>

#include <algorithm>
#include <memory>

using namespace gitease;
using namespace gitease::core;
using gitease::test::TempRepo;
using gitease::test::track;
using Risk = CommandSafety::Risk;

Q_DECLARE_METATYPE(gitease::core::CommandSafety::Risk)

class TestConsole : public QObject {
    Q_OBJECT
private slots:
    void splitting()
    {
        QCOMPARE(*CommandSafety::splitCommandLine(QStringLiteral("git log --oneline -3")),
                 (QStringList{QStringLiteral("log"), QStringLiteral("--oneline"), QStringLiteral("-3")}));
        QCOMPARE(*CommandSafety::splitCommandLine(QStringLiteral("  commit -m \"Yeni kapak, final\"  ")),
                 (QStringList{QStringLiteral("commit"), QStringLiteral("-m"), QStringLiteral("Yeni kapak, final")}));
        QCOMPARE(*CommandSafety::splitCommandLine(QStringLiteral("show 'art/my cover.psd' \"say \\\"hi\\\"\"")),
                 (QStringList{QStringLiteral("show"), QStringLiteral("art/my cover.psd"), QStringLiteral("say \"hi\"")}));
        QCOMPARE(*CommandSafety::splitCommandLine(QStringLiteral("log \"\"")), (QStringList{QStringLiteral("log"), QString()}));
        QString error;
        QVERIFY(!CommandSafety::splitCommandLine(QStringLiteral("commit -m \"oops"), &error));
        QVERIFY(!error.isEmpty());
        QVERIFY(CommandSafety::splitCommandLine(QStringLiteral("git"))->isEmpty());
    }

    void readsGitsColours()
    {
        const QString esc(QChar(0x1b));
        const QList<AnsiSpan> spans = parseAnsi(esc + QStringLiteral("[33mcommit abc") + esc + QStringLiteral("[m\n")
                                                + esc + QStringLiteral("[1;31m-old") + esc + QStringLiteral("[0m")
                                                + esc + QStringLiteral("[K plain ") + esc + QStringLiteral("[92m+new"));
        QCOMPARE(spans.size(), 5);
        QCOMPARE(spans.at(0), (AnsiSpan{QStringLiteral("commit abc"), 3, false}));
        QCOMPARE(spans.at(1), (AnsiSpan{QStringLiteral("\n"), -1, false}));
        QCOMPARE(spans.at(2), (AnsiSpan{QStringLiteral("-old"), 1, true}));
        QCOMPARE(spans.at(3), (AnsiSpan{QStringLiteral(" plain "), -1, false}));
        QCOMPARE(spans.at(4), (AnsiSpan{QStringLiteral("+new"), 2, false}));
        QCOMPARE(parseAnsi(QStringLiteral("no colour")), (QList<AnsiSpan>{{QStringLiteral("no colour"), -1, false}}));
    }

    void keepsTheNewestCommandLines()
    {
        QTemporaryDir dir;
        QStringList lines;
        for (int i = 0; i < ConsoleHistory::kKept + 5; ++i)
            lines.append(QStringLiteral("log -%1").arg(i));
        QVERIFY(ConsoleHistory::write(dir.path(), lines));
        const QStringList read = ConsoleHistory::read(dir.path());
        QCOMPARE(read.size(), ConsoleHistory::kKept);
        QCOMPARE(read.constLast(), lines.constLast());
        QCOMPARE(read.constFirst(), QStringLiteral("log -5"));
    }

    void joiningReadsBackTheSame()
    {
        const QStringList arguments{QStringLiteral("commit"), QStringLiteral("-m"), QStringLiteral("Yeni kapak, \"final\""),
                                    QStringLiteral("--"), QStringLiteral("art/my cover.psd"), QStringLiteral("it's"), QString()};
        const QString line = CommandSafety::joinCommandLine(arguments);
        QCOMPARE(line, QStringLiteral("commit -m \"Yeni kapak, \\\"final\\\"\" -- \"art/my cover.psd\" \"it's\" \"\""));
        QCOMPARE(*CommandSafety::splitCommandLine(line), arguments);
    }

    void echoesOnlyCommandsThatChangeTheProject()
    {
        const auto platform = platform::createPlatform();
        TempRepo repo(QStringLiteral("yankı"));
        repo.writeFile(QStringLiteral("story.txt"), "one\n");
        repo.commitAll(QStringLiteral("First"));
        repo.writeFile(QStringLiteral("cache.tmp"), "x");
        GitService service(GitExecutable{TempRepo::gitPath(), platform.get()});
        QList<QStringList> echoed;
        QStringList actions;
        connect(&service, &IGitBackend::commandRunning, this, [&](const QString &action, const GitCommand &command) {
            actions.append(action);
            echoed.append(command.arguments);
        });
        const auto opened = track(service.openRepository(repo.root()));
        QTRY_VERIFY_WITH_TIMEOUT(opened->finished, 30000);
        echoed.clear();
        actions.clear();

        const auto ignored = track(service.ignorePath(QStringLiteral("*.tmp"), false));
        QTRY_VERIFY_WITH_TIMEOUT(ignored->finished, 30000);
        QVERIFY(ignored->succeeded());
        QVERIFY(!echoed.isEmpty());
        QVERIFY(std::any_of(echoed.cbegin(), echoed.cend(), [](const QStringList &arguments) {
            return arguments.value(0) == QLatin1StringView("commit");
        }));
        QVERIFY(std::none_of(echoed.cbegin(), echoed.cend(), [](const QStringList &arguments) {
            return arguments.value(0) == QLatin1StringView("status") || arguments.value(0) == QLatin1StringView("ls-files");
        }));
        QVERIFY(std::all_of(actions.cbegin(), actions.cend(), [&](const QString &action) { return action == actions.constFirst(); }));
    }

    void risks_data()
    {
        QTest::addColumn<QString>("line");
        QTest::addColumn<Risk>("risk");
        QTest::newRow("status") << QStringLiteral("status") << Risk::ReadOnly;
        QTest::newRow("log patch") << QStringLiteral("log -p -2") << Risk::ReadOnly;
        QTest::newRow("branch list") << QStringLiteral("branch -a") << Risk::ReadOnly;
        QTest::newRow("config get") << QStringLiteral("config user.name") << Risk::ReadOnly;
        QTest::newRow("stash show patch") << QStringLiteral("stash show -p") << Risk::ReadOnly;
        QTest::newRow("config set") << QStringLiteral("config user.name Ada") << Risk::Changes;
        QTest::newRow("commit") << QStringLiteral("commit -m hello") << Risk::Changes;
        QTest::newRow("plain push") << QStringLiteral("push origin main") << Risk::Changes;
        QTest::newRow("branch create") << QStringLiteral("branch ideas") << Risk::Changes;
        QTest::newRow("unknown") << QStringLiteral("merge ideas") << Risk::Changes;
        QTest::newRow("reset hard") << QStringLiteral("reset --hard HEAD~1") << Risk::Dangerous;
        QTest::newRow("force push") << QStringLiteral("push --force-with-lease") << Risk::Dangerous;
        QTest::newRow("force push short") << QStringLiteral("push -uf origin main") << Risk::Dangerous;
        QTest::newRow("plus refspec") << QStringLiteral("push origin +main") << Risk::Dangerous;
        QTest::newRow("delete remote branch") << QStringLiteral("push origin :old") << Risk::Dangerous;
        QTest::newRow("clean") << QStringLiteral("clean -fd") << Risk::Dangerous;
        QTest::newRow("branch -D") << QStringLiteral("branch -D ideas") << Risk::Dangerous;
        QTest::newRow("checkout dot") << QStringLiteral("checkout .") << Risk::Dangerous;
        QTest::newRow("restore") << QStringLiteral("restore story.txt") << Risk::Dangerous;
        QTest::newRow("restore staged") << QStringLiteral("restore --staged story.txt") << Risk::Changes;
        QTest::newRow("amend") << QStringLiteral("commit --amend") << Risk::Dangerous;
        QTest::newRow("rebase") << QStringLiteral("rebase main") << Risk::Dangerous;
        QTest::newRow("stash drop") << QStringLiteral("stash drop") << Risk::Dangerous;
        QTest::newRow("interactive rebase") << QStringLiteral("rebase -i HEAD~3") << Risk::Blocked;
        QTest::newRow("add patch") << QStringLiteral("add -p") << Risk::Blocked;
        QTest::newRow("gui") << QStringLiteral("gui") << Risk::Blocked;
        QTest::newRow("other folder") << QStringLiteral("-C /elsewhere status") << Risk::Blocked;
        QTest::newRow("grep opens a program") << QStringLiteral("grep -O./tool word") << Risk::Dangerous;
        QTest::newRow("grep opens a program, combined") << QStringLiteral("grep -nO./tool word") << Risk::Dangerous;
        QTest::newRow("grep plain") << QStringLiteral("grep -n word") << Risk::ReadOnly;
        QTest::newRow("ls-remote runs a program") << QStringLiteral("ls-remote --upload-pack=./tool .") << Risk::Dangerous;
        QTest::newRow("fetch runs a program, shortened") << QStringLiteral("fetch --upload ./tool .") << Risk::Dangerous;
        QTest::newRow("submodule foreach") << QStringLiteral("submodule foreach ./tool") << Risk::Dangerous;
        QTest::newRow("bisect run") << QStringLiteral("bisect run ./tool") << Risk::Dangerous;
        QTest::newRow("config alias") << QStringLiteral("config alias.x !./tool") << Risk::Dangerous;
        QTest::newRow("config filter") << QStringLiteral("config --add filter.x.clean ./tool") << Risk::Dangerous;
        QTest::newRow("config read program") << QStringLiteral("config --get core.editor") << Risk::ReadOnly;
        QTest::newRow("log into a file") << QStringLiteral("log --output=story.txt") << Risk::Changes;
        QTest::newRow("log one line") << QStringLiteral("log --oneline") << Risk::ReadOnly;
        QTest::newRow("other settings") << QStringLiteral("--config-env=core.pager=X status") << Risk::Blocked;
        QTest::newRow("other project") << QStringLiteral("--git-dir=x/.git status") << Risk::Blocked;
        QTest::newRow("no pager") << QStringLiteral("--no-pager log") << Risk::ReadOnly;
        QTest::newRow("nothing") << QString() << Risk::Blocked;
    }

    void risks()
    {
        QFETCH(QString, line);
        QFETCH(Risk, risk);
        const CommandSafety::Assessment assessment = CommandSafety::assess(*CommandSafety::splitCommandLine(line));
        QCOMPARE(assessment.risk, risk);
        if (risk != Risk::ReadOnly)
            QVERIFY(!assessment.explanation.isEmpty());
        if (risk == Risk::Dangerous)
            QVERIFY(!assessment.confirmWord.isEmpty());
    }

    void consoleRunsInTheProjectAndBacksUpFirst()
    {
        QTemporaryDir configDir;
        qputenv("GIT_CONFIG_GLOBAL", configDir.filePath(QStringLiteral("gitconfig")).toUtf8());
        qputenv("GIT_CONFIG_NOSYSTEM", "1");
        const auto platform = platform::createPlatform();
        TempRepo repo(QStringLiteral("konsol"));
        repo.writeFile(QStringLiteral("story.txt"), "one\n");
        repo.commitAll(QStringLiteral("First"));
        repo.writeFile(QStringLiteral("story.txt"), "one\ntwo\n");
        GitService service(GitExecutable{TempRepo::gitPath(), platform.get()});
        const auto opened = track(service.openRepository(repo.root()));
        QTRY_VERIFY_WITH_TIMEOUT(opened->finished, 30000);

        GitResult answer;
        const auto look = track(service.runConsoleCommand({QStringLiteral("log"), QStringLiteral("--format=%s")}, true,
                                                          [&](const GitResult &result) { answer = result; }));
        QTRY_VERIFY_WITH_TIMEOUT(look->finished, 30000);
        QVERIFY(look->succeeded());
        QCOMPARE(answer.standardOutput.trimmed(), QByteArray("First"));
        QVERIFY(repo.git({QStringLiteral("for-each-ref"), QStringLiteral("refs/gitease/")}).isEmpty()); // no backup for looking

        QString backup;
        const auto change = track(service.runConsoleCommand({QStringLiteral("checkout"), QStringLiteral("--"), QStringLiteral("story.txt")},
                                                            false, [&](const GitResult &result) { answer = result; },
                                                            [&](const QString &ref) { backup = ref; }));
        QTRY_VERIFY_WITH_TIMEOUT(change->finished, 30000);
        QVERIFY(change->succeeded());
        QVERIFY(answer.succeeded());
        QCOMPARE(repo.readFile(QStringLiteral("story.txt")), QByteArray("one\n"));
        QVERIFY(backup.startsWith(QLatin1StringView("refs/gitease/backup/")));
        QVERIFY(!repo.git({QStringLiteral("for-each-ref"), QStringLiteral("refs/gitease/before-console/")}).isEmpty());
        QCOMPARE(repo.git({QStringLiteral("show"), backup + QStringLiteral(":story.txt")}), QByteArray("one\ntwo\n"));

        const auto failing = track(service.runConsoleCommand({QStringLiteral("show"), QStringLiteral("no-such-thing")}, true,
                                                             [&](const GitResult &result) { answer = result; }));
        QTRY_VERIFY_WITH_TIMEOUT(failing->finished, 30000);
        QVERIFY(failing->succeeded()); // git's error is shown, not raised
        QVERIFY(!answer.succeeded());
    }
};

QTEST_GUILESS_MAIN(TestConsole)
#include "tst_console.moc"
