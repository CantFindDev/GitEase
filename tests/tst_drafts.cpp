#include "core/local/Drafts.h"

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>

using namespace gitease::core;

/// The per-project draft of the next snapshot's title and description (docs/03).
class TestDrafts : public QObject
{
    Q_OBJECT

private slots:
    void aDraftSurvivesARoundTrip();
    void anEmptyDraftRemovesTheFile();
    void aMissingOrBrokenFileReadsAsEmpty();
    void unknownFieldsSurviveAWrite();
};

void TestDrafts::aDraftSurvivesARoundTrip()
{
    QTemporaryDir dir;
    const QString local = QDir(dir.path()).filePath(QStringLiteral("Ağaç klasör/.git/gitease"));
    QVERIFY(Drafts::write(local, {QStringLiteral("Bölüm 3"), QStringLiteral("first line\nsecond line")}));
    const Draft read = Drafts::read(local);
    QCOMPARE(read.title, QStringLiteral("Bölüm 3"));
    QCOMPARE(read.description, QStringLiteral("first line\nsecond line"));
}

void TestDrafts::anEmptyDraftRemovesTheFile()
{
    QTemporaryDir dir;
    QVERIFY(Drafts::write(dir.path(), {QStringLiteral("Title"), {}}));
    QVERIFY(QFile::exists(QDir(dir.path()).filePath(QStringLiteral("draft.json"))));
    QVERIFY(Drafts::write(dir.path(), {QStringLiteral("  "), QStringLiteral("\n")}));
    QVERIFY(!QFile::exists(QDir(dir.path()).filePath(QStringLiteral("draft.json"))));
    QVERIFY(Drafts::read(dir.path()).isEmpty());
}

void TestDrafts::aMissingOrBrokenFileReadsAsEmpty()
{
    QTemporaryDir dir;
    QVERIFY(Drafts::read(dir.path()).isEmpty());
    QVERIFY(Drafts::read({}).isEmpty());
    QFile file(QDir(dir.path()).filePath(QStringLiteral("draft.json")));
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("{ not json");
    file.close();
    QVERIFY(Drafts::read(dir.path()).isEmpty());
}

void TestDrafts::unknownFieldsSurviveAWrite()
{
    QTemporaryDir dir;
    const QString path = QDir(dir.path()).filePath(QStringLiteral("draft.json"));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(R"({"schemaVersion": 1, "title": "old", "fromLater": 7})");
    file.close();

    QVERIFY(Drafts::write(dir.path(), {QStringLiteral("new"), {}}));
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QJsonObject object = QJsonDocument::fromJson(file.readAll()).object();
    QCOMPARE(object.value(QLatin1StringView("fromLater")).toInt(), 7);
    QCOMPARE(object.value(QLatin1StringView("title")).toString(), QStringLiteral("new"));
}

QTEST_GUILESS_MAIN(TestDrafts)
#include "tst_drafts.moc"
