#include "core/preview/FmodProject.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>
#include <QXmlStreamReader>

#include <algorithm>

namespace gitease::core {
namespace {

const QLatin1StringView kMetadata("Metadata");

/// "<project>/Metadata/<Class>/{guid}.xml", the shape of every object file Studio writes.
const QRegularExpression &objectPathPattern()
{
    static const QRegularExpression pattern(
        QStringLiteral("(?:^|/)Metadata/[A-Za-z]+/\\{[0-9A-Fa-f]{8}-[0-9A-Fa-f]{4}-[0-9A-Fa-f]{4}-[0-9A-Fa-f]{4}-[0-9A-Fa-f]{12}\\}\\.xml$"));
    return pattern;
}

/// The folder `path` is in, empty for the repository's top.
QString folderOf(const QString &path)
{
    const qsizetype slash = path.lastIndexOf(QLatin1Char('/'));
    return slash < 0 ? QString() : path.left(slash);
}

/// `folder` joined with `name`.
QString joined(const QString &folder, QLatin1StringView name)
{
    return folder.isEmpty() ? QString(name) : folder + QLatin1Char('/') + name;
}

/// The text inside the element the reader is on, or empty when it holds none.
QString elementText(QXmlStreamReader &reader)
{
    return reader.readElementText(QXmlStreamReader::SkipChildElements);
}

/// Reads one Metadata file into `project`. False when it is not FMOD's XML.
bool readFile(const QString &file, const QByteArray &text, FmodProject &project)
{
    QXmlStreamReader reader(text);
    if (!reader.readNextStartElement() || reader.name() != QLatin1StringView("objects"))
        return false;
    if (project.model.isEmpty())
        project.model = reader.attributes().value(QLatin1StringView("serializationModel")).toString();

    QList<FmodObject> objects;
    while (reader.readNextStartElement()) {
        if (reader.name() != QLatin1StringView("object")) {
            reader.skipCurrentElement();
            continue;
        }
        FmodObject object;
        object.id = reader.attributes().value(QLatin1StringView("id")).toString();
        object.className = reader.attributes().value(QLatin1StringView("class")).toString();
        object.file = file;
        while (reader.readNextStartElement()) {
            const QString name = reader.attributes().value(QLatin1StringView("name")).toString();
            if (reader.name() == QLatin1StringView("property")) {
                QString value;
                while (reader.readNextStartElement()) {
                    if (reader.name() == QLatin1StringView("value"))
                        value = elementText(reader);
                    else
                        reader.skipCurrentElement();
                }
                object.properties.append({name, value});
            } else if (reader.name() == QLatin1StringView("relationship")) {
                QStringList destinations;
                while (reader.readNextStartElement()) {
                    if (reader.name() == QLatin1StringView("destination"))
                        destinations.append(elementText(reader));
                    else
                        reader.skipCurrentElement();
                }
                object.relationships.append({name, destinations});
            } else {
                reader.skipCurrentElement();
            }
        }
        if (!object.id.isEmpty())
            objects.append(std::move(object));
    }
    if (reader.hasError())
        return false;
    if (objects.isEmpty())
        return true;

    // The file's first object is the thing; the rest hang under it along the relationships.
    const QString owner = objects.first().id;
    QHash<QString, const FmodObject *> inFile;
    int order = 0;
    for (FmodObject &object : objects) {
        object.owner = owner;
        object.order = order++;
        inFile.insert(object.id, &object);
    }
    QHash<QString, QString> parents;
    QSet<QString> reached{owner};
    QList<QString> queue{owner};
    for (qsizetype i = 0; i < queue.size(); ++i) {
        const FmodObject *object = inFile.value(queue.at(i));
        for (const auto &relationship : object->relationships) {
            for (const QString &target : relationship.second) {
                if (!inFile.contains(target) || reached.contains(target))
                    continue;
                reached.insert(target);
                parents.insert(target, object->id);
                queue.append(target);
            }
        }
    }
    for (FmodObject &object : objects) {
        if (object.id != owner)
            project.parents.insert(object.id, parents.value(object.id, owner));
        project.objects.insert(object.id, std::move(object));
    }
    return true;
}

/// The browser prefix of a top-level thing of class `className`, or empty.
QString prefixOf(const QString &className)
{
    static const QHash<QString, QString> prefixes{
        {QStringLiteral("Event"), QStringLiteral("event:/")},
        {QStringLiteral("EventFolder"), QStringLiteral("event:/")},
        {QStringLiteral("MasterEventFolder"), QStringLiteral("event:/")},
        {QStringLiteral("MixerGroup"), QStringLiteral("bus:/")},
        {QStringLiteral("MixerReturn"), QStringLiteral("bus:/")},
        {QStringLiteral("MixerMaster"), QStringLiteral("bus:/")},
        {QStringLiteral("MixerVCA"), QStringLiteral("vca:/")},
        {QStringLiteral("Snapshot"), QStringLiteral("snapshot:/")},
        {QStringLiteral("SnapshotGroup"), QStringLiteral("snapshot:/")},
        {QStringLiteral("Bank"), QStringLiteral("bank:/")},
        {QStringLiteral("BankFolder"), QStringLiteral("bank:/")},
        {QStringLiteral("MasterBankFolder"), QStringLiteral("bank:/")},
        {QStringLiteral("ParameterPreset"), QStringLiteral("parameter:/")},
        {QStringLiteral("ParameterPresetFolder"), QStringLiteral("parameter:/")},
        {QStringLiteral("MasterParameterPresetFolder"), QStringLiteral("parameter:/")},
    };
    return prefixes.value(className);
}

/// Where a kind of thing comes in the change list, Studio's browser tabs in order.
int rankOf(const QString &className)
{
    static const QHash<QString, int> ranks{
        {QStringLiteral("Event"), 0},          {QStringLiteral("EventFolder"), 1},
        {QStringLiteral("MixerGroup"), 2},     {QStringLiteral("MixerReturn"), 2},
        {QStringLiteral("MixerMaster"), 2},    {QStringLiteral("MixerVCA"), 2},
        {QStringLiteral("Snapshot"), 3},       {QStringLiteral("SnapshotGroup"), 3},
        {QStringLiteral("Bank"), 4},           {QStringLiteral("BankFolder"), 4},
        {QStringLiteral("ParameterPreset"), 5}, {QStringLiteral("ParameterPresetFolder"), 5},
        {QStringLiteral("AudioFile"), 6},
    };
    return ranks.value(className, 7);
}

/// Whether the folder chain of a thing stops at `object`: Studio's own top folders and the master bus.
bool isRootFolder(const FmodObject &object)
{
    return object.className.startsWith(QLatin1StringView("Master")) || object.className == QLatin1StringView("MixerMaster");
}

/// The relationship that puts a thing of class `className` inside its folder or bus.
QString containerRelationship(const QString &className)
{
    if (className == QLatin1StringView("MixerGroup") || className == QLatin1StringView("MixerReturn"))
        return QStringLiteral("output");
    return QStringLiteral("folder");
}

/// How the change list names `id` when it is linked to: a thing's path, or a part's name.
QString labelOf(const FmodProject &project, const QString &id)
{
    const FmodObject *object = project.object(id);
    if (!object)
        return id;
    if (object->isTopLevel())
        return FmodProjects::pathOf(project, id);
    const FmodPart part = FmodProjects::partOf(project, id);
    return part.name.isEmpty() ? part.className : part.name;
}

/// The parts from the thing that owns `id` down to `id` itself, plumbing left out. The thing itself
/// is not among them.
QList<FmodPart> chainOf(const FmodProject &project, const QString &id)
{
    QList<FmodPart> chain;
    QString at = id;
    for (int guard = 0; guard < 64 && project.parents.contains(at); ++guard) {
        const FmodObject *object = project.object(at);
        if (object && !FmodProjects::isPlumbing(object->className))
            chain.prepend(FmodProjects::partOf(project, at));
        at = project.parents.value(at);
    }
    return chain;
}

/// Puts `id`'s place in `detail`: the part it is (none when it is the thing or plumbing at its top)
/// and the parts above it.
void place(FmodDetail &detail, const FmodProject &project, const QString &id)
{
    QList<FmodPart> chain = chainOf(project, id);
    const FmodObject *object = project.object(id);
    const bool ownPart = object && !object->isTopLevel() && !FmodProjects::isPlumbing(object->className);
    if (ownPart && !chain.isEmpty())
        detail.part = chain.takeLast();
    // A track's mixer strip carries the track's name; "Audio 1 › Audio 1" says it twice.
    if (!chain.isEmpty() && !detail.part.name.isEmpty() && chain.last().name == detail.part.name)
        chain.removeLast();
    detail.where = chain;
}

/// The names of `object`'s properties and relationships, in the order they are written.
template<typename List> QStringList namesIn(const List &list)
{
    QStringList names;
    for (const auto &entry : list)
        names.append(entry.first);
    return names;
}

/// `a` followed by what `b` has and `a` lacks.
QStringList unionOf(const QStringList &a, const QStringList &b)
{
    QStringList all = a;
    for (const QString &name : b) {
        if (!all.contains(name))
            all.append(name);
    }
    return all;
}

/// The differences in settings and links of one object present on both sides, owned by `owner`.
void compareObject(const FmodProject &before, const FmodProject &now, const FmodObject &was, const FmodObject &is,
                   const QSet<QString> &owned, QList<FmodDetail> &details)
{
    const auto newDetail = [&](FmodDetail::What what, const QString &name, const QString &from, const QString &to) {
        FmodDetail detail;
        detail.what = what;
        detail.name = name;
        detail.before = from;
        detail.now = to;
        place(detail, now, is.id);
        details.append(detail);
    };

    if (!is.isTopLevel() && was.property(QStringLiteral("name")) != is.property(QStringLiteral("name")))
        newDetail(FmodDetail::What::Renamed, QStringLiteral("name"), was.property(QStringLiteral("name")), is.property(QStringLiteral("name")));
    for (const QString &name : unionOf(namesIn(was.properties), namesIn(is.properties))) {
        if (name == QLatin1StringView("name"))
            continue;
        const QString from = was.property(name);
        const QString to = is.property(name);
        if (from != to)
            newDetail(FmodDetail::What::Setting, name, from, to);
    }

    const QString container = is.isTopLevel() ? containerRelationship(is.className) : QString();
    for (const QString &name : unionOf(namesIn(was.relationships), namesIn(is.relationships))) {
        if (name == container)
            continue; // where it sits shows as its path
        const QStringList from = was.relationship(name);
        const QStringList to = is.relationship(name);
        if (from == to)
            continue;
        QStringList fromOutside;
        QStringList toOutside;
        for (const QString &id : from) {
            if (!owned.contains(id))
                fromOutside.append(id);
        }
        for (const QString &id : to) {
            if (!owned.contains(id))
                toOutside.append(id);
        }
        QStringList gone;
        QStringList added;
        for (const QString &id : fromOutside) {
            if (!toOutside.contains(id))
                gone.append(id);
        }
        for (const QString &id : toOutside) {
            if (!fromOutside.contains(id))
                added.append(id);
        }
        if (gone.isEmpty() && added.isEmpty()) {
            // Only parts came and went (listed on their own), or the same things moved around.
            if (QSet<QString>(from.begin(), from.end()) == QSet<QString>(to.begin(), to.end()))
                newDetail(FmodDetail::What::Reordered, name, {}, {});
            continue;
        }
        if (gone.size() <= 1 && added.size() <= 1 && fromOutside.size() <= 1 && toOutside.size() <= 1) {
            newDetail(FmodDetail::What::Setting, name, gone.isEmpty() ? QString() : labelOf(before, gone.first()),
                      added.isEmpty() ? QString() : labelOf(now, added.first()));
            details.last().link = true;
            continue;
        }
        for (const QString &id : gone)
            newDetail(FmodDetail::What::LinkRemoved, name, labelOf(before, id), {});
        for (const QString &id : added)
            newDetail(FmodDetail::What::LinkAdded, name, {}, labelOf(now, id));
    }
}

/// What changed inside the thing `id`, present on both sides.
QList<FmodDetail> compareThing(const FmodProject &before, const FmodProject &now, const QString &id)
{
    QStringList ownedBefore;
    QStringList ownedNow;
    for (const FmodObject &object : before.objects) {
        if (object.owner == id)
            ownedBefore.append(object.id);
    }
    for (const FmodObject &object : now.objects) {
        if (object.owner == id)
            ownedNow.append(object.id);
    }
    // Hash order is no order; the file's order is the one Studio shows parts in.
    const auto byFileOrder = [](const FmodProject &project, QStringList &ids) {
        std::sort(ids.begin(), ids.end(), [&](const QString &a, const QString &b) {
            return project.object(a)->order < project.object(b)->order;
        });
    };
    byFileOrder(before, ownedBefore);
    byFileOrder(now, ownedNow);
    QSet<QString> owned(ownedBefore.begin(), ownedBefore.end());
    owned.unite(QSet<QString>(ownedNow.begin(), ownedNow.end()));

    QList<FmodDetail> details;
    for (const QString &part : std::as_const(ownedNow)) {
        if (before.objects.contains(part))
            continue;
        const QString parent = now.parents.value(part);
        if (!before.objects.contains(parent))
            continue; // inside a part that is new itself
        const FmodObject *object = now.object(part);
        if (FmodProjects::isPlumbing(object->className))
            continue;
        FmodDetail detail;
        detail.what = FmodDetail::What::PartAdded;
        place(detail, now, part);
        details.append(detail);
    }
    for (const QString &part : std::as_const(ownedBefore)) {
        if (now.objects.contains(part))
            continue;
        const QString parent = before.parents.value(part);
        if (!now.objects.contains(parent))
            continue;
        const FmodObject *object = before.object(part);
        if (FmodProjects::isPlumbing(object->className))
            continue;
        FmodDetail detail;
        detail.what = FmodDetail::What::PartRemoved;
        place(detail, before, part);
        details.append(detail);
    }
    QStringList both;
    both.append(id);
    for (const QString &part : std::as_const(ownedNow)) {
        if (part != id && before.objects.contains(part))
            both.append(part);
    }
    for (const QString &part : std::as_const(both))
        compareObject(before, now, *before.object(part), *now.object(part), owned, details);
    return details;
}

} // namespace

QString FmodObject::property(const QString &name) const
{
    for (const auto &entry : properties) {
        if (entry.first == name)
            return entry.second;
    }
    return {};
}

bool FmodObject::hasProperty(const QString &name) const
{
    return std::any_of(properties.begin(), properties.end(), [&](const auto &entry) { return entry.first == name; });
}

QStringList FmodObject::relationship(const QString &name) const
{
    for (const auto &entry : relationships) {
        if (entry.first == name)
            return entry.second;
    }
    return {};
}

const FmodObject *FmodProject::object(const QString &id) const
{
    const auto it = objects.constFind(id);
    return it == objects.cend() ? nullptr : &*it;
}

bool FmodProjects::isMetadataObjectPath(const QString &path)
{
    return objectPathPattern().match(path).hasMatch();
}

QStringList FmodProjects::metadataFolders(const QStringList &paths)
{
    QStringList folders;
    const auto add = [&folders](const QString &folder) {
        if (!folders.contains(folder))
            folders.append(folder);
    };
    for (const QString &path : paths) {
        if (isMetadataObjectPath(path))
            add(folderOf(folderOf(path)));
        else if (path.endsWith(QLatin1StringView(".fspro"), Qt::CaseInsensitive))
            add(joined(folderOf(path), kMetadata));
    }
    std::sort(folders.begin(), folders.end());
    return folders;
}

QString FmodProjects::metadataFolderOf(const QString &path, const QStringList &folders)
{
    for (const QString &folder : folders) {
        if (path.startsWith(folder + QLatin1Char('/')))
            return folder;
        if (path.endsWith(QLatin1StringView(".fspro"), Qt::CaseInsensitive) && joined(folderOf(path), kMetadata) == folder)
            return folder;
    }
    return {};
}

FmodProject FmodProjects::parse(const QHash<QString, QByteArray> &files)
{
    FmodProject project;
    QStringList paths = files.keys();
    std::sort(paths.begin(), paths.end()); // the same model and parents whatever the hash order
    for (const QString &path : std::as_const(paths)) {
        if (!path.endsWith(QLatin1StringView(".xml"), Qt::CaseInsensitive))
            continue; // the computer's own files (.DS_Store, Thumbs.db) are not Studio's
        if (!readFile(path, files.value(path), project))
            project.unreadable.append(path);
    }
    project.ok = project.unreadable.isEmpty() || !project.objects.isEmpty();
    return project;
}

QString FmodProjects::pathOf(const FmodProject &project, const QString &id)
{
    const FmodObject *object = project.object(id);
    if (!object)
        return {};
    if (object->className == QLatin1StringView("AudioFile"))
        return object->property(QStringLiteral("assetPath"));
    const QString prefix = prefixOf(object->className);
    if (prefix.isEmpty()) {
        const QString name = object->property(QStringLiteral("name"));
        return name.isEmpty() ? object->className : name;
    }
    QStringList names;
    const FmodObject *at = object;
    for (int guard = 0; at && !isRootFolder(*at) && guard < 64; ++guard) {
        names.prepend(at->property(QStringLiteral("name")));
        const QStringList up = at->relationship(containerRelationship(at->className));
        at = up.isEmpty() ? nullptr : project.object(up.first());
    }
    return prefix + names.join(QLatin1Char('/'));
}

FmodPart FmodProjects::partOf(const FmodProject &project, const QString &id)
{
    const FmodObject *object = project.object(id);
    if (!object)
        return {};
    FmodPart part;
    part.className = object->className;
    part.name = object->property(QStringLiteral("name"));
    if (part.name.isEmpty()) {
        // A track shows the name of its mixer strip; an instrument the file it plays.
        const QStringList strip = object->relationship(QStringLiteral("mixerGroup"));
        const QStringList audio = object->relationship(QStringLiteral("audioFile"));
        if (const FmodObject *group = strip.isEmpty() ? nullptr : project.object(strip.first()))
            part.name = group->property(QStringLiteral("name"));
        else if (const FmodObject *file = audio.isEmpty() ? nullptr : project.object(audio.first()))
            part.name = file->property(QStringLiteral("assetPath")).section(QLatin1Char('/'), -1);
    }
    part.about = object->property(QStringLiteral("nameOfPropertyBeingModulated"));
    if (part.about.isEmpty())
        part.about = object->property(QStringLiteral("nameOfPropertyBeingAutomated"));
    return part;
}

FmodChanges FmodProjects::compare(const FmodProject &before, const FmodProject &now)
{
    FmodChanges changes;
    changes.ok = before.ok && now.ok;
    changes.model = now.model.isEmpty() ? before.model : now.model;
    changes.unreadable = before.unreadable;
    for (const QString &file : now.unreadable) {
        if (!changes.unreadable.contains(file))
            changes.unreadable.append(file);
    }

    QStringList things;
    for (const FmodObject &object : now.objects) {
        if (object.isTopLevel())
            things.append(object.id);
    }
    for (const FmodObject &object : before.objects) {
        if (object.isTopLevel() && !now.objects.contains(object.id))
            things.append(object.id);
    }

    for (const QString &id : std::as_const(things)) {
        const FmodObject *was = before.object(id);
        const FmodObject *is = now.object(id);
        FmodThingChange change;
        change.id = id;
        change.className = (is ? is : was)->className;
        change.path = is ? pathOf(now, id) : pathOf(before, id);
        if (!was) {
            change.kind = FmodThingChange::Kind::Added;
        } else if (!is || !is->isTopLevel()) {
            change.kind = FmodThingChange::Kind::Removed;
        } else {
            change.kind = FmodThingChange::Kind::Changed;
            const QString beforePath = pathOf(before, id);
            if (beforePath != change.path)
                change.beforePath = beforePath;
            change.details = compareThing(before, now, id);
            if (change.details.isEmpty() && change.beforePath.isEmpty())
                continue;
        }
        changes.things.append(change);
    }
    std::sort(changes.things.begin(), changes.things.end(), [](const FmodThingChange &a, const FmodThingChange &b) {
        const int rankA = rankOf(a.className);
        const int rankB = rankOf(b.className);
        if (rankA != rankB)
            return rankA < rankB;
        const int byPath = a.path.compare(b.path, Qt::CaseInsensitive);
        return byPath != 0 ? byPath < 0 : a.id < b.id;
    });
    return changes;
}

QString FmodProjects::valueText(const QString &value)
{
    static const QRegularExpression number(QStringLiteral("^-?[0-9]+(\\.[0-9]+)?([eE][-+]?[0-9]+)?$"));
    if (!number.match(value).hasMatch())
        return value;
    return QString::number(value.toDouble(), 'g', 6);
}

QStringList FmodProjects::eventsUsing(const FmodProject &project, const QString &assetPath)
{
    QSet<QString> files;
    for (const FmodObject &object : project.objects) {
        if (object.className == QLatin1StringView("AudioFile")
            && object.property(QStringLiteral("assetPath")).compare(assetPath, Qt::CaseInsensitive) == 0)
            files.insert(object.id);
    }
    QSet<QString> events;
    for (const FmodObject &object : project.objects) {
        for (const QString &target : object.relationship(QStringLiteral("audioFile"))) {
            const FmodObject *owner = files.contains(target) ? project.object(object.owner) : nullptr;
            if (owner && owner->className == QLatin1StringView("Event"))
                events.insert(owner->id);
        }
    }
    QStringList paths;
    for (const QString &id : std::as_const(events))
        paths.append(pathOf(project, id));
    std::sort(paths.begin(), paths.end(), [](const QString &a, const QString &b) { return a.compare(b, Qt::CaseInsensitive) < 0; });
    return paths;
}

QPair<QString, QString> FmodProjects::assetOnDisk(const QString &absolutePath)
{
    // "<project>/Assets/<asset path>": the project is the first folder above an Assets folder that has
    // an .fspro and a Metadata folder beside it.
    QDir folder = QFileInfo(absolutePath).dir();
    for (int guard = 0; guard < 64; ++guard) {
        if (folder.dirName() == QLatin1StringView("Assets")) {
            QDir project = folder;
            if (project.cdUp() && project.exists(QStringLiteral("Metadata"))
                && !project.entryList({QStringLiteral("*.fspro")}, QDir::Files).isEmpty())
                return {project.absolutePath(), folder.relativeFilePath(absolutePath)};
        }
        if (!folder.cdUp())
            break;
    }
    return {};
}

FmodProject FmodProjects::readOnDisk(const QString &projectFolder)
{
    QHash<QString, QByteArray> files;
    const QString metadata = QDir(projectFolder).filePath(QStringLiteral("Metadata"));
    QDirIterator it(metadata, {QStringLiteral("*.xml")}, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        QFile file(it.next());
        if (file.open(QIODevice::ReadOnly))
            files.insert(file.fileName(), file.readAll());
    }
    return parse(files);
}

QString FmodProjects::builtBanksFolder(const FmodProject &project, const QString &projectFolder)
{
    QString folder;
    for (const FmodObject &object : project.objects) {
        if (object.className == QLatin1StringView("Workspace"))
            folder = object.property(QStringLiteral("builtBanksOutputDirectory"));
    }
    if (folder.isEmpty())
        folder = QStringLiteral("Build");
    folder.replace(QLatin1Char('\\'), QLatin1Char('/'));
    return QDir::cleanPath(QDir::isAbsolutePath(folder) ? folder : QDir(projectFolder).absoluteFilePath(folder));
}

QStringList FmodProjects::platformFolders(const FmodProject &project)
{
    QStringList folders;
    for (const FmodObject &object : project.objects) {
        if (object.className != QLatin1StringView("Platform"))
            continue;
        const QString sub = object.property(QStringLiteral("subDirectory"));
        const QString folder = sub.isEmpty() ? object.property(QStringLiteral("name")) : sub;
        if (!folder.isEmpty() && !folders.contains(folder))
            folders.append(folder);
    }
    std::sort(folders.begin(), folders.end());
    return folders;
}

QString FmodProjects::bankNameOfFile(const QString &fileName)
{
    if (!fileName.endsWith(QLatin1StringView(".bank"), Qt::CaseInsensitive))
        return {};
    QString name = fileName.chopped(5);
    for (const QLatin1StringView part : {QLatin1StringView(".assets"), QLatin1StringView(".streams"), QLatin1StringView(".strings")}) {
        if (name.endsWith(part, Qt::CaseInsensitive))
            return name.chopped(part.size());
    }
    return name;
}

QString FmodProjects::bankNamed(const FmodProject &project, const QString &name)
{
    for (const FmodObject &object : project.objects) {
        if (object.className == QLatin1StringView("Bank") && object.property(QStringLiteral("name")).compare(name, Qt::CaseInsensitive) == 0)
            return object.id;
    }
    return {};
}

QStringList FmodProjects::eventsInBank(const FmodProject &project, const QString &bankId)
{
    QStringList events;
    for (const FmodObject &object : project.objects) {
        if (object.className == QLatin1StringView("Event") && object.relationship(QStringLiteral("banks")).contains(bankId))
            events.append(pathOf(project, object.id));
    }
    std::sort(events.begin(), events.end(), [](const QString &a, const QString &b) { return a.compare(b, Qt::CaseInsensitive) < 0; });
    return events;
}

QStringList FmodProjects::banksOf(const FmodProject &project, const QString &eventId)
{
    const FmodObject *event = project.object(eventId);
    return event ? event->relationship(QStringLiteral("banks")) : QStringList();
}

FmodBuiltBank FmodProjects::builtBankOnDisk(const QString &absolutePath, const QString &root)
{
    FmodBuiltBank found;
    const QFileInfo bank(absolutePath);
    const QString name = bankNameOfFile(bank.fileName());
    if (name.isEmpty())
        return found;
    const QString bankFolder = QDir::cleanPath(bank.absolutePath());
    // Only a few folders down, past hidden folders and an engine's own caches, so a big game
    // project is not walked whole.
    QStringList projects;
    QList<QPair<QString, int>> queue{{root, 0}};
    for (qsizetype i = 0; i < queue.size(); ++i) {
        const QDir folder(queue.at(i).first);
        for (const QString &fspro : folder.entryList({QStringLiteral("*.fspro")}, QDir::Files))
            projects.append(folder.filePath(fspro));
        if (queue.at(i).second >= 4)
            continue;
        for (const QString &child : folder.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            static const QStringList skipped{QStringLiteral("Library"), QStringLiteral("Temp"), QStringLiteral("Logs"),
                                             QStringLiteral("node_modules"), QStringLiteral("Intermediate"), QStringLiteral("Saved")};
            if (!child.startsWith(QLatin1Char('.')) && !skipped.contains(child))
                queue.append({folder.filePath(child), queue.at(i).second + 1});
        }
    }
    for (const QString &fspro : std::as_const(projects)) {
        const QString projectFolder = QFileInfo(fspro).absolutePath();
        const FmodProject project = readOnDisk(projectFolder);
        const QString built = builtBanksFolder(project, projectFolder);
        QStringList folders{built};
        for (const QString &platform : platformFolders(project))
            folders.append(QDir::cleanPath(built + QLatin1Char('/') + platform));
        if (!folders.contains(bankFolder))
            continue;
        found.projectFolder = projectFolder;
        found.bankId = bankNamed(project, name);
        if (found.bankId.isEmpty() && bank.fileName().endsWith(QLatin1StringView(".strings.bank"), Qt::CaseInsensitive)) {
            for (const FmodObject &object : project.objects) {
                if (object.className == QLatin1StringView("Bank") && object.property(QStringLiteral("isMasterBank")) == QLatin1StringView("true"))
                    found.bankId = object.id;
            }
        }
        if (!found.bankId.isEmpty()) {
            found.bankPath = pathOf(project, found.bankId);
            found.events = eventsInBank(project, found.bankId);
        }
        return found;
    }
    return found;
}

QStringList FmodProjects::banksNotBuilt(const FmodProject &now, const FmodChanges &changes, const QStringList &changedBankFiles)
{
    QSet<QString> built;
    for (const QString &file : changedBankFiles)
        built.insert(bankNameOfFile(file.section(QLatin1Char('/'), -1)).toLower());
    QSet<QString> banks;
    for (const FmodThingChange &thing : changes.things) {
        if (thing.className != QLatin1StringView("Event") || thing.kind == FmodThingChange::Kind::Removed)
            continue;
        for (const QString &bank : banksOf(now, thing.id)) {
            const FmodObject *object = now.object(bank);
            if (object && !built.contains(object->property(QStringLiteral("name")).toLower()))
                banks.insert(pathOf(now, bank));
        }
    }
    QStringList sorted(banks.begin(), banks.end());
    std::sort(sorted.begin(), sorted.end());
    return sorted;
}

QStringList FmodProjects::copiesToForget(const QHash<QString, QDateTime> &lastUsed, int keep, const QString &inUse)
{
    QStringList names = lastUsed.keys();
    std::sort(names.begin(), names.end(), [&](const QString &a, const QString &b) {
        return lastUsed.value(a) != lastUsed.value(b) ? lastUsed.value(a) > lastUsed.value(b) : a < b;
    });
    names.removeAll(inUse);
    const int stay = std::max(0, keep - (lastUsed.contains(inUse) ? 1 : 0));
    return names.mid(stay);
}

FmodBankChange FmodProjects::bankChanges(const FmodProject &before, const FmodProject &now, const QString &bankName,
                                         const FmodChanges &changes)
{
    FmodBankChange result;
    const QString beforeBank = bankNamed(before, bankName);
    const QString nowBank = bankNamed(now, bankName);
    result.found = !beforeBank.isEmpty() || !nowBank.isEmpty();
    if (!result.found)
        return result;
    const QStringList was = beforeBank.isEmpty() ? QStringList() : eventsInBank(before, beforeBank);
    const QStringList is = nowBank.isEmpty() ? QStringList() : eventsInBank(now, nowBank);
    for (const QString &event : is) {
        if (!was.contains(event))
            result.added.append(event);
    }
    for (const QString &event : was) {
        if (!is.contains(event))
            result.removed.append(event);
    }
    // Events that stayed in the bank but changed, and the sounds they play that changed.
    QSet<QString> eventsNow;
    for (const FmodObject &object : now.objects) {
        if (object.className == QLatin1StringView("Event") && object.relationship(QStringLiteral("banks")).contains(nowBank))
            eventsNow.insert(object.id);
    }
    QSet<QString> changedFiles;
    for (const FmodThingChange &thing : changes.things) {
        if (thing.className == QLatin1StringView("AudioFile") && thing.kind != FmodThingChange::Kind::Removed)
            changedFiles.insert(thing.id);
        if (thing.className == QLatin1StringView("Event") && thing.kind == FmodThingChange::Kind::Changed && eventsNow.contains(thing.id)
            && !result.added.contains(thing.path))
            result.changed.append(thing.path);
    }
    QSet<QString> sounds;
    for (const FmodObject &object : now.objects) {
        if (!eventsNow.contains(object.owner))
            continue;
        for (const QString &file : object.relationship(QStringLiteral("audioFile"))) {
            if (changedFiles.contains(file))
                sounds.insert(now.object(file)->property(QStringLiteral("assetPath")));
        }
    }
    result.soundsChanged = QStringList(sounds.begin(), sounds.end());
    for (QStringList *list : {&result.added, &result.removed, &result.changed, &result.soundsChanged})
        std::sort(list->begin(), list->end(), [](const QString &a, const QString &b) { return a.compare(b, Qt::CaseInsensitive) < 0; });
    return result;
}

bool FmodProjects::isPlumbing(const QString &className)
{
    static const QSet<QString> plumbing{
        QStringLiteral("EventMixer"),          QStringLiteral("MixerBusEffectChain"),
        QStringLiteral("EffectChain"),         QStringLiteral("AutomationCurve"),
        QStringLiteral("EventAutomatableProperties"), QStringLiteral("AutomationTrack"),
    };
    return plumbing.contains(className);
}

} // namespace gitease::core
