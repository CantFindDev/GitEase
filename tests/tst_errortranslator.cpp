#include "core/errors/ErrorCatalog.h"
#include "core/errors/GitErrorTranslator.h"
#include "core/i18n/Localization.h"

#include <QSet>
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
    void initTestCase()
    {
        // The sentences live in resources/i18n and the rules in resources/hosts, so both have to
        // be read before anything here can check what an error actually says.
        QVERIFY2(Localization::instance().load(QStringLiteral("en")), "resources/i18n/en.json not found");
        QVERIFY2(ErrorCatalog::load(), "resources/hosts/rules.json not found");
    }

    void filesInTheWayAreNamed()
    {
        const GitResult result = failure("error: Your local changes to the following files would be overwritten by checkout:\n"
                                         "\t.claude/settings.local.json\n\tArt/kapak çizimi.psd\n"
                                         "Please commit your changes or stash them before you switch branches.\nAborting");
        const UserFacingError error = GitErrorTranslator::translate(GitCommand{{QStringLiteral("switch"), QStringLiteral("art")}}, result);
        QCOMPARE(error.code, QStringLiteral("GE-203"));
        QCOMPARE(error.params.value(QStringLiteral("files")).toString(), QStringLiteral(".claude/settings.local.json, Art/kapak çizimi.psd"));

        // Right after putting the work aside, those files were changed by another program.
        const UserFacingError meanwhile = GitErrorTranslator::changedMeanwhile(error);
        QCOMPARE(meanwhile.code, QStringLiteral("GE-206"));
        QVERIFY(meanwhile.message().contains(QStringLiteral(".claude/settings.local.json")));
        QCOMPARE(meanwhile.details, error.details);
    }

    void untrackedFilesInTheWayAreNotUnsavedChanges()
    {
        const GitResult result = failure("error: The following untracked working tree files would be overwritten by checkout:\n"
                                         "\tAssets/new.png\nPlease move or remove them before you switch branches.\nAborting");
        const UserFacingError error = GitErrorTranslator::translate(GitCommand{{QStringLiteral("switch"), QStringLiteral("art")}}, result);
        QCOMPARE(error.code, QStringLiteral("GE-204"));
        QCOMPARE(error.params.value(QStringLiteral("files")).toString(), QStringLiteral("Assets/new.png"));
        QCOMPARE(GitErrorTranslator::changedMeanwhile(error).code, QStringLiteral("GE-204"));
    }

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
        QTest::newRow("offline while reserving")
            << QByteArray("Locking install.sh failed: Post \"https://github.com/a/b.git/info/lfs/locks\": dial tcp: lookup github.com: no such host")
            << Kind::NetworkUnavailable;
        QTest::newRow("unknown") << QByteArray("fatal: something brand new happened") << Kind::Unknown;
        QTest::newRow("someone uploaded first")
            << QByteArray("To https://github.com/a/b.git\n ! [rejected]        main -> main (fetch first)\nerror: failed to push some refs")
            << Kind::PushRejected;
        QTest::newRow("repository not found")
            << QByteArray("remote: Repository not found.\nfatal: repository 'https://github.com/a/b.git/' not found")
            << Kind::RemoteNotFound;
        QTest::newRow("no write access")
            << QByteArray("remote: Permission to a/b.git denied to someone.\nfatal: unable to access 'https://github.com/a/b.git/': The requested URL returned error: 403")
            << Kind::NoPermission;
        QTest::newRow("merge conflict")
            << QByteArray("Auto-merging story.txt\nCONFLICT (content): Merge conflict in story.txt\nAutomatic merge failed; fix conflicts and then commit the result.")
            << Kind::Conflicts;
        QTest::newRow("replay conflict")
            << QByteArray("error: could not apply 1a2b3c4... Sea view\nhint: Resolve all conflicts manually") << Kind::Conflicts;
        QTest::newRow("disk full") << QByteArray("error: unable to write file: No space left on device") << Kind::GitProblem;
        QTest::newRow("unsaved changes in the way")
            << QByteArray("error: Your local changes to the following files would be overwritten by checkout:\n\tstory.txt")
            << Kind::NotAllowed;
        QTest::newRow("gh001 large file")
            << QByteArray("remote: error: GH001: Large files detected. You may want to try Git Large File Storage") << Kind::GitProblem;
        QTest::newRow("ssl") << QByteArray("fatal: unable to access 'https://github.com/a/b.git/': SSL certificate problem: unable to get local issuer certificate")
                             << Kind::NetworkUnavailable;
    }

    void codesForCommonProblems_data()
    {
        QTest::addColumn<QByteArray>("output");
        QTest::addColumn<QString>("code");
        QTest::newRow("rejected") << QByteArray(" ! [rejected] main -> main (non-fast-forward)") << QStringLiteral("GE-408");
        QTest::newRow("lfs missing") << QByteArray("This repository is configured for Git LFS but 'git-lfs' was not found on your path.") << QStringLiteral("GE-412");
        QTest::newRow("corrupt") << QByteArray("error: object file .git/objects/12/3456 is empty\nfatal: loose object 123456 is corrupt") << QStringLiteral("GE-104");
        QTest::newRow("protected") << QByteArray("remote: error: GH006: Protected branch update failed for refs/heads/main.") << QStringLiteral("GE-409");
        QTest::newRow("unrelated") << QByteArray("fatal: refusing to merge unrelated histories") << QStringLiteral("GE-308");
        QTest::newRow("hung up") << QByteArray("error: RPC failed; curl 92 HTTP/2 stream 0 was not closed cleanly\nfatal: the remote end hung up unexpectedly") << QStringLiteral("GE-410");
        QTest::newRow("branch exists") << QByteArray("fatal: a branch named 'ideas' already exists") << QStringLiteral("GE-303");
        QTest::newRow("clone into full folder") << QByteArray("fatal: destination path 'story' already exists and is not an empty directory.") << QStringLiteral("GE-420");
        QTest::newRow("stash in the way") << QByteArray("notes.txt already exists, no checkout\nerror: could not restore untracked files from stash") << QStringLiteral("GE-313");
        QTest::newRow("give back unsaved") << QByteArray("Cannot unlock file with uncommitted changes") << QStringLiteral("GE-423");
        QTest::newRow("empty repo") << QByteArray("fatal: your current branch 'main' does not have any commits yet") << QStringLiteral("GE-312");
    }

    void codesForCommonProblems()
    {
        QFETCH(QByteArray, output);
        QFETCH(QString, code);
        const UserFacingError error = GitErrorTranslator::translate(GitCommand{{QStringLiteral("push")}},
                                                                    failure(output.constData()));
        QCOMPARE(error.code, code);
    }

    // ---- One error, many hosting services (docs/09) ----

    void aHostsOwnWordingFindsTheSharedError()
    {
        // GitHub's own way of saying it...
        const ErrorEntry *fromGitHub = ErrorCatalog::match(
            QStringLiteral("remote: error: GH001: Large files detected."));
        QVERIFY(fromGitHub);
        QCOMPARE(fromGitHub->id, QStringLiteral("err_fileTooBig"));

        // ...and the wording any service might use reach the same error.
        const ErrorEntry *generic = ErrorCatalog::match(QStringLiteral("remote: file size limit"));
        QVERIFY(generic);
        QCOMPARE(generic->id, QStringLiteral("err_fileTooBig"));
    }

    void aHostMayWordOneSentenceItsOwnWay()
    {
        const ErrorEntry *entry = ErrorCatalog::findById(QStringLiteral("err_fileTooBig"));
        QVERIFY(entry);
        // The shared title names whichever service is in use, from {host}.
        QCOMPARE(entry->title(), QStringLiteral("A file is too big for GitHub"));
        // The message is one GitHub overrides, because its limit is a fixed number.
        QVERIFY2(entry->message().contains(QStringLiteral("100 MB")), qPrintable(entry->message()));
    }

    void dropTheHostAndOnlyItsOwnPhrasesGoAway()
    {
        // Standing in for a service GitEase has no file for yet: the shared rules still work, and
        // only the phrases GitHub alone prints stop matching. This is what makes adding a service
        // one new file rather than an edit everywhere.
        QVERIFY(ErrorCatalog::load(QStringLiteral("")));
        QVERIFY(ErrorCatalog::match(QStringLiteral("remote: file size limit")) != nullptr);
        QCOMPARE(ErrorCatalog::match(QStringLiteral("remote: error: GH001: something")), nullptr);

        ErrorCatalog::load(); // back to GitHub for the rest of the tests
        QVERIFY(ErrorCatalog::match(QStringLiteral("remote: error: GH001: something")) != nullptr);
    }

    void gitLabsOwnWordsAreKnownAndNamed()
    {
        QString host;
        const ErrorEntry *entry = ErrorCatalog::match(
            QStringLiteral("remote: GitLab: You are not allowed to push code to protected branches on this project."), &host);
        QVERIFY(entry);
        QCOMPARE(entry->id, QStringLiteral("err_versionProtected"));
        QCOMPARE(host, QStringLiteral("GitLab"));
        const ErrorEntry *big = ErrorCatalog::match(QStringLiteral("remote: GitLab: File art.psd is larger than the allowed size of 100 MiB"), &host);
        QVERIFY(big);
        QCOMPARE(big->id, QStringLiteral("err_fileTooBig"));
        // GitLab's own sentence, not GitHub's fixed 100 MB.
        const QString message = big->message({{QStringLiteral("host"), host}});
        QVERIFY2(message.contains(QStringLiteral("whoever runs it")), qPrintable(message));
        QVERIFY(!message.contains(QStringLiteral("100 MB")));
        // GitHub's words still say GitHub.
        ErrorCatalog::match(QStringLiteral("remote: error: GH001: Large files detected"), &host);
        QCOMPARE(host, QStringLiteral("GitHub"));
    }

    void catalogIsComplete()
    {
        QSet<QString> codes;
        for (const ErrorEntry &entry : ErrorCatalog::entries()) {
            QVERIFY2(entry.code.startsWith(QLatin1StringView("GE-")), qPrintable(entry.code));
            QVERIFY2(!codes.contains(entry.code), qPrintable(entry.code));
            codes.insert(entry.code);
            QVERIFY2(!entry.id.isEmpty(), qPrintable(entry.code));
            QVERIFY(!entry.topic.isEmpty());
            // A key with no sentence behind it comes back as the key path itself, which is not
            // empty -- so checking for emptiness would pass with no wording file at all.
            for (const QString &sentence : {entry.title(), entry.message(), entry.suggestion()}) {
                QVERIFY2(!sentence.isEmpty(), qPrintable(entry.id));
                QVERIFY2(!sentence.startsWith(QLatin1StringView("errors.")),
                         qPrintable(QStringLiteral("no wording for %1: %2").arg(entry.id, sentence)));
            }
            QVERIFY2(!entry.topicName().startsWith(QLatin1StringView("errors.")), qPrintable(entry.topic));
            for (const QString &phrase : entry.phrases)
                QVERIFY2(phrase == phrase.toLower(), qPrintable(phrase)); // matching is on lower-cased output
        }
        QVERIFY(codes.size() >= 40);
    }

    void everyErrorHasACode()
    {
        const UserFacingError unknown = GitErrorTranslator::translate(GitCommand{{QStringLiteral("status")}},
                                                                      failure("fatal: brand new"));
        QCOMPARE(unknown.code, QStringLiteral("GE-999"));
        GitResult notStarted;
        QCOMPARE(GitErrorTranslator::translate(GitCommand{{QStringLiteral("status")}}, notStarted).code, QStringLiteral("GE-100"));
    }

    void searchFindsByCodeAndWords()
    {
        QCOMPARE(ErrorCatalog::search(QStringLiteral("ge-408")).size(), 1);
        const auto offline = ErrorCatalog::search(QStringLiteral("internet"));
        QVERIFY(std::any_of(offline.cbegin(), offline.cend(), [](const ErrorEntry *e) { return e->code == QLatin1StringView("GE-400"); }));
        // Pasting git's own message finds the entry too.
        const auto pasted = ErrorCatalog::search(QStringLiteral("non-fast-forward"));
        QVERIFY(std::any_of(pasted.cbegin(), pasted.cend(), [](const ErrorEntry *e) { return e->code == QLatin1StringView("GE-408"); }));
        QVERIFY(ErrorCatalog::search(QStringLiteral("zzz-nothing-like-this")).isEmpty());
        QCOMPARE(ErrorCatalog::search(QString()).size(), ErrorCatalog::entries().size());
    }

    void classification()
    {
        QFETCH(QByteArray, stderrText);
        QFETCH(Kind, kind);
        const GitCommand command{{QStringLiteral("status")}, QStringLiteral("/tmp/p")};
        const UserFacingError error = GitErrorTranslator::translate(command, failure(stderrText.constData()));
        QCOMPARE(error.kind, kind);
        QVERIFY(!error.title().isEmpty());
        QVERIFY(!error.suggestion().isEmpty());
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
        QVERIFY(!error.message().contains(QStringLiteral("fatal")));
        QVERIFY(error.details.contains(QStringLiteral("git status --porcelain=v2")));
        QVERIFY(error.details.contains(QStringLiteral("fatal: weird internal thing")));
        QVERIFY(error.details.contains(QStringLiteral("exit code: 128")));
    }
};

QTEST_GUILESS_MAIN(TestErrorTranslator)
#include "tst_errortranslator.moc"
