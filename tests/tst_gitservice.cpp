#include "core/model/ChangedFilesModel.h"
#include "core/service/GitOperation.h"
#include "core/service/GitService.h"
#include "core/service/RepositoryState.h"
#include "platform/IPlatform.h"
#include "support/TempRepo.h"

#include <QDir>
#include <QTest>

#include <memory>

using namespace gitease;
using namespace gitease::core;
using gitease::test::TempRepo;

namespace {

// Records how an operation ended; the handle itself is deleted soon after finished().
struct Outcome {
    bool finished = false;
    GitOperation::State state = GitOperation::State::Pending;
    UserFacingError error;
};

std::shared_ptr<Outcome> track(GitOperation *operation)
{
    auto outcome = std::make_shared<Outcome>();
    QObject::connect(operation, &GitOperation::finished, operation, [outcome, operation] {
        outcome->finished = true;
        outcome->state = operation->state();
        outcome->error = operation->error();
    });
    return outcome;
}

const FileChange *findFile(const RepoStatus &status, const QString &path)
{
    for (const FileChange &file : status.files) {
        if (file.path == path)
            return &file;
    }
    return nullptr;
}

} // namespace

class TestGitService : public QObject {
    Q_OBJECT
private slots:
    void initTestCase()
    {
        QVERIFY2(!TempRepo::gitPath().isEmpty(), "git must be installed to run these tests");
        m_platform = platform::createPlatform();
    }

    void init()
    {
        m_service = std::make_unique<GitService>(GitExecutable{TempRepo::gitPath(), m_platform.get()});
    }

    void cleanup() { m_service.reset(); }

    void inspectsRepositoryRootAndSubfolder()
    {
        TempRepo repo(QStringLiteral("proje kökü ğüş"));
        QVERIFY(repo.isValid());
        QVERIFY(QDir().mkpath(repo.path(QStringLiteral("alt klasör"))));

        FolderInspection root = inspect(repo.root());
        QCOMPARE(root.kind, FolderInspection::Kind::RepositoryRoot);

        FolderInspection sub = inspect(repo.path(QStringLiteral("alt klasör")));
        QCOMPARE(sub.kind, FolderInspection::Kind::InsideRepository);
        QVERIFY(QFileInfo(sub.repositoryRoot) == QFileInfo(repo.root()));
    }

    void inspectsPlainMissingAndInternalFolders()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const QString plain = temp.filePath(QStringLiteral("sadece dosyalar"));
        QVERIFY(QDir().mkpath(plain));
        QCOMPARE(inspect(plain).kind, FolderInspection::Kind::NotRepository);
        QCOMPARE(inspect(temp.filePath(QStringLiteral("yok"))).kind, FolderInspection::Kind::Missing);

        TempRepo repo;
        QVERIFY(repo.isValid());
        QCOMPARE(inspect(repo.path(QStringLiteral(".git"))).kind, FolderInspection::Kind::Unsupported);
    }

    void createsRepositoryInPlainFolder()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const QString folder = temp.filePath(QStringLiteral("Yeni Proje"));
        QVERIFY(QDir().mkpath(folder));

        const auto outcome = track(m_service->createRepository(folder));
        QTRY_VERIFY_WITH_TIMEOUT(outcome->finished, 30000);
        QCOMPARE(outcome->state, GitOperation::State::Succeeded);
        QCOMPARE(inspect(folder).kind, FolderInspection::Kind::RepositoryRoot);
    }

    void statusWithSpacesNonAsciiAndAllChangeKinds()
    {
        TempRepo repo(QStringLiteral("GitEase test ğüşıöç çalışma"));
        QVERIFY(repo.isValid());
        repo.writeFile(QStringLiteral("okubeni.txt"), "ilk satır\n");
        repo.writeFile(QStringLiteral("Çizimler/eski taslak.psd"), QByteArray("8BPS\0\1binary", 13));
        repo.writeFile(QStringLiteral("silinecek dosya.txt"), "bye\n");
        repo.commitAll(QStringLiteral("ilk anlık görüntü"));

        repo.writeFile(QStringLiteral("okubeni.txt"), "ilk satır\nikinci satır\n");
        QVERIFY(QFile::remove(repo.path(QStringLiteral("silinecek dosya.txt"))));
        repo.writeFile(QStringLiteral("yeni klasör/yeni dosya.txt"), "merhaba\n");
        repo.git({QStringLiteral("mv"), QStringLiteral("Çizimler/eski taslak.psd"),
                  QStringLiteral("Çizimler/yeni taslak.psd")});

        const RepoStatus status = openAndGetStatus(repo.root());
        QCOMPARE(status.versionName, QStringLiteral("main"));
        QVERIFY(status.hasFirstSnapshot());
        QVERIFY(!status.hasUpstream());
        QCOMPARE(status.files.size(), 4);

        const FileChange *modified = findFile(status, QStringLiteral("okubeni.txt"));
        QVERIFY(modified);
        QCOMPARE(modified->kind, ChangeKind::Modified);

        const FileChange *deleted = findFile(status, QStringLiteral("silinecek dosya.txt"));
        QVERIFY(deleted);
        QCOMPARE(deleted->kind, ChangeKind::Deleted);

        const FileChange *added = findFile(status, QStringLiteral("yeni klasör/yeni dosya.txt"));
        QVERIFY(added);
        QCOMPARE(added->kind, ChangeKind::New);

        const FileChange *renamed = findFile(status, QStringLiteral("Çizimler/yeni taslak.psd"));
        QVERIFY(renamed);
        QCOMPARE(renamed->kind, ChangeKind::Renamed);
        QCOMPARE(renamed->originalPath, QStringLiteral("Çizimler/eski taslak.psd"));

        QCOMPARE(m_service->state()->changedFiles()->rowCount(), 4);
    }

    void freshRepositoryHasNoSnapshots()
    {
        TempRepo repo;
        QVERIFY(repo.isValid());
        repo.writeFile(QStringLiteral("ilk.txt"), "x");
        const RepoStatus status = openAndGetStatus(repo.root());
        QVERIFY(!status.hasFirstSnapshot());
        QCOMPARE(status.files.size(), 1);
        QCOMPARE(status.files.first().kind, ChangeKind::New);
    }

    void caseOnlyRenameIsFlagged()
    {
        TempRepo repo;
        QVERIFY(repo.isValid());
        repo.writeFile(QStringLiteral("logo.png"), "png");
        repo.commitAll(QStringLiteral("logo"));
        repo.git({QStringLiteral("mv"), QStringLiteral("logo.png"), QStringLiteral("Logo.png")});

        const RepoStatus status = openAndGetStatus(repo.root());
        const FileChange *renamed = findFile(status, QStringLiteral("Logo.png"));
        QVERIFY(renamed);
        QCOMPARE(renamed->kind, ChangeKind::Renamed);
        QCOMPARE(m_service->state()->caseCollisions().size(), 1);
    }

    void repeatedRefreshesAreMerged()
    {
        TempRepo repo;
        QVERIFY(repo.isValid());
        openAndGetStatus(repo.root());

        // Occupy the queue so the refreshes below stay pending.
        const auto blocker = track(m_service->refreshStatus());
        GitOperation *first = m_service->refreshStatus();
        GitOperation *second = m_service->refreshStatus();
        QVERIFY(first != nullptr);
        QCOMPARE(first, second);
        const auto outcome = track(first);
        QTRY_VERIFY_WITH_TIMEOUT(outcome->finished && blocker->finished, 30000);
    }

    void openingPlainFolderFailsWithFriendlyError()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const auto outcome = track(m_service->openRepository(temp.path()));
        QTRY_VERIFY_WITH_TIMEOUT(outcome->finished, 30000);
        QCOMPARE(outcome->state, GitOperation::State::Failed);
        QCOMPARE(outcome->error.kind, UserFacingError::Kind::NotARepository);
        QVERIFY(outcome->error.details.contains(QStringLiteral("status")));
    }

private:
    FolderInspection inspect(const QString &folder)
    {
        FolderInspection result;
        bool received = false;
        const auto outcome = track(m_service->inspectFolder(folder, [&](const FolderInspection &inspection) {
            result = inspection;
            received = true;
        }));
        [&] { QTRY_VERIFY_WITH_TIMEOUT(outcome->finished, 30000); }();
        if (outcome->state != GitOperation::State::Succeeded)
            QTest::qFail(qPrintable(outcome->error.details), __FILE__, __LINE__);
        else if (!received)
            QTest::qFail("inspection finished without a result", __FILE__, __LINE__);
        return result;
    }

    RepoStatus openAndGetStatus(const QString &root)
    {
        const auto outcome = track(m_service->openRepository(root));
        [&] { QTRY_VERIFY_WITH_TIMEOUT(outcome->finished, 30000); }();
        if (outcome->state != GitOperation::State::Succeeded)
            QTest::qFail(qPrintable(outcome->error.details), __FILE__, __LINE__);
        return m_service->state()->status();
    }

    std::unique_ptr<platform::IPlatform> m_platform;
    std::unique_ptr<GitService> m_service;
};

QTEST_GUILESS_MAIN(TestGitService)
#include "tst_gitservice.moc"
