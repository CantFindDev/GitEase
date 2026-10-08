#include "core/manual/Manual.h"
#include "core/resources/ResourcePaths.h"

#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>
#include <QTest>

using namespace gitease::core;

/// The manual in Help → Documentation (resources/manual): every page there, every link leading somewhere,
/// and search finding titles before text.
class TestManual : public QObject {
    Q_OBJECT
private slots:
    void everyTopicHasAPageAndEveryLinkLeadsSomewhere()
    {
        const QList<ManualCategory> categories = Manual::load(QStringLiteral("en"));
        QVERIFY(categories.size() >= 10);
        QSet<QString> ids;
        for (const ManualTopic &topic : Manual::allTopics(categories))
            ids.insert(topic.id);
        static const QRegularExpression link(QStringLiteral("\\(topic:([^)]+)\\)"));
        static const QRegularExpression picture(QStringLiteral("\\]\\((images/[^)]+)\\)"));
        for (const ManualTopic &topic : Manual::allTopics(categories)) {
            const QString text = Manual::text(QStringLiteral("en"), topic);
            QVERIFY2(text.startsWith(QStringLiteral("# ")), qPrintable(topic.id));
            auto matches = link.globalMatch(text);
            while (matches.hasNext()) {
                const QString target = matches.next().captured(1);
                QVERIFY2(ids.contains(target), qPrintable(topic.id + QStringLiteral(" → ") + target));
            }
            auto pictures = picture.globalMatch(text);
            while (pictures.hasNext()) {
                const QString file = pictures.next().captured(1);
                QVERIFY2(!ResourcePaths::file(QStringLiteral("manual/en/") + file).isEmpty()
                             && QFileInfo::exists(ResourcePaths::file(QStringLiteral("manual/en/") + file)),
                         qPrintable(topic.id + QStringLiteral(" → ") + file));
            }
        }
    }

    void anotherLanguageFallsBackToEnglish()
    {
        const QList<ManualCategory> english = Manual::load(QStringLiteral("en"));
        QCOMPARE(Manual::load(QStringLiteral("xx")), english);
        const ManualTopic first = english.first().topics.first();
        QCOMPARE(Manual::text(QStringLiteral("xx"), first), Manual::text(QStringLiteral("en"), first));
        QVERIFY(Manual::find(english, first.id));
        QVERIFY(!Manual::find(english, QStringLiteral("nope/nothing")));
    }

    void searchFindsTitlesFirst()
    {
        const QList<ManualCategory> categories{
            {QStringLiteral("a"), QStringLiteral("A"), {}, {{QStringLiteral("a/one"), QStringLiteral("Saving work"), QStringLiteral("a"), {}},
                                                           {QStringLiteral("a/two"), QStringLiteral("Other"), QStringLiteral("a"), {}}}},
            {QStringLiteral("b"), QStringLiteral("B"), {}, {{QStringLiteral("b/three"), QStringLiteral("Sync"), QStringLiteral("b"), {}}}}};
        const QHash<QString, QString> texts{{QStringLiteral("a/two"), QStringLiteral("about saving files")},
                                            {QStringLiteral("b/three"), QStringLiteral("nothing here")}};
        QList<QString> found;
        for (const ManualTopic &topic : Manual::search(categories, texts, QStringLiteral("SAVING")))
            found.append(topic.id);
        QCOMPARE(found, QList<QString>({QStringLiteral("a/one"), QStringLiteral("a/two")}));
        QCOMPARE(Manual::search(categories, texts, QStringLiteral("saving nothing")).size(), 0);
        QCOMPARE(Manual::search(categories, texts, QString()).size(), 3);
    }
};

QTEST_GUILESS_MAIN(TestManual)
#include "tst_manual.moc"
