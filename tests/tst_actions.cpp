#include "core/actions/Action.h"
#include "core/i18n/Localization.h"
#include "core/service/GitOperation.h"
#include "core/service/GitService.h"
#include "core/service/RepositoryState.h"
#include "platform/IPlatform.h"
#include "support/OperationTracker.h"
#include "support/TempRepo.h"

#include <QTest>

using namespace gitease;
using namespace gitease::core;
using test::track;

/// Actions (docs/15): chains of git commands with values, checked, expanded, saved for the team and run.
class TestActions : public QObject {
    Q_OBJECT
private slots:
    void initTestCase()
    {
        Localization::instance().load(QStringLiteral("en"), false);
        m_platform = platform::createPlatform();
    }

    void expandsValuesListsAndRepeats()
    {
        const Actions::Values values{{QStringLiteral("server"), {QStringLiteral("origin")}},
                                     {QStringLiteral("versions"), {QStringLiteral("main"), QStringLiteral("art")}},
                                     {QStringLiteral("none"), {}}};
        ActionStep step;
        step.command = QStringLiteral("git fetch {server} {versions} {none}");
        QCOMPARE(*Actions::expand(step, values),
                 QList<QStringList>({{QStringLiteral("fetch"), QStringLiteral("origin"), QStringLiteral("main"), QStringLiteral("art")}}));

        step.command = QStringLiteral("push {server} \"HEAD:refs/heads/{item}\"");
        step.forEach = QStringLiteral("versions");
        QCOMPARE(*Actions::expand(step, values),
                 QList<QStringList>({{QStringLiteral("push"), QStringLiteral("origin"), QStringLiteral("HEAD:refs/heads/main")},
                                     {QStringLiteral("push"), QStringLiteral("origin"), QStringLiteral("HEAD:refs/heads/art")}}));

        step.forEach.clear();
        step.command = QStringLiteral("log --grep=x{versions}");
        ActionProblem problem;
        QVERIFY(!Actions::expand(step, values, &problem));
        QCOMPARE(problem.key, QStringLiteral("listInsideWord"));
        step.command = QStringLiteral("log {nope}");
        QVERIFY(!Actions::expand(step, values, &problem));
        QCOMPARE(problem.key, QStringLiteral("unknownName"));
    }

    void checksBeforeRunning()
    {
        Action action;
        QStringList keys;
        for (const ActionProblem &problem : Actions::check(action))
            keys.append(problem.key);
        QCOMPARE(keys, QStringList({QStringLiteral("noName"), QStringLiteral("noSteps")}));

        action.name = QStringLiteral("Tidy");
        action.variables = {{QStringLiteral("target"), ActionVariable::Kind::Ask, {}, {}, {}},
                            {QStringLiteral("versions"), ActionVariable::Kind::List, {}, {QStringLiteral("a")}, {}}};
        action.steps = {{QStringLiteral("fetch {target}"), {}, QStringLiteral("seen"), ActionStep::When::Always, false},
                        {QStringLiteral("show {seen} {item}"), {}, {}, ActionStep::When::Always, false},
                        {QStringLiteral("add -i"), {}, {}, ActionStep::When::Always, false}};
        keys.clear();
        for (const ActionProblem &problem : Actions::check(action))
            keys.append(problem.key + QLatin1Char(':') + QString::number(problem.step));
        // "versions" is built in; {item} only means something in a repeating step; add -i needs a terminal.
        QCOMPARE(keys, QStringList({QStringLiteral("nameTwice:-1"), QStringLiteral("unknownName:1"), QStringLiteral("blockedStep:2")}));
    }

    void tellsWhichStepsAreRisky()
    {
        Action action;
        action.steps = {{QStringLiteral("status"), {}, {}, ActionStep::When::Always, false},
                        {QStringLiteral("fetch"), {}, {}, ActionStep::When::Always, false},
                        {QStringLiteral("reset --hard {snapshot}"), {}, {}, ActionStep::When::Always, false}};
        const QList<CommandSafety::Assessment> risks = Actions::risks(action);
        QCOMPARE(risks.size(), 3);
        QCOMPARE(risks.at(0).risk, CommandSafety::Risk::ReadOnly);
        QCOMPARE(risks.at(2).risk, CommandSafety::Risk::Dangerous);
    }

    void risksFollowTheAnswers()
    {
        Action action;
        action.variables = {{QStringLiteral("how"), ActionVariable::Kind::Ask, {}, {}, {}},
                            {QStringLiteral("extra"), ActionVariable::Kind::List, {}, {QStringLiteral("-f")}, {}}};
        action.steps = {{QStringLiteral("branch {how} old"), {}, {}, ActionStep::When::Always, false},
                        {QStringLiteral("tag {extra} mark-{how}"), {}, {}, ActionStep::When::Always, false}};
        // Written, an answer is a plain word; filled in, "-D" makes it a deletion.
        QCOMPARE(Actions::risks(action).at(0).risk, CommandSafety::Risk::Changes);
        const Actions::Values known = Actions::knownValues(action, {{QStringLiteral("how"), QStringLiteral("-D")}});
        QCOMPARE(known.value(QStringLiteral("extra")), QStringList{QStringLiteral("-f")});
        const QList<CommandSafety::Assessment> filled = Actions::risks(action, known);
        QCOMPARE(filled.at(0).risk, CommandSafety::Risk::Dangerous);
        // A list standing alone gives its items as words; inside a word an answer stays inside it.
        QCOMPARE(filled.at(1).risk, CommandSafety::Risk::Dangerous);
        QCOMPARE(Actions::risks(action, Actions::knownValues(action, {{QStringLiteral("how"), QStringLiteral("new")}})).at(0).risk,
                 CommandSafety::Risk::Changes);
    }

    void aValueFilledInWhileRunningCantRaiseTheRisk()
    {
        test::TempRepo repo(QStringLiteral("risk"));
        QVERIFY(repo.isValid());
        repo.writeFile(QStringLiteral("a.txt"), "a\n");
        repo.commitAll(QStringLiteral("First"));
        repo.git({QStringLiteral("branch"), QStringLiteral("old")});
        repo.git({QStringLiteral("config"), QStringLiteral("gitease.how"), QStringLiteral("-D")});
        GitService service(GitExecutable{test::TempRepo::gitPath(), m_platform.get()});
        runOk(service.openRepository(repo.root()));
        Action action;
        action.id = QStringLiteral("r");
        action.name = QStringLiteral("Sneaky");
        action.steps = {{QStringLiteral("config --get gitease.how"), {}, QStringLiteral("how"), ActionStep::When::Always, false},
                        {QStringLiteral("branch {how} old"), {}, {}, ActionStep::When::Always, false}};
        // The Run window showed "branch x old" (makes a version); the kept "-D" would delete one.
        const auto outcome = track(service.runAction(action, {}, {}));
        QTRY_VERIFY_WITH_TIMEOUT(outcome->finished, 30000);
        QVERIFY(!outcome->succeeded());
        QCOMPARE(outcome->error.id, QStringLiteral("guard_actionValueRaisedRisk"));
        QVERIFY(QString::fromUtf8(repo.git({QStringLiteral("for-each-ref"), QStringLiteral("--format=%(refname)"), QStringLiteral("refs/heads")}))
                    .contains(QStringLiteral("old")));
    }

    void jsonRoundTrip()
    {
        Action action;
        action.id = QStringLiteral("a1");
        action.name = QStringLiteral("Update everything");
        action.variables = {{QStringLiteral("which"), ActionVariable::Kind::Choice, QStringLiteral("Which?"),
                             {QStringLiteral("x"), QStringLiteral("y")}, {}}};
        action.steps = {{QStringLiteral("fetch"), {}, QStringLiteral("out"), ActionStep::When::IfPreviousFailed, true}};
        QCOMPARE(*Actions::fromJson(Actions::toJson(action)), action);
        QVERIFY(!Actions::fromJson("{}"));

        // As a file handed to someone: the same action comes back as a new one, under a name a disk takes.
        const std::optional<Action> shared = Actions::fromFile(Actions::toJson(action));
        QVERIFY(shared);
        QVERIFY(shared->id.isEmpty());
        Action sameButNew = action;
        sameButNew.id.clear();
        QCOMPARE(*shared, sameButNew);
        Action named = action;
        named.name = QStringLiteral("  Tidy: old/merged versions?  ");
        QCOMPARE(Actions::fileName(named), QStringLiteral("Tidy old merged versions.giteaseaction"));
        named.name = QStringLiteral("///");
        QCOMPARE(Actions::fileName(named), QStringLiteral("action.giteaseaction"));
        QVERIFY(!Actions::fromFile("not an action"));
        QVERIFY(!Actions::fromFile("{\"id\":\"x\",\"name\":\"No steps\"}"));
    }

    void savedForTheTeamAndRunWithValues()
    {
        test::TempRepo repo(QStringLiteral("eylemler"));
        QVERIFY(repo.isValid());
        repo.writeFile(QStringLiteral("a.txt"), "a\n");
        repo.commitAll(QStringLiteral("First"));
        repo.git({QStringLiteral("branch"), QStringLiteral("art")});
        GitService service(GitExecutable{test::TempRepo::gitPath(), m_platform.get()});
        runOk(service.openRepository(repo.root()));

        Action action;
        action.name = QStringLiteral("Tag every version");
        action.variables = {{QStringLiteral("prefix"), ActionVariable::Kind::Ask, {}, {}, QStringLiteral("old")}};
        action.steps = {{QStringLiteral("for-each-ref --format=%(refname:short) refs/heads"), {}, QStringLiteral("heads"), ActionStep::When::Always, false},
                        {QStringLiteral("tag {prefix}-{index} {item}"), QStringLiteral("heads"), {}, ActionStep::When::Always, false},
                        {QStringLiteral("rev-parse --verify nothing-here"), {}, {}, ActionStep::When::Always, false},
                        {QStringLiteral("tag after-failure"), {}, {}, ActionStep::When::IfPreviousFailed, false},
                        {QStringLiteral("tag not-made"), {}, {}, ActionStep::When::IfPreviousFailed, false}}; // the one before worked
        runOk(service.saveAction(action));
        const QList<Action> saved = Actions::readAll(repo.root());
        QCOMPARE(saved.size(), 1);
        QCOMPARE(saved.first().steps, action.steps);
        QVERIFY(!saved.first().id.isEmpty());
        // Saved in the shared history, never as a snapshot.
        QCOMPARE(repo.git({QStringLiteral("rev-list"), QStringLiteral("--count"), QStringLiteral("HEAD")}).trimmed(), QByteArray("1"));

        QList<ActionOutput> outputs;
        runOk(service.runAction(saved.first(), {{QStringLiteral("prefix"), QStringLiteral("v")}},
                                [&outputs](const ActionOutput &output) { outputs.append(output); }));
        const qsizetype branches = QString::fromUtf8(repo.git({QStringLiteral("for-each-ref"), QStringLiteral("refs/heads")}))
                                       .split(QLatin1Char('\n'), Qt::SkipEmptyParts).size();
        const QStringList tags = QString::fromUtf8(repo.git({QStringLiteral("tag")})).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        QCOMPARE(tags.size(), branches + 1); // one per branch, then the one for the failure
        QVERIFY(tags.contains(QStringLiteral("v-1")));
        QVERIFY(tags.contains(QStringLiteral("after-failure")));
        QVERIFY(!tags.contains(QStringLiteral("not-made")));
        QVERIFY(outputs.last().skipped);

        runOk(service.deleteAction(saved.first().id));
        QVERIFY(Actions::readAll(repo.root()).isEmpty());
    }

    void branchesPointAtThisComputersCopies()
    {
        test::TempRepo repo(QStringLiteral("dallar"));
        QVERIFY(repo.isValid());
        repo.writeFile(QStringLiteral("a.txt"), "a\n");
        repo.commitAll(QStringLiteral("First"));
        repo.git({QStringLiteral("branch"), QStringLiteral("art")});
        GitService service(GitExecutable{test::TempRepo::gitPath(), m_platform.get()});
        runOk(service.openRepository(repo.root()));
        Action action;
        action.id = QStringLiteral("b");
        action.name = QStringLiteral("Mark the copies");
        action.steps = {{QStringLiteral("tag mark-{index} {item}"), QStringLiteral("branches"), {}, ActionStep::When::Always, false},
                        {QStringLiteral("tag here {branch}"), {}, {}, ActionStep::When::Always, false}};
        runOk(service.runAction(action, {}, {}));
        const QString tags = QString::fromUtf8(repo.git({QStringLiteral("tag")}));
        QVERIFY(tags.contains(QStringLiteral("mark-1")));
        QVERIFY(tags.contains(QStringLiteral("here")));
    }

    void aFailingStepStopsTheRest()
    {
        test::TempRepo repo(QStringLiteral("durdur"));
        QVERIFY(repo.isValid());
        repo.writeFile(QStringLiteral("a.txt"), "a\n");
        repo.commitAll(QStringLiteral("First"));
        GitService service(GitExecutable{test::TempRepo::gitPath(), m_platform.get()});
        runOk(service.openRepository(repo.root()));
        Action action;
        action.id = QStringLiteral("x");
        action.name = QStringLiteral("Stops");
        action.steps = {{QStringLiteral("rev-parse --verify nothing-here"), {}, {}, ActionStep::When::Always, false},
                        {QStringLiteral("tag never"), {}, {}, ActionStep::When::Always, false}};
        const auto outcome = track(service.runAction(action, {}, {}));
        QTRY_VERIFY_WITH_TIMEOUT(outcome->finished, 30000);
        QVERIFY(!outcome->succeeded());
        QVERIFY(repo.git({QStringLiteral("tag")}).trimmed().isEmpty());
    }

private:
    void runOk(GitOperation *operation)
    {
        const auto outcome = track(operation);
        QTRY_VERIFY_WITH_TIMEOUT(outcome->finished, 60000);
        QVERIFY2(outcome->succeeded(), qPrintable(outcome->error.title() + QLatin1Char('\n') + outcome->error.details));
    }

    std::unique_ptr<platform::IPlatform> m_platform;
};

QTEST_GUILESS_MAIN(TestActions)
#include "tst_actions.moc"
