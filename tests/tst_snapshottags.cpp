#include "core/local/Drafts.h"
#include "core/local/ProjectConfig.h"
#include "core/model/SnapshotTags.h"
#include "core/notes/Notes.h"

#include <QTemporaryDir>
#include <QTest>

using namespace gitease::core;

class TestSnapshotTags : public QObject {
    Q_OBJECT
private slots:
    void readsTaggedTitles()
    {
        QCOMPARE(SnapshotTags::parse(QStringLiteral("feat(menu)!: new start screen")),
                 (TaggedTitle{QStringLiteral("feat"), QStringLiteral("menu"), true, QStringLiteral("new start screen")}));
        QCOMPARE(SnapshotTags::parse(QStringLiteral("Fix: kapak rengi")),
                 (TaggedTitle{QStringLiteral("fix"), QString(), false, QStringLiteral("kapak rengi")}));
        QCOMPARE(SnapshotTags::parse(QStringLiteral("art: hero sprite")).tag, QStringLiteral("art"));
    }

    void leavesOtherTitlesWhole()
    {
        for (const QString &subject : {QStringLiteral("Chapter 3: the storm"), QStringLiteral("feat:no space"),
                                       QStringLiteral("Brought in main"), QStringLiteral("wip(x): unknown tag")}) {
            const TaggedTitle parsed = SnapshotTags::parse(subject);
            QVERIFY2(parsed.tag.isEmpty(), qPrintable(subject));
            QCOMPARE(parsed.title, subject);
            QCOMPARE(SnapshotTags::shownTitle(subject), subject);
        }
    }

    void writesWhatItReads()
    {
        const TaggedTitle tagged{QStringLiteral("feat"), QStringLiteral("menu"), true, QStringLiteral("new start screen")};
        const QString message = SnapshotTags::compose(tagged, QStringLiteral("Buttons moved.\nMore text."));
        QCOMPARE(message, QStringLiteral("feat(menu)!: new start screen\n\nButtons moved.\nMore text.\n\nBREAKING CHANGE: Buttons moved."));
        QCOMPARE(SnapshotTags::parse(message.section(QLatin1Char('\n'), 0, 0)), tagged);
    }

    void composesPlainTitlesUntouched()
    {
        QCOMPARE(SnapshotTags::compose({QString(), QString(), false, QStringLiteral("  Draft 2 ")}, QString()), QStringLiteral("Draft 2"));
        QCOMPARE(SnapshotTags::compose({QStringLiteral("nonsense"), QString(), true, QStringLiteral("Draft")}, QStringLiteral("Body")),
                 QStringLiteral("Draft\n\nBody"));
        QCOMPARE(SnapshotTags::compose({QStringLiteral("fix"), QString(), true, QStringLiteral("Crash")}, QString()),
                 QStringLiteral("fix!: Crash\n\nBREAKING CHANGE: Crash"));
        QVERIFY(SnapshotTags::compose({QStringLiteral("fix"), QString(), false, QStringLiteral("  ")}, QStringLiteral("x")).isEmpty());
    }

    void everyDefaultHasItsOwnColourToken()
    {
        QSet<QString> tokens;
        for (const SnapshotTag &tag : SnapshotTags::defaults())
            tokens.insert(tag.colorToken);
        QCOMPARE(tokens.size(), SnapshotTags::defaults().size());
    }

    void projectLookIsSharedAndFilledIn()
    {
        const QByteArray empty = "{}";
        QCOMPARE(ProjectConfig::look(empty), ProjectConfig::ProjectLook{});
        ProjectConfig::ProjectLook chosen{QStringLiteral("Island Game"), QStringLiteral("file-3d"), 3};
        const QByteArray saved = ProjectConfig::withLook(ProjectConfig::withVersionColor(empty, QStringLiteral("main"), 2), chosen);
        QCOMPARE(ProjectConfig::look(saved), chosen);
        QCOMPARE(ProjectConfig::versionColors(saved).value(QStringLiteral("main")), 2);
        QVERIFY(!ProjectConfig::withLook(saved, {}).contains("\"project\""));

        const ProjectConfig::ProjectLook shown = ProjectConfig::shownLook({}, QStringLiteral("Unreality"), 8);
        QCOMPARE(shown.name, QStringLiteral("Unreality"));
        QVERIFY(shown.colorIndex >= 0 && shown.colorIndex < 8);
        QCOMPARE(ProjectConfig::shownLook({}, QStringLiteral("Unreality"), 8).colorIndex, shown.colorIndex);
        QCOMPARE(ProjectConfig::initialsOf(QStringLiteral("Game development demo")), QStringLiteral("GD"));
        QCOMPARE(ProjectConfig::initialsOf(QStringLiteral("unreality")), QStringLiteral("UN"));
        QCOMPARE(ProjectConfig::initialsOf(QStringLiteral("çağrı-gündüz")), QStringLiteral("ÇG"));
    }

    void conventionsLiveInTheProjectConfig()
    {
        QCOMPARE(ProjectConfig::tagIdFor(QStringLiteral("Level design")), QStringLiteral("level-design"));
        QCOMPARE(ProjectConfig::tagIdFor(QStringLiteral("Çizim / Işık")), QStringLiteral("cizim-isik"));
        QVERIFY(ProjectConfig::tagIdFor(QStringLiteral("  !!  ")).isEmpty());

        const QByteArray before("{\"schemaVersion\":1,\"presets\":[\"design\"]}");
        QVERIFY(!ProjectConfig::conventions(before));
        const QList<SnapshotTag> mine{{QStringLiteral("fix"), QStringLiteral("color.tag.fix"), {}, QStringLiteral("red")},
                                      {QStringLiteral("level"), {}, {}, QStringLiteral("#AA66CC")}};
        const QByteArray after = ProjectConfig::withConventions(before, mine);
        QCOMPARE(ProjectConfig::conventions(after).value_or(QList<SnapshotTag>()), mine);
        QVERIFY(after.contains("presets"));
        QVERIFY(ProjectConfig::conventions(ProjectConfig::withConventions(after, {})).has_value());
        QVERIFY(ProjectConfig::conventions(ProjectConfig::withConventions(after, {}))->isEmpty());
    }

    void oldTeamTagsReadAsExtraConventions()
    {
        const auto read = ProjectConfig::conventions("{\"tags\":[{\"id\":\"level-design\",\"name\":\"Level design\",\"color\":\"#AA66CC\"}]}");
        QVERIFY(read);
        QCOMPARE(read->size(), SnapshotTags::defaults().size() + 1);
        QCOMPARE(read->last().id, QStringLiteral("level-design"));
        QCOMPARE(read->last().color, QStringLiteral("#AA66CC"));
    }

    void tagsLiveInTheProjectConfig()
    {
        QVERIFY(!ProjectConfig::tags("{}"));
        const QList<TagDefinition> tags{{QStringLiteral("in-review"), QStringLiteral("In review"), QStringLiteral("orange")},
                                        {QStringLiteral("odd"), QStringLiteral("Odd"), QStringLiteral("#123456")}};
        const QByteArray json = ProjectConfig::withTags(ProjectConfig::withConventions("{}", SnapshotTags::defaults()), tags);
        QCOMPARE(ProjectConfig::tags(json).value_or(QList<TagDefinition>()), tags);
        QVERIFY(ProjectConfig::conventions(json).has_value());
        const auto badColour = ProjectConfig::tags("{\"snapshotTags\":[{\"id\":\"x\",\"name\":\"X\",\"color\":\"rgb\"}]}");
        QCOMPARE(badColour->first().color, QStringLiteral("grey"));
        QVERIFY(SnapshotTags::isColor(QStringLiteral("teal")));
        QVERIFY(!SnapshotTags::isColor(QStringLiteral("pink")));
    }

    void projectConventionsAreReadFromTitles()
    {
        const SnapshotTag level{QStringLiteral("level-design"), {}, {}, QStringLiteral("#AA66CC")};
        SnapshotTags::setProjectConventions(QStringLiteral("C:/proje"), {level});
        QCOMPARE(SnapshotTags::parse(QStringLiteral("level-design: new cave")).tag, QStringLiteral("level-design"));
        QCOMPARE(SnapshotTags::all().size(), 1);
        QCOMPARE(SnapshotTags::parse(QStringLiteral("fix: old title")).tag, QStringLiteral("fix"));
        // A word keeps its capitals and underscores; a title may write it either way.
        QCOMPARE(ProjectConfig::conventionWordFor(QStringLiteral(" BREAKING_CHANGE ")), QStringLiteral("BREAKING_CHANGE"));
        QCOMPARE(ProjectConfig::conventionWordFor(QStringLiteral("Breaking change")), QStringLiteral("Breaking-change"));
        QVERIFY(ProjectConfig::conventionWordFor(QStringLiteral("  !!  ")).isEmpty());
        const SnapshotTag breaking{QStringLiteral("BREAKING_CHANGE"), {}, {}, QStringLiteral("red")};
        SnapshotTags::setProjectConventions(QStringLiteral("C:/proje"), {level, breaking});
        QCOMPARE(SnapshotTags::parse(QStringLiteral("BREAKING_CHANGE: new saves")).tag, QStringLiteral("BREAKING_CHANGE"));
        QCOMPARE(SnapshotTags::parse(QStringLiteral("breaking-change: new saves")).tag, QStringLiteral("BREAKING_CHANGE"));
        const QByteArray kept = ProjectConfig::withConventions("{}", {breaking});
        QCOMPARE(ProjectConfig::conventions(kept)->first().id, QStringLiteral("BREAKING_CHANGE"));
        SnapshotTags::setProjectConventions(QStringLiteral("C:/proje"), {});
        QVERIFY(SnapshotTags::parse(QStringLiteral("level-design: new cave")).tag.isEmpty());
        QCOMPARE(SnapshotTags::all(), SnapshotTags::defaults());
    }

    void allVersionsLeavesNoteSnapshotsOut()
    {
        const auto snapshot = [](const QString &id, const QStringList &parents, bool note) {
            Snapshot made;
            made.id = id;
            made.parents = parents;
            made.subject = id;
            made.description = note ? noteSnapshotMessage(id) : id;
            return made;
        };
        QList<Snapshot> snapshots{snapshot(QStringLiteral("d"), {QStringLiteral("c")}, false),
                                  snapshot(QStringLiteral("c"), {QStringLiteral("b")}, true),
                                  snapshot(QStringLiteral("b"), {QStringLiteral("a")}, true),
                                  snapshot(QStringLiteral("a"), {}, false)};
        QList<VersionTip> versions{{QStringLiteral("main"), QStringLiteral("d")}, {QStringLiteral("old"), QStringLiteral("b")}};
        QList<VersionTip> online{{QStringLiteral("main"), QStringLiteral("c")}};
        QString head = QStringLiteral("c");
        hideNoteSnapshots(snapshots, versions, online, head);
        QCOMPARE(snapshots.size(), 2);
        QCOMPARE(snapshots.first().parents, QStringList{QStringLiteral("a")});
        QCOMPARE(versions.at(1).snapshotId, QStringLiteral("a"));
        QCOMPARE(online.first().snapshotId, QStringLiteral("a"));
        QCOMPARE(head, QStringLiteral("a"));
    }

    void tagSetsTakeTheNewestPerSnapshot()
    {
        const QDateTime early = QDateTime::fromString(QStringLiteral("2026-10-01T10:00:00Z"), Qt::ISODate);
        NotesBySnapshot grouped;
        Note first;
        first.kind = QString(kTagsKind);
        first.text = tagsNoteText({QStringLiteral("in-review"), QStringLiteral("art")});
        first.when = early;
        Note later = first;
        later.text = tagsNoteText({});
        later.when = early.addSecs(60);
        Note message;
        message.text = QStringLiteral("Looks good");
        message.when = early;
        grouped.insert(QStringLiteral("a"), {first, message});
        grouped.insert(QStringLiteral("b"), {first, later});
        const QHash<QString, QStringList> sets = takeTagSets(grouped);
        QCOMPARE(sets.value(QStringLiteral("a")), (QStringList{QStringLiteral("in-review"), QStringLiteral("art")}));
        QVERIFY(sets.contains(QStringLiteral("b")));
        QVERIFY(sets.value(QStringLiteral("b")).isEmpty());
        QCOMPARE(grouped.value(QStringLiteral("a")).size(), 1);
        QVERIFY(!grouped.contains(QStringLiteral("b")));
    }

    void draftsKeepTheTag()
    {
        QTemporaryDir dir;
        Draft draft;
        draft.title = QStringLiteral("Yeni kapak");
        draft.tag = QStringLiteral("art");
        draft.scope = QStringLiteral("cover");
        draft.breaking = true;
        QVERIFY(Drafts::write(dir.path(), draft));
        const Draft read = Drafts::read(dir.path());
        QCOMPARE(read.tag, draft.tag);
        QCOMPARE(read.scope, draft.scope);
        QCOMPARE(read.breaking, true);
    }

    void settingsChangedOnTwoComputersArePutTogether()
    {
        const QByteArray base = ProjectConfig::withVersionColor(ProjectConfig::withLook({}, {QStringLiteral("Oyun"), {}, -1}),
                                                                QStringLiteral("main"), 1);
        QByteArray ours = ProjectConfig::withVersionColor(base, QStringLiteral("art"), 3);
        ours = ProjectConfig::withLook(ours, {QStringLiteral("Bizim oyun"), {}, -1});
        QByteArray theirs = ProjectConfig::withVersionColor(base, QStringLiteral("sound"), 5);
        theirs = ProjectConfig::withVersionColor(theirs, QStringLiteral("main"), -1);
        theirs = ProjectConfig::withLook(theirs, {QStringLiteral("Onların oyunu"), {}, 2});

        const QByteArray together = ProjectConfig::merged(base, ours, theirs);
        const QHash<QString, int> colours = ProjectConfig::versionColors(together);
        QCOMPARE(colours.value(QStringLiteral("art")), 3);
        QCOMPARE(colours.value(QStringLiteral("sound")), 5);
        QVERIFY(!colours.contains(QStringLiteral("main"))); // they took it away, we left it alone
        QCOMPARE(ProjectConfig::look(together).name, QStringLiteral("Bizim oyun")); // both changed it: ours
        QCOMPARE(ProjectConfig::look(together).colorIndex, 2);                      // only they changed it
    }
};

QTEST_GUILESS_MAIN(TestSnapshotTags)
#include "tst_snapshottags.moc"
