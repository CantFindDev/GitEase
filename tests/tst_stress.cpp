#include "core/service/GitOperation.h"
#include "core/service/GitService.h"
#include "core/service/RepositoryState.h"
#include "platform/IPlatform.h"
#include "support/OperationTracker.h"
#include "support/TempRepo.h"

#include <QDir>
#include <QDirIterator>
#include <QMap>
#include <QTemporaryDir>
#include <QTest>

#include <algorithm>
#include <memory>

using namespace gitease;
using namespace gitease::core;
using gitease::test::TempRepo;
using gitease::test::track;

namespace {

/// Every file in the project folder but git's own, with its content.
using Folder = QMap<QString, QByteArray>;

/// File names that have broken git tools before: dashes, spaces, brackets, quotes, percent signs,
/// non-ASCII letters and deep folders.
const QStringList kOddNames{
    QStringLiteral("-starts with a dash.txt"),
    QStringLiteral("two  spaces.txt"),
    QStringLiteral("brackets [1] (2) {3}.txt"),
    QStringLiteral("quote ' and backtick `.txt"),
    QStringLiteral("percent %1 %s %n.txt"),
    QStringLiteral("#hash & ampersand; semicolon.txt"),
    QStringLiteral("çizimler/ığüşöç İĞÜŞÖÇ.psd"),
    QStringLiteral("日本語/ファイル.txt"),
    QStringLiteral("a/b/c/d/e/f/g/h/i/j/k/l/deep file.txt"),
};

} // namespace

/// Long runs of the steps people repeat all day, on projects with many files and odd names. Each check
/// is that nothing is lost: the folder is byte for byte what it should be, and nothing is left aside.
class TestStress : public QObject {
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QVERIFY2(!TempRepo::gitPath().isEmpty(), "git must be installed to run these tests");
        QVERIFY(m_configDir.isValid());
        qputenv("GIT_CONFIG_GLOBAL", m_configDir.filePath(QStringLiteral("gitconfig")).toUtf8());
        qputenv("GIT_CONFIG_NOSYSTEM", "1");
        m_platform = platform::createPlatform();
    }

    void init()
    {
        m_repo = std::make_unique<TempRepo>(QStringLiteral("yük testi projesi"));
        QVERIFY(m_repo->isValid());
        for (int i = 0; i < kFiles; ++i)
            m_repo->writeFile(fileName(i), content(i, 0));
        for (const QString &name : kOddNames)
            m_repo->writeFile(name, name.toUtf8() + '\n');
        m_repo->commitAll(QStringLiteral("First snapshot"));
        m_service = std::make_unique<GitService>(GitExecutable{TempRepo::gitPath(), m_platform.get()});
        runOk(m_service->openRepository(m_repo->root()));
        m_firstFolder = folder();
        m_lastKapak.clear();
    }

    void cleanup()
    {
        m_service.reset();
        m_repo.reset();
    }

    void switchingBackAndForthKeepsEachVersionsWork()
    {
        runOk(m_service->createVersion(QStringLiteral("kapak")));
        runOk(m_service->switchVersion(QStringLiteral("main")));

        for (int round = 1; round <= kRounds; ++round) {
            const Folder mainWork = changeMany(round, 'm');
            runOk(m_service->switchVersion(QStringLiteral("kapak")));
            QCOMPARE(folder(), m_lastKapak.isEmpty() ? m_firstFolder : m_lastKapak);

            m_lastKapak = changeMany(round, 'k');
            runOk(m_service->switchVersion(QStringLiteral("main")));
            QCOMPARE(folder(), mainWork);
        }
        refresh();
        // The other version's work waits for it; nothing else is kept.
        QCOMPARE(aside(), 1);
        runOk(m_service->switchVersion(QStringLiteral("kapak")));
        QCOMPARE(folder(), m_lastKapak);
        QCOMPARE(aside(), 1);
    }

    void puttingAsideAndBringingBackManyTimes()
    {
        for (int round = 1; round <= kRounds; ++round) {
            const Folder work = changeMany(round, 'p');
            runOk(m_service->putAside());
            QCOMPARE(folder(), m_firstFolder);
            QCOMPARE(aside(), 1);
            runOk(m_service->bringBack(newestAside(), {}, {}));
            QCOMPARE(folder(), work);
            QVERIFY(aside() == 0);
            runOk(m_service->discardChanges(m_service->state()->status().files));
            QCOMPARE(folder(), m_firstFolder);
        }
    }

    void manySavesAndLeaveOutsStayInOrder()
    {
        int saves = 0;
        for (int round = 1; round <= kRounds; ++round) {
            changeMany(round, 's');
            refresh();
            runOk(m_service->saveSnapshot(QStringLiteral("Round %1").arg(round), m_service->state()->status().files));
            ++saves;
            QVERIFY(!m_service->state()->status().hasUnsavedChanges());
            // Unsaved snapshots take the leave-out change in; none is made for it.
            runOk(m_service->ignorePath(QStringLiteral("*.tmp%1").arg(round), false));
            QCOMPARE(m_repo->git({QStringLiteral("rev-list"), QStringLiteral("--count"), QStringLiteral("HEAD")}).trimmed().toInt(), saves + 1);
        }
        const QByteArray list = m_repo->git({QStringLiteral("show"), QStringLiteral("HEAD:.gitignore")});
        for (int round = 1; round <= kRounds; ++round)
            QVERIFY2(list.contains(QStringLiteral("*.tmp%1").arg(round).toUtf8()), list.constData());
        QCOMPARE(m_repo->git({QStringLiteral("show"), QStringLiteral("HEAD:") + fileName(0)}), m_repo->readFile(fileName(0)));
        QCOMPARE(m_repo->git({QStringLiteral("show"), QStringLiteral("HEAD:") + kOddNames.at(6)}), m_repo->readFile(kOddNames.at(6)));
    }

private:
    static constexpr int kFiles = 1500;
    static constexpr int kRounds = 8;

    static QString fileName(int i)
    {
        return QStringLiteral("varlıklar/klasör %1/dosya %2.txt").arg(i % 30).arg(i);
    }

    static QByteArray content(int i, int round, char who = 'o')
    {
        return QByteArray("file ") + QByteArray::number(i) + " round " + QByteArray::number(round) + ' ' + who + '\n';
    }

    /// Changes a few hundred files, makes new ones, deletes some, and touches every odd name; returns the folder.
    Folder changeMany(int round, char who)
    {
        for (int i = round; i < kFiles; i += 5)
            m_repo->writeFile(fileName(i), content(i, round, who));
        for (int i = 0; i < 100; ++i)
            m_repo->writeFile(QStringLiteral("yeni %1/%2 %3.txt").arg(QChar::fromLatin1(who)).arg(round).arg(i), content(i, round, who));
        for (int i = round + 2; i < kFiles; i += 97)
            QFile::remove(m_repo->path(fileName(i)));
        for (const QString &name : kOddNames)
            m_repo->writeFile(name, name.toUtf8() + ' ' + who + QByteArray::number(round) + '\n');
        refresh();
        return folder();
    }

    Folder folder() const
    {
        Folder files;
        const QDir root(m_repo->root());
        QDirIterator it(m_repo->root(), QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QString path = root.relativeFilePath(it.next());
            if (path.startsWith(QLatin1StringView(".git/")))
                continue;
            files.insert(path, m_repo->readFile(path));
        }
        return files;
    }

    void refresh() { runOk(m_service->refreshStatus()); }

    /// How much put-aside work there is; safety backups (discarding keeps one) are not counted.
    int aside() const
    {
        const QList<PutAsideEntry> &kept = m_service->state()->putAside();
        return int(std::count_if(kept.cbegin(), kept.cend(), [](const PutAsideEntry &entry) { return entry.kind == PutAsideEntry::Kind::PutAside; }));
    }

    PutAsideEntry newestAside() const
    {
        for (const PutAsideEntry &entry : m_service->state()->putAside()) {
            if (entry.kind == PutAsideEntry::Kind::PutAside)
                return entry;
        }
        return {};
    }

    void runOk(GitOperation *operation)
    {
        const auto outcome = track(operation);
        QTRY_VERIFY_WITH_TIMEOUT(outcome->finished, 120000);
        QVERIFY2(outcome->succeeded(), qPrintable(outcome->error.title() + QLatin1Char('\n') + outcome->error.details));
    }

    QTemporaryDir m_configDir;
    std::unique_ptr<platform::IPlatform> m_platform;
    std::unique_ptr<TempRepo> m_repo;
    std::unique_ptr<GitService> m_service;
    Folder m_firstFolder;
    Folder m_lastKapak;
};

QTEST_GUILESS_MAIN(TestStress)
#include "tst_stress.moc"
