#include "core/fmod/StudioLink.h"
#include "core/preview/FmodProject.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QTest>

using namespace gitease::core;

namespace {

/// Every file under `folder` (a copy of a real FMOD Studio 2.03 project's Metadata), by its path
/// from `folder`'s parent, as GitEase hands them over.
QHash<QString, QByteArray> readFolder(const QString &folder, const QString &prefix)
{
    QHash<QString, QByteArray> files;
    QDirIterator it(folder, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString path = it.next();
        QFile file(path);
        if (file.open(QIODevice::ReadOnly))
            files.insert(prefix + QDir(folder).relativeFilePath(path), file.readAll());
    }
    return files;
}

/// One object file as Studio writes it.
QByteArray objectFile(const QString &body)
{
    return (QStringLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<objects serializationModel=\"Studio.02.03.00\">\n")
            + body + QStringLiteral("</objects>\n")).toUtf8();
}

/// An <object> with `inner` properties and relationships.
QString xmlObject(const QString &className, const QString &id, const QString &inner = {})
{
    return QStringLiteral("<object class=\"%1\" id=\"%2\">%3</object>\n").arg(className, id, inner);
}

QString xmlProperty(const QString &name, const QString &value)
{
    return QStringLiteral("<property name=\"%1\"><value>%2</value></property>").arg(name, value);
}

QString xmlRelationship(const QString &name, const QStringList &ids)
{
    QString destinations;
    for (const QString &id : ids)
        destinations += QStringLiteral("<destination>%1</destination>").arg(id);
    return QStringLiteral("<relationship name=\"%1\">%2</relationship>").arg(name, destinations);
}

/// A made-up GUID ending in `n`.
QString guid(int n)
{
    return QStringLiteral("{00000000-0000-0000-0000-%1}").arg(n, 12, 10, QLatin1Char('0'));
}

/// The change to the thing at `path`, or null.
const FmodThingChange *thingAt(const FmodChanges &changes, const QString &path)
{
    for (const FmodThingChange &thing : changes.things) {
        if (thing.path == path)
            return &thing;
    }
    return nullptr;
}

/// The Setting detail about `name`, or null.
const FmodDetail *settingOf(const FmodThingChange &thing, const QString &name)
{
    for (const FmodDetail &detail : thing.details) {
        if (detail.what == FmodDetail::What::Setting && detail.name == name)
            return &detail;
    }
    return nullptr;
}

/// A small project: a folder, an event in it with one track playing one file, two buses.
QHash<QString, QByteArray> smallProject()
{
    QHash<QString, QByteArray> files;
    files.insert(QStringLiteral("Sound/Metadata/EventFolder/") + guid(1) + QStringLiteral(".xml"),
                 objectFile(xmlObject(QStringLiteral("EventFolder"), guid(1),
                                   xmlProperty(QStringLiteral("name"), QStringLiteral("Ambience"))
                                       + xmlRelationship(QStringLiteral("folder"), {guid(2)}))));
    files.insert(QStringLiteral("Sound/Metadata/Master.xml"),
                 objectFile(xmlObject(QStringLiteral("MasterEventFolder"), guid(2), xmlProperty(QStringLiteral("name"), QStringLiteral("Master")))));
    files.insert(QStringLiteral("Sound/Metadata/Mixer.xml"),
                 objectFile(xmlObject(QStringLiteral("MixerMaster"), guid(3), xmlProperty(QStringLiteral("name"), QStringLiteral("Master Bus")))));
    files.insert(QStringLiteral("Sound/Metadata/Group/") + guid(4) + QStringLiteral(".xml"),
                 objectFile(xmlObject(QStringLiteral("MixerGroup"), guid(4),
                                   xmlProperty(QStringLiteral("name"), QStringLiteral("SFX")) + xmlRelationship(QStringLiteral("output"), {guid(3)}))));
    files.insert(QStringLiteral("Sound/Metadata/Group/") + guid(5) + QStringLiteral(".xml"),
                 objectFile(xmlObject(QStringLiteral("MixerGroup"), guid(5),
                                   xmlProperty(QStringLiteral("name"), QStringLiteral("Music")) + xmlRelationship(QStringLiteral("output"), {guid(3)}))));
    files.insert(QStringLiteral("Sound/Metadata/AudioFile/") + guid(6) + QStringLiteral(".xml"),
                 objectFile(xmlObject(QStringLiteral("AudioFile"), guid(6), xmlProperty(QStringLiteral("assetPath"), QStringLiteral("wind/gust.wav")))));
    files.insert(QStringLiteral("Sound/Metadata/Event/") + guid(10) + QStringLiteral(".xml"),
                 objectFile(xmlObject(QStringLiteral("Event"), guid(10),
                                   xmlProperty(QStringLiteral("name"), QStringLiteral("Wind"))
                                       + xmlRelationship(QStringLiteral("folder"), {guid(1)})
                                       + xmlRelationship(QStringLiteral("groupTracks"), {guid(11)})
                                       + xmlRelationship(QStringLiteral("mixerInput"), {guid(14)}))
                            + xmlObject(QStringLiteral("GroupTrack"), guid(11),
                                     xmlRelationship(QStringLiteral("modules"), {guid(13)}) + xmlRelationship(QStringLiteral("mixerGroup"), {guid(12)}))
                            + xmlObject(QStringLiteral("EventMixerGroup"), guid(12), xmlProperty(QStringLiteral("name"), QStringLiteral("Audio 1")))
                            + xmlObject(QStringLiteral("SingleSound"), guid(13),
                                     xmlProperty(QStringLiteral("volume"), QStringLiteral("-3")) + xmlRelationship(QStringLiteral("audioFile"), {guid(6)}))
                            + xmlObject(QStringLiteral("MixerInput"), guid(14), xmlRelationship(QStringLiteral("output"), {guid(4)}))));
    return files;
}

/// `files` with `from` replaced by `to` in the file at `path`.
void edit(QHash<QString, QByteArray> &files, const QString &path, const QString &from, const QString &to)
{
    QByteArray text = files.value(path);
    QVERIFY2(text.contains(from.toUtf8()), qPrintable(from));
    files.insert(path, text.replace(from.toUtf8(), to.toUtf8()));
}

const QString kWind = QStringLiteral("Sound/Metadata/Event/{00000000-0000-0000-0000-000000000010}.xml");

} // namespace

class TestFmodProject : public QObject {
    Q_OBJECT
private slots:
    void findsMetadataFolders()
    {
        const QString object = QStringLiteral("Audio/Game/Metadata/Event/{040b1306-39d4-4bec-9338-12d5ef1e5c49}.xml");
        QVERIFY(FmodProjects::isMetadataObjectPath(object));
        QVERIFY(FmodProjects::isMetadataObjectPath(QStringLiteral("Metadata/Bank/{12451a63-acad-49c9-9d14-b3936e7ca75d}.xml")));
        QVERIFY(!FmodProjects::isMetadataObjectPath(QStringLiteral("Audio/Metadata/Event/footstep.xml")));
        QVERIFY(!FmodProjects::isMetadataObjectPath(QStringLiteral("Docs/{040b1306-39d4-4bec-9338-12d5ef1e5c49}.xml")));

        const QStringList folders = FmodProjects::metadataFolders(
            {object, QStringLiteral("Other/Thing.fspro"), QStringLiteral("readme.md"), QStringLiteral("Audio/Game/Metadata/Workspace.xml")});
        QCOMPARE(folders, (QStringList{QStringLiteral("Audio/Game/Metadata"), QStringLiteral("Other/Metadata")}));
        QCOMPARE(FmodProjects::metadataFolderOf(QStringLiteral("Audio/Game/Metadata/Workspace.xml"), folders), QStringLiteral("Audio/Game/Metadata"));
        QCOMPARE(FmodProjects::metadataFolderOf(QStringLiteral("Audio/Game/Game.fspro"), folders), QStringLiteral("Audio/Game/Metadata"));
        QCOMPARE(FmodProjects::metadataFolderOf(QStringLiteral("Audio/Game/Assets/step.wav"), folders), QString());
        QCOMPARE(FmodProjects::metadataFolders({QStringLiteral("Top.fspro")}), QStringList{QStringLiteral("Metadata")});
    }

    void readsARealProject()
    {
        const QString folder = QFINDTESTDATA("data/fmod/now");
        QVERIFY(!folder.isEmpty());
        const FmodProject project = FmodProjects::parse(readFolder(folder, QStringLiteral("CervanFmod/")));
        QVERIFY(project.ok);
        QVERIFY(project.unreadable.isEmpty());
        QCOMPARE(project.model, QStringLiteral("Studio.02.03.00"));
        const FmodObject *walk = project.object(QStringLiteral("{54e7d43f-49a5-414b-a5be-f72dfd74d2a9}"));
        QVERIFY(walk);
        QVERIFY(walk->isTopLevel());
        QCOMPARE(walk->property(QStringLiteral("name")), QStringLiteral("SFX_Walk"));
        QVERIFY(FmodProjects::pathOf(project, walk->id).startsWith(QStringLiteral("event:/")));
        QVERIFY(FmodProjects::pathOf(project, walk->id).endsWith(QStringLiteral("/SFX_Walk")));
        // Its multi instrument hangs under its track, not straight under the event.
        const QString multi = QStringLiteral("{8fc91775-eb82-4956-bddd-0a06a0c9822a}");
        QVERIFY(project.object(multi));
        QCOMPARE(project.object(project.parents.value(multi))->className, QStringLiteral("GroupTrack"));
        QCOMPARE(FmodProjects::compare(project, project).things.size(), 0);
    }

    void namesRealHistory()
    {
        // The three event files as they were before the demo project's last saves.
        const QHash<QString, QByteArray> now = readFolder(QFINDTESTDATA("data/fmod/now"), QStringLiteral("CervanFmod/"));
        QHash<QString, QByteArray> before = now;
        const QHash<QString, QByteArray> old = readFolder(QFINDTESTDATA("data/fmod/before"), QStringLiteral("CervanFmod/Metadata/"));
        for (auto it = old.cbegin(); it != old.cend(); ++it) {
            QVERIFY(before.contains(it.key()));
            before.insert(it.key(), it.value());
        }
        const FmodChanges changes = FmodProjects::compare(FmodProjects::parse(before), FmodProjects::parse(now));
        QVERIFY(changes.ok);
        QCOMPARE(changes.things.size(), 3);
        for (const FmodThingChange &thing : changes.things) {
            QCOMPARE(thing.kind, FmodThingChange::Kind::Changed);
            QCOMPARE(thing.className, QStringLiteral("Event"));
            QVERIFY(thing.path.startsWith(QStringLiteral("event:/")));
            QVERIFY(!thing.details.isEmpty());
        }

        // Inside the SFX bank: the three events changed, nothing went in or out.
        const FmodBankChange sfx = FmodProjects::bankChanges(FmodProjects::parse(before), FmodProjects::parse(now), QStringLiteral("SFX"), changes);
        QVERIFY(sfx.found);
        QVERIFY(sfx.added.isEmpty() && sfx.removed.isEmpty());
        QCOMPARE(sfx.changed.size(), 3);
        QVERIFY(sfx.changed.contains(QStringLiteral("event:/SFX/SFX_CamelWalk")));
        QVERIFY(FmodProjects::bankChanges(FmodProjects::parse(before), FmodProjects::parse(now), QStringLiteral("Music"), changes).isEmpty());
        QVERIFY(!FmodProjects::bankChanges(FmodProjects::parse(before), FmodProjects::parse(now), QStringLiteral("Nope"), changes).found);

        // None of the banks holding those events were built again with them.
        const FmodProject nowProject = FmodProjects::parse(now);
        QCOMPARE(FmodProjects::banksNotBuilt(nowProject, changes, {}), QStringList{QStringLiteral("bank:/SFX")});
        QVERIFY(FmodProjects::banksNotBuilt(nowProject, changes, {QStringLiteral("Assets/FMOD/Desktop/SFX.bank")}).isEmpty());

        // "feat: FINAL COMMIT!" moved two automation points: 1 -> -8 and 0 -> -3.
        const FmodThingChange *final = nullptr;
        for (const FmodThingChange &thing : changes.things) {
            if (thing.id == QLatin1StringView("{c906e9bc-bc33-4824-9619-8aadac017c7d}"))
                final = &thing;
        }
        QVERIFY(final);
        QStringList moved;
        for (const FmodDetail &detail : final->details) {
            if (detail.what == FmodDetail::What::Setting && detail.name == QLatin1StringView("value"))
                moved.append(detail.before + QStringLiteral(">") + detail.now);
        }
        QVERIFY2(moved.contains(QStringLiteral("1>-8")) && moved.contains(QStringLiteral("0>-3")), qPrintable(moved.join(QLatin1Char(' '))));

        // "added camel walking sound" shortened a sound, gave it a fade-out and a distance.
        const FmodThingChange *camel = nullptr;
        for (const FmodThingChange &thing : changes.things) {
            if (thing.id == QLatin1StringView("{c3a52583-38e8-4c2c-b751-ed6db7b4c6cf}"))
                camel = &thing;
        }
        QVERIFY(camel);
        const FmodDetail *length = settingOf(*camel, QStringLiteral("length"));
        QVERIFY(length);
        QCOMPARE(FmodProjects::valueText(length->before), QStringLiteral("0.784646"));
        QCOMPARE(length->now, QStringLiteral("0.37"));
        QCOMPARE(length->part.className, QStringLiteral("SingleSound"));
        QCOMPARE(length->part.name, QStringLiteral("SFX_CamelWalk.wav"));
        const FmodDetail *distance = settingOf(*camel, QStringLiteral("maximumDistance"));
        QVERIFY(distance);
        QVERIFY(distance->before.isEmpty()); // Studio's default, not written
        QCOMPARE(distance->now, QStringLiteral("200"));
        bool fadeAdded = false;
        for (const FmodDetail &detail : camel->details) {
            QVERIFY2(detail.part.className != QLatin1StringView("AutomationPoint") || detail.what != FmodDetail::What::PartAdded,
                     "a new fade's own points are part of it, not listed again");
            fadeAdded |= detail.what == FmodDetail::What::PartAdded && detail.part.className == QLatin1StringView("FadeCurve");
        }
        QVERIFY(fadeAdded);
    }

    void namesThingsByTheirPlace()
    {
        const FmodProject project = FmodProjects::parse(smallProject());
        QVERIFY(project.ok);
        QCOMPARE(FmodProjects::pathOf(project, guid(10)), QStringLiteral("event:/Ambience/Wind"));
        QCOMPARE(FmodProjects::pathOf(project, guid(4)), QStringLiteral("bus:/SFX"));
        QCOMPARE(FmodProjects::pathOf(project, guid(6)), QStringLiteral("wind/gust.wav"));
        QCOMPARE(FmodProjects::partOf(project, guid(11)).name, QStringLiteral("Audio 1"));
        QCOMPARE(FmodProjects::partOf(project, guid(13)).name, QStringLiteral("gust.wav"));
        QCOMPARE(project.parents.value(guid(13)), guid(11));
    }

    void findsSettingsRoutingAndRenames()
    {
        const QHash<QString, QByteArray> before = smallProject();
        QHash<QString, QByteArray> now = before;
        edit(now, kWind, xmlProperty(QStringLiteral("volume"), QStringLiteral("-3")), xmlProperty(QStringLiteral("volume"), QStringLiteral("-6")));
        edit(now, kWind, xmlRelationship(QStringLiteral("output"), {guid(4)}), xmlRelationship(QStringLiteral("output"), {guid(5)}));
        edit(now, kWind, xmlProperty(QStringLiteral("name"), QStringLiteral("Wind")), xmlProperty(QStringLiteral("name"), QStringLiteral("Gale")));

        const FmodChanges changes = FmodProjects::compare(FmodProjects::parse(before), FmodProjects::parse(now));
        QCOMPARE(changes.things.size(), 1);
        const FmodThingChange &wind = changes.things.first();
        QCOMPARE(wind.path, QStringLiteral("event:/Ambience/Gale"));
        QCOMPARE(wind.beforePath, QStringLiteral("event:/Ambience/Wind"));
        const FmodDetail *volume = settingOf(wind, QStringLiteral("volume"));
        QVERIFY(volume);
        QCOMPARE(volume->before, QStringLiteral("-3"));
        QCOMPARE(volume->now, QStringLiteral("-6"));
        QCOMPARE(volume->where, (QList<FmodPart>{FmodPart{QStringLiteral("GroupTrack"), QStringLiteral("Audio 1"), {}}}));
        QCOMPARE(volume->part.name, QStringLiteral("gust.wav"));
        const FmodDetail *output = settingOf(wind, QStringLiteral("output"));
        QVERIFY(output);
        QCOMPARE(output->before, QStringLiteral("bus:/SFX"));
        QCOMPARE(output->now, QStringLiteral("bus:/Music"));
    }

    void findsAddedRemovedAndMovedThings()
    {
        const QHash<QString, QByteArray> before = smallProject();
        QHash<QString, QByteArray> now = before;
        const QString musicBus = QStringLiteral("Sound/Metadata/Group/") + guid(5) + QStringLiteral(".xml");
        now.remove(musicBus);
        now.insert(QStringLiteral("Sound/Metadata/Bank/") + guid(20) + QStringLiteral(".xml"),
                   objectFile(xmlObject(QStringLiteral("Bank"), guid(20), xmlProperty(QStringLiteral("name"), QStringLiteral("Ambience")))));
        // The SFX bus moves under a new Music bus.
        now.insert(QStringLiteral("Sound/Metadata/Group/") + guid(21) + QStringLiteral(".xml"),
                   objectFile(xmlObject(QStringLiteral("MixerGroup"), guid(21),
                                     xmlProperty(QStringLiteral("name"), QStringLiteral("World")) + xmlRelationship(QStringLiteral("output"), {guid(3)}))));
        edit(now, QStringLiteral("Sound/Metadata/Group/") + guid(4) + QStringLiteral(".xml"),
             xmlRelationship(QStringLiteral("output"), {guid(3)}), xmlRelationship(QStringLiteral("output"), {guid(21)}));

        const FmodChanges changes = FmodProjects::compare(FmodProjects::parse(before), FmodProjects::parse(now));
        const FmodThingChange *music = thingAt(changes, QStringLiteral("bus:/Music"));
        QVERIFY(music);
        QCOMPARE(music->kind, FmodThingChange::Kind::Removed);
        const FmodThingChange *bank = thingAt(changes, QStringLiteral("bank:/Ambience"));
        QVERIFY(bank);
        QCOMPARE(bank->kind, FmodThingChange::Kind::Added);
        const FmodThingChange *sfx = thingAt(changes, QStringLiteral("bus:/World/SFX"));
        QVERIFY(sfx);
        QCOMPARE(sfx->kind, FmodThingChange::Kind::Changed);
        QCOMPARE(sfx->beforePath, QStringLiteral("bus:/SFX"));
        QVERIFY(sfx->details.isEmpty()); // where it sits shows as its path, not as a changed link
        // The event routed to the SFX bus names it by its new place.
        QVERIFY(!thingAt(changes, QStringLiteral("event:/Ambience/Wind")));
        // Studio's browser order: buses before banks.
        QVERIFY(sfx < bank && music < bank);
    }

    void findsPartsAddedRemovedAndReordered()
    {
        const QHash<QString, QByteArray> before = smallProject();
        QHash<QString, QByteArray> now = before;
        // A second instrument on the track, then the two swapped.
        const QString second = xmlObject(QStringLiteral("SingleSound"), guid(15), xmlRelationship(QStringLiteral("audioFile"), {guid(6)}));
        edit(now, kWind, xmlRelationship(QStringLiteral("modules"), {guid(13)}), xmlRelationship(QStringLiteral("modules"), {guid(13), guid(15)}));
        edit(now, kWind, QStringLiteral("</objects>"), second + QStringLiteral("</objects>"));
        FmodChanges changes = FmodProjects::compare(FmodProjects::parse(before), FmodProjects::parse(now));
        QCOMPARE(changes.things.size(), 1);
        QCOMPARE(changes.things.first().details.size(), 1);
        const FmodDetail added = changes.things.first().details.first();
        QCOMPARE(added.what, FmodDetail::What::PartAdded);
        QCOMPARE(added.part.className, QStringLiteral("SingleSound"));
        QCOMPARE(added.where.size(), 1);

        QHash<QString, QByteArray> swapped = now;
        edit(swapped, kWind, xmlRelationship(QStringLiteral("modules"), {guid(13), guid(15)}), xmlRelationship(QStringLiteral("modules"), {guid(15), guid(13)}));
        changes = FmodProjects::compare(FmodProjects::parse(now), FmodProjects::parse(swapped));
        QCOMPARE(changes.things.size(), 1);
        QCOMPARE(changes.things.first().details.size(), 1);
        QCOMPARE(changes.things.first().details.first().what, FmodDetail::What::Reordered);
        QCOMPARE(changes.things.first().details.first().part.name, QStringLiteral("Audio 1"));

        changes = FmodProjects::compare(FmodProjects::parse(now), FmodProjects::parse(before));
        QCOMPARE(changes.things.first().details.first().what, FmodDetail::What::PartRemoved);
    }

    void findsWhatWentIntoABank()
    {
        QHash<QString, QByteArray> before = smallProject();
        before.insert(QStringLiteral("Sound/Metadata/Bank/") + guid(30) + QStringLiteral(".xml"),
                      objectFile(xmlObject(QStringLiteral("Bank"), guid(30), xmlProperty(QStringLiteral("name"), QStringLiteral("Weather")))));
        QHash<QString, QByteArray> now = before;
        // The wind goes into the Weather bank, and its sound file is swapped for a new take.
        edit(now, kWind, xmlRelationship(QStringLiteral("folder"), {guid(1)}),
             xmlRelationship(QStringLiteral("folder"), {guid(1)}) + xmlRelationship(QStringLiteral("banks"), {guid(30)}));
        edit(now, QStringLiteral("Sound/Metadata/AudioFile/") + guid(6) + QStringLiteral(".xml"), QStringLiteral("wind/gust.wav"), QStringLiteral("wind/gust2.wav"));
        const FmodProject was = FmodProjects::parse(before);
        const FmodProject is = FmodProjects::parse(now);
        const FmodBankChange bank = FmodProjects::bankChanges(was, is, QStringLiteral("Weather"), FmodProjects::compare(was, is));
        QCOMPARE(bank.added, QStringList{QStringLiteral("event:/Ambience/Wind")});
        QVERIFY(bank.changed.isEmpty()); // new in the bank, so not listed again as changed
        QCOMPARE(bank.soundsChanged, QStringList{QStringLiteral("wind/gust2.wav")});
        const FmodBankChange back = FmodProjects::bankChanges(is, was, QStringLiteral("Weather"), FmodProjects::compare(is, was));
        QCOMPARE(back.removed, QStringList{QStringLiteral("event:/Ambience/Wind")});
    }

    void keepsUnreadableFilesOut()
    {
        QHash<QString, QByteArray> files = smallProject();
        files.insert(QStringLiteral("Sound/Metadata/Event/{00000000-0000-0000-0000-000000000099}.xml"), QByteArray("not xml <"));
        files.insert(QStringLiteral("Sound/Metadata/.DS_Store"), QByteArray("\0\0\0\1Bud1"));
        const FmodProject project = FmodProjects::parse(files);
        QVERIFY(project.ok);
        QCOMPARE(project.unreadable.size(), 1);
        QCOMPARE(FmodProjects::pathOf(project, guid(10)), QStringLiteral("event:/Ambience/Wind"));
        QVERIFY(FmodProjects::parse({}).ok); // a side with no project yet
    }

    void findsTheEventsAFilePlays()
    {
        const QString folder = QFINDTESTDATA("data/fmod/now");
        const FmodProject project = FmodProjects::parse(readFolder(folder, QStringLiteral("CervanFmod/")));
        QCOMPARE(FmodProjects::eventsUsing(project, QStringLiteral("SFX_CamelWalk.wav")), QStringList{QStringLiteral("event:/SFX/SFX_CamelWalk")});
        QVERIFY(FmodProjects::eventsUsing(project, QStringLiteral("nothing.wav")).isEmpty());

        // On disk: a file in Assets/ of a folder with an .fspro and Metadata.
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString root = dir.filePath(QStringLiteral("Ses projesi"));
        QVERIFY(QDir().mkpath(root + QStringLiteral("/Metadata/Event")));
        QVERIFY(QDir().mkpath(root + QStringLiteral("/Assets/Yürüyüş")));
        QFile(root + QStringLiteral("/Ses.fspro")).open(QIODevice::WriteOnly);
        const QString wav = root + QStringLiteral("/Assets/Yürüyüş/adım.wav");
        QFile(wav).open(QIODevice::WriteOnly);
        const auto found = FmodProjects::assetOnDisk(wav);
        QCOMPARE(found.first, QDir(root).absolutePath());
        QCOMPARE(found.second, QStringLiteral("Yürüyüş/adım.wav"));
        QVERIFY(FmodProjects::assetOnDisk(dir.filePath(QStringLiteral("loose.wav"))).first.isEmpty());
        QVERIFY(FmodProjects::readOnDisk(root).ok);
    }

    void findsTheBankABuiltFileCameFrom()
    {
        const FmodProject project = FmodProjects::parse(readFolder(QFINDTESTDATA("data/fmod/now"), QStringLiteral("CervanFmod/")));
        QCOMPARE(FmodProjects::platformFolders(project), QStringList{QStringLiteral("Desktop")});
        QCOMPARE(FmodProjects::builtBanksFolder(project, QStringLiteral("/game/CervanFmod")), QStringLiteral("/game/Assets/FMOD"));
        QCOMPARE(FmodProjects::bankNameOfFile(QStringLiteral("SFX.assets.bank")), QStringLiteral("SFX"));
        QCOMPARE(FmodProjects::bankNameOfFile(QStringLiteral("Master.strings.bank")), QStringLiteral("Master"));
        QCOMPARE(FmodProjects::bankNameOfFile(QStringLiteral("SFX.bank.meta")), QString());
        const QString sfx = FmodProjects::bankNamed(project, QStringLiteral("SFX"));
        QCOMPARE(FmodProjects::pathOf(project, sfx), QStringLiteral("bank:/SFX"));
        const QStringList events = FmodProjects::eventsInBank(project, sfx);
        QVERIFY(events.contains(QStringLiteral("event:/SFX/SFX_CamelWalk")));
        QVERIFY(!events.contains(QStringLiteral("event:/Ambient/A_Wind")));
        QVERIFY(FmodProjects::banksOf(project, QStringLiteral("{c3a52583-38e8-4c2c-b751-ed6db7b4c6cf}")).contains(sfx));

        // On disk: the Unity way, banks built into ../Assets/FMOD/Desktop beside the FMOD project.
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString root = dir.filePath(QStringLiteral("Oyun"));
        const QString source = QFINDTESTDATA("data/fmod/now");
        QDirIterator it(source, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            const QString from = it.next();
            const QString to = root + QStringLiteral("/CervanFmod/") + QDir(source).relativeFilePath(from);
            QVERIFY(QDir().mkpath(QFileInfo(to).absolutePath()));
            QVERIFY(QFile::copy(from, to));
        }
        QVERIFY(QDir().mkpath(root + QStringLiteral("/Assets/FMOD/Desktop")));
        const QString built = root + QStringLiteral("/Assets/FMOD/Desktop/SFX.assets.bank");
        QFile(built).open(QIODevice::WriteOnly);
        const FmodBuiltBank bank = FmodProjects::builtBankOnDisk(built, root);
        QCOMPARE(QDir(bank.projectFolder).dirName(), QStringLiteral("CervanFmod"));
        QCOMPARE(bank.bankPath, QStringLiteral("bank:/SFX"));
        QCOMPARE(bank.events, events);
        const FmodBuiltBank strings = FmodProjects::builtBankOnDisk(root + QStringLiteral("/Assets/FMOD/Desktop/Master.strings.bank"), root);
        QCOMPARE(strings.bankPath, QStringLiteral("bank:/Master"));
        QVERIFY(FmodProjects::builtBankOnDisk(root + QStringLiteral("/Elsewhere/SFX.bank"), root).projectFolder.isEmpty());
    }

    void speaksStudiosLanguage()
    {
        StudioReply reply = StudioLink::parseReply("out(): playing\r\n\r\n");
        QVERIFY(reply.ok);
        QCOMPARE(reply.text, QStringLiteral("playing"));
        reply = StudioLink::parseReply("error(): ReferenceError: 'x' is not defined\r\n");
        QVERIFY(!reply.ok);
        QCOMPARE(reply.text, QStringLiteral("ReferenceError: 'x' is not defined"));
        QCOMPARE(StudioLink::jsString(QStringLiteral("a\"b\\c")), QStringLiteral("\"a\\\"b\\\\c\""));
        const QString play = StudioLink::playScript(QStringLiteral("{c3a52583-38e8-4c2c-b751-ed6db7b4c6cf}"));
        QVERIFY(play.contains(QStringLiteral("lookup(\"{c3a52583-38e8-4c2c-b751-ed6db7b4c6cf}\")")));
        QVERIFY(!play.contains(QLatin1Char('\n')));
        // A quote inside a value stays inside the string.
        QVERIFY(StudioLink::playScript(QStringLiteral("\"); evil(); (\"")).contains(QStringLiteral("lookup(\"\\\"); evil(); (\\\"\")")));
        QCOMPARE(StudioLink::newestFirst({QStringLiteral("/A/FMOD Studio 2.02.20.app"), QStringLiteral("/A/FMOD Studio 2.03.12.app"),
                                          QStringLiteral("/A/FMOD Studio.app")}).first(),
                 QStringLiteral("/A/FMOD Studio 2.03.12.app"));
    }

    void keepsOnlyTheLatestCopies()
    {
        const QDateTime now = QDateTime::currentDateTimeUtc();
        QHash<QString, QDateTime> used;
        for (int i = 0; i < 8; ++i)
            used.insert(QStringLiteral("copy%1").arg(i), now.addSecs(-60 * i));
        QStringList gone = FmodProjects::copiesToForget(used, 5);
        gone.sort();
        QCOMPARE(gone, (QStringList{QStringLiteral("copy5"), QStringLiteral("copy6"), QStringLiteral("copy7")}));
        // The one Studio has open stays, however old.
        gone = FmodProjects::copiesToForget(used, 5, QStringLiteral("copy7"));
        QVERIFY(!gone.contains(QStringLiteral("copy7")));
        QCOMPARE(gone.size(), 3);
        QVERIFY(FmodProjects::copiesToForget(used, 10).isEmpty());
    }

    void writesValuesShort()
    {
        QCOMPARE(FmodProjects::valueText(QStringLiteral("0.28699999999999998")), QStringLiteral("0.287"));
        QCOMPARE(FmodProjects::valueText(QStringLiteral("-2.20000005")), QStringLiteral("-2.2"));
        QCOMPARE(FmodProjects::valueText(QStringLiteral("48")), QStringLiteral("48"));
        QCOMPARE(FmodProjects::valueText(QStringLiteral("Blue")), QStringLiteral("Blue"));
        QCOMPARE(FmodProjects::valueText(QStringLiteral("{c2fa5035-ad5e-41ea-a670-6096ca698caa}")),
                 QStringLiteral("{c2fa5035-ad5e-41ea-a670-6096ca698caa}"));
    }
};

QTEST_GUILESS_MAIN(TestFmodProject)
#include "tst_fmodproject.moc"
