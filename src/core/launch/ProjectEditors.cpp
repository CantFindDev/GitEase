#include "core/launch/ProjectEditors.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>

#include <algorithm>
#include <tuple>

namespace gitease::core::ProjectEditors {

namespace {

/// The most of a project file read to find its version.
constexpr qint64 kReadLimit = 256 * 1024;

/// Folders never searched: version control, engines' caches and build output, programs' backups.
bool isSkippedFolder(const QString &name)
{
    static const QSet<QString> skipped{
        QStringLiteral("library"),      QStringLiteral("temp"),         QStringLiteral("logs"),
        QStringLiteral("obj"),          QStringLiteral("bin"),          QStringLiteral("build"),
        QStringLiteral("builds"),       QStringLiteral("usersettings"), QStringLiteral("node_modules"),
        QStringLiteral("intermediate"), QStringLiteral("saved"),        QStringLiteral("deriveddatacache"),
        QStringLiteral("binaries"),     QStringLiteral("backup"),       QStringLiteral("backups"),
        QStringLiteral("autosave"),     QStringLiteral("autosaves"),    QStringLiteral("__pycache__"),
    };
    return name.startsWith(QLatin1Char('.')) || skipped.contains(name.toLower());
}

/// The folders inside a Unity project that are its own data, not something to open.
bool isUnityDataFolder(const QString &name)
{
    static const QSet<QString> data{QStringLiteral("assets"), QStringLiteral("packages"), QStringLiteral("projectsettings")};
    return data.contains(name.toLower());
}

/// The start of the file at `path`, enough to find a version in.
QByteArray readStart(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return file.read(kReadLimit);
}

/// `path` relative to `root` with '/' separators; "" for the root itself.
QString relativeTo(const QDir &root, const QString &path)
{
    const QString relative = root.relativeFilePath(path);
    return relative == QLatin1String(".") ? QString() : relative;
}

/// The version an entry of kind `kind` at absolute `path` was saved with.
QString versionOf(const QString &kind, const QString &path)
{
    if (kind == QLatin1String("godot"))
        return godotVersion(readStart(path));
    if (kind == QLatin1String("unreal"))
        return unrealVersion(readStart(path));
    return {};
}

/// Searches `folder`, `depth` levels below the root, adding what it finds to `found`.
void search(const QDir &root, const QString &folder, int depth, int &foldersLeft, QList<Entry> &found)
{
    if (--foldersLeft < 0)
        return;
    const QDir dir(folder);
    const bool unityProject = QFileInfo::exists(dir.filePath(QStringLiteral("ProjectSettings/ProjectVersion.txt")))
                              && QFileInfo(dir.filePath(QStringLiteral("Assets"))).isDir();
    if (unityProject) {
        Entry unity{QStringLiteral("unity"), relativeTo(root, folder),
                    unityVersion(readStart(dir.filePath(QStringLiteral("ProjectSettings/ProjectVersion.txt")))),
                    QFileInfo(dir.filePath(QStringLiteral("ProjectSettings/ProjectVersion.txt"))).lastModified().toMSecsSinceEpoch()};
        found.append(unity);
    }
    const QFileInfoList children = dir.entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot | QDir::Hidden, QDir::Name);
    for (const QFileInfo &child : children) {
        if (child.isSymLink())
            continue;
        const QString name = child.fileName();
        if (const Kind *kind = kindOfName(name, child.isDir())) {
            const QString path = relativeTo(root, child.absoluteFilePath());
            found.append(Entry{kind->id, path, versionOf(kind->id, child.absoluteFilePath()), child.lastModified().toMSecsSinceEpoch()});
            if (kind->folder)
                continue; // nothing inside a project that is a folder
        }
        if (!child.isDir() || depth >= kSearchDepth || isSkippedFolder(name) || (unityProject && isUnityDataFolder(name)))
            continue;
        search(root, child.absoluteFilePath(), depth + 1, foldersLeft, found);
    }
}

/// How far below the root `path` is: the number of folders it sits in.
int depthOf(const QString &path)
{
    return int(path.count(QLatin1Char('/')));
}

/// The JSON string in a file holding only one ("C:\\Unity"), or empty.
QString jsonString(const QByteArray &bytes)
{
    const QJsonDocument document = QJsonDocument::fromJson(QByteArray("[") + bytes.trimmed() + QByteArray("]"));
    return document.array().at(0).toString();
}

/// Where Unity Hub puts editors besides its usual place, if the person chose another.
QString unitySecondaryFolder(const Places &places)
{
    return jsonString(readStart(QDir(places.appData).filePath(QStringLiteral("UnityHub/secondaryInstallPath.json"))));
}

/// The places a Unity editor of `version` may be.
QStringList unityCandidates(const QString &version, System system, const Places &places)
{
    QStringList candidates;
    const QString secondary = unitySecondaryFolder(places);
    switch (system) {
    case System::Windows:
        for (const QString &folder : places.programFiles) {
            candidates << QDir(folder).filePath(QStringLiteral("Unity/Hub/Editor/") + version + QStringLiteral("/Editor/Unity.exe"));
            candidates << QDir(folder).filePath(QStringLiteral("Unity ") + version + QStringLiteral("/Editor/Unity.exe"));
        }
        if (!secondary.isEmpty())
            candidates << QDir(secondary).filePath(version + QStringLiteral("/Editor/Unity.exe"));
        break;
    case System::Mac:
        for (const QString &folder : places.programFiles)
            candidates << QDir(folder).filePath(QStringLiteral("Unity/Hub/Editor/") + version + QStringLiteral("/Unity.app"));
        if (!secondary.isEmpty())
            candidates << QDir(secondary).filePath(version + QStringLiteral("/Unity.app"));
        break;
    case System::Linux:
        candidates << QDir(places.home).filePath(QStringLiteral("Unity/Hub/Editor/") + version + QStringLiteral("/Editor/Unity"));
        if (!secondary.isEmpty())
            candidates << QDir(secondary).filePath(version + QStringLiteral("/Editor/Unity"));
        break;
    }
    return candidates;
}

/// The places an Unreal editor of `version` may be.
QStringList unrealCandidates(const QString &version, System system, const Places &places)
{
    QStringList candidates;
    const QString folderName = QStringLiteral("UE_") + version;
    const bool four = version.startsWith(QLatin1String("4."));
    const QString program = four ? QStringLiteral("UE4Editor") : QStringLiteral("UnrealEditor");
    for (const QString &folder : places.programFiles) {
        for (const QString &base : {QDir(folder).filePath(QStringLiteral("Epic Games/") + folderName), QDir(folder).filePath(folderName)}) {
            if (system == System::Windows)
                candidates << QDir(base).filePath(QStringLiteral("Engine/Binaries/Win64/") + program + QStringLiteral(".exe"));
            else if (system == System::Mac)
                candidates << QDir(base).filePath(QStringLiteral("Engine/Binaries/Mac/") + program + QStringLiteral(".app"));
            else
                candidates << QDir(base).filePath(QStringLiteral("Engine/Binaries/Linux/") + program);
        }
    }
    return candidates;
}

/// The folders a Godot download or install is usually kept in.
QStringList godotFolders(System system, const Places &places)
{
    QStringList folders;
    const QDir home(places.home);
    switch (system) {
    case System::Windows:
        folders << places.programFiles;
        for (const QString &folder : places.programFiles)
            folders << QDir(folder).filePath(QStringLiteral("Steam/steamapps/common/Godot Engine"));
        if (!places.localAppData.isEmpty())
            folders << QDir(places.localAppData).filePath(QStringLiteral("Programs"));
        folders << home.filePath(QStringLiteral("scoop/apps/godot/current")) << home.filePath(QStringLiteral("Desktop"))
                << home.filePath(QStringLiteral("Downloads"));
        break;
    case System::Mac:
        folders << places.programFiles << QDir(places.appData).filePath(QStringLiteral("Steam/steamapps/common/Godot Engine"))
                << home.filePath(QStringLiteral("Downloads"));
        break;
    case System::Linux:
        folders << places.path << home.filePath(QStringLiteral(".local/bin")) << home.filePath(QStringLiteral("Applications"))
                << home.filePath(QStringLiteral("Downloads")) << home.filePath(QStringLiteral(".steam/steam/steamapps/common/Godot Engine"))
                << home.filePath(QStringLiteral(".local/share/flatpak/exports/bin")) << QStringLiteral("/var/lib/flatpak/exports/bin");
        break;
    }
    return folders;
}

/// Whether `info` looks like a Godot editor on `system`: an .exe, a macOS app or a Linux program
/// whose name starts with "godot" (the console helper on Windows is not one).
bool isGodotProgram(const QFileInfo &info, System system)
{
    const QString name = info.fileName().toLower();
    if (!name.startsWith(QLatin1String("godot")) && name != QLatin1String("org.godotengine.godot"))
        return false;
    switch (system) {
    case System::Windows:
        return info.isFile() && name.endsWith(QLatin1String(".exe")) && !name.contains(QLatin1String("console"));
    case System::Mac:
        return info.isDir() && name.endsWith(QLatin1String(".app"));
    case System::Linux:
        return info.isFile() && info.isExecutable();
    }
    return false;
}

/// How well a Godot program called `name` fits a project of major version `major` ("4"; empty when
/// unknown) that is or is not written in C#: negative when it is another major version.
int godotFit(const QString &name, const QString &major, bool csharp)
{
    const QString lower = name.toLower();
    static const QRegularExpression versionPattern(QStringLiteral("(?:_v|godot)(\\d+)"));
    const QRegularExpressionMatch match = versionPattern.match(lower);
    int fit = 0;
    if (match.hasMatch() && !major.isEmpty()) {
        if (match.captured(1) != major)
            return -1;
        fit += 2;
    }
    if (lower.contains(QLatin1String("mono")) == csharp)
        fit += 1;
    return fit;
}

/// The Godot editor on this computer that fits the project at `projectFolder` of `version` best.
QString findGodot(const QString &projectFolder, const QString &version, System system, const Places &places)
{
    const QString major = version.section(QLatin1Char('.'), 0, 0);
    const bool csharp = !QDir(projectFolder).entryList({QStringLiteral("*.csproj")}, QDir::Files).isEmpty();
    QString best;
    int bestFit = -1;
    const auto consider = [&](const QFileInfo &info) {
        if (!isGodotProgram(info, system))
            return;
        const int fit = godotFit(info.fileName(), major, csharp);
        if (fit > bestFit) {
            bestFit = fit;
            best = info.absoluteFilePath();
        }
    };
    for (const QString &folder : godotFolders(system, places)) {
        const QFileInfoList children = QDir(folder).entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
        for (const QFileInfo &child : children) {
            consider(child);
            // A download unpacked into a folder of its own: Godot_v4.2-stable_win64/Godot_v4.2-stable_win64.exe
            if (child.isDir() && !child.fileName().endsWith(QLatin1String(".app"), Qt::CaseInsensitive)
                && child.fileName().startsWith(QLatin1String("godot"), Qt::CaseInsensitive)) {
                const QFileInfoList inside = QDir(child.absoluteFilePath()).entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot);
                for (const QFileInfo &program : inside)
                    consider(program);
            }
        }
    }
    return best;
}

/// The file in a project's local folder holding the programs chosen by hand.
QString programsFile(const QString &localFolder)
{
    return QDir(localFolder).filePath(QStringLiteral("editors.json"));
}

/// The key a kind's chosen program is kept under; a file no kind knows has one of its own.
QString programKey(const QString &kind)
{
    return kind.isEmpty() ? QStringLiteral("*") : kind;
}

/// The first of `candidates` that exists.
QString firstExisting(const QStringList &candidates)
{
    for (const QString &candidate : candidates) {
        if (QFileInfo::exists(candidate))
            return candidate;
    }
    return {};
}

} // namespace

const QList<Kind> &kinds()
{
    using L = QStringList;
    static const QList<Kind> all{
        // Engines
        {QStringLiteral("unity"), Group::Engine, QStringLiteral("file-3d"), Launch::Unity, true, {}, {}},
        {QStringLiteral("godot"), Group::Engine, QStringLiteral("file-3d"), Launch::Godot, false, {}, L{QStringLiteral("project.godot")}},
        {QStringLiteral("unreal"), Group::Engine, QStringLiteral("unreal-level"), Launch::Unreal, false, L{QStringLiteral("uproject")}, {}},
        {QStringLiteral("gamemaker"), Group::Engine, QStringLiteral("file-3d"), Launch::OpenFile, false, L{QStringLiteral("yyp")}, {}},
        {QStringLiteral("defold"), Group::Engine, QStringLiteral("file-3d"), Launch::OpenFile, false, {}, L{QStringLiteral("game.project")}},
        {QStringLiteral("construct"), Group::Engine, QStringLiteral("file-3d"), Launch::OpenFile, false, L{QStringLiteral("c3p")}, {}},
        {QStringLiteral("rpgmaker"), Group::Engine, QStringLiteral("file-3d"), Launch::OpenFile, false,
         L{QStringLiteral("rmmzproject"), QStringLiteral("rpgproject")}, {}},
        // Sound engines
        {QStringLiteral("fmod"), Group::SoundEngine, QStringLiteral("file-audio"), Launch::OpenFile, false, L{QStringLiteral("fspro")}, {}},
        {QStringLiteral("wwise"), Group::SoundEngine, QStringLiteral("file-audio"), Launch::OpenFile, false, L{QStringLiteral("wproj")}, {}},
        // Music
        {QStringLiteral("flstudio"), Group::Music, QStringLiteral("file-audio"), Launch::OpenFile, false, L{QStringLiteral("flp")}, {}},
        {QStringLiteral("ableton"), Group::Music, QStringLiteral("file-audio"), Launch::OpenFile, false, L{QStringLiteral("als")}, {}},
        {QStringLiteral("reaper"), Group::Music, QStringLiteral("file-audio"), Launch::OpenFile, false, L{QStringLiteral("rpp")}, {}},
        {QStringLiteral("logic"), Group::Music, QStringLiteral("file-audio"), Launch::OpenFile, true, L{QStringLiteral("logicx")}, {}},
        {QStringLiteral("garageband"), Group::Music, QStringLiteral("file-audio"), Launch::OpenFile, true, L{QStringLiteral("band")}, {}},
        {QStringLiteral("cubase"), Group::Music, QStringLiteral("file-audio"), Launch::OpenFile, false, L{QStringLiteral("cpr")}, {}},
        {QStringLiteral("protools"), Group::Music, QStringLiteral("file-audio"), Launch::OpenFile, false, L{QStringLiteral("ptx")}, {}},
        {QStringLiteral("studioone"), Group::Music, QStringLiteral("file-audio"), Launch::OpenFile, false, L{QStringLiteral("song")}, {}},
        {QStringLiteral("bitwig"), Group::Music, QStringLiteral("file-audio"), Launch::OpenFile, false, L{QStringLiteral("bwproject")}, {}},
        // Code
        {QStringLiteral("visualstudio"), Group::Code, QStringLiteral("file-code"), Launch::OpenFile, false,
         L{QStringLiteral("sln"), QStringLiteral("slnx")}, {}},
        {QStringLiteral("xcode"), Group::Code, QStringLiteral("file-code"), Launch::OpenFile, true,
         L{QStringLiteral("xcodeproj"), QStringLiteral("xcworkspace")}, {}},
        {QStringLiteral("vscode"), Group::Code, QStringLiteral("file-code"), Launch::OpenFile, false, L{QStringLiteral("code-workspace")}, {}},
        // Art and 3D
        {QStringLiteral("blender"), Group::Art, QStringLiteral("file-3d"), Launch::OpenFile, false, L{QStringLiteral("blend")}, {}},
        {QStringLiteral("maya"), Group::Art, QStringLiteral("file-3d"), Launch::OpenFile, false, L{QStringLiteral("ma"), QStringLiteral("mb")}, {}},
        {QStringLiteral("houdini"), Group::Art, QStringLiteral("file-3d"), Launch::OpenFile, false,
         L{QStringLiteral("hip"), QStringLiteral("hipnc"), QStringLiteral("hiplc")}, {}},
        {QStringLiteral("max"), Group::Art, QStringLiteral("file-3d"), Launch::OpenFile, false, L{QStringLiteral("max")}, {}},
        {QStringLiteral("cinema4d"), Group::Art, QStringLiteral("file-3d"), Launch::OpenFile, false, L{QStringLiteral("c4d")}, {}},
        {QStringLiteral("zbrush"), Group::Art, QStringLiteral("file-3d"), Launch::OpenFile, false, L{QStringLiteral("zpr")}, {}},
        {QStringLiteral("substancepainter"), Group::Art, QStringLiteral("file-3d"), Launch::OpenFile, false, L{QStringLiteral("spp")}, {}},
        {QStringLiteral("substancedesigner"), Group::Art, QStringLiteral("file-3d"), Launch::OpenFile, false, L{QStringLiteral("sbs")}, {}},
        {QStringLiteral("photoshop"), Group::Art, QStringLiteral("file-image"), Launch::OpenFile, false,
         L{QStringLiteral("psd"), QStringLiteral("psb")}, {}},
        {QStringLiteral("krita"), Group::Art, QStringLiteral("file-image"), Launch::OpenFile, false, L{QStringLiteral("kra")}, {}},
        {QStringLiteral("aseprite"), Group::Art, QStringLiteral("file-image"), Launch::OpenFile, false,
         L{QStringLiteral("aseprite"), QStringLiteral("ase")}, {}},
        {QStringLiteral("gimp"), Group::Art, QStringLiteral("file-image"), Launch::OpenFile, false, L{QStringLiteral("xcf")}, {}},
        {QStringLiteral("clipstudio"), Group::Art, QStringLiteral("file-image"), Launch::OpenFile, false, L{QStringLiteral("clip")}, {}},
        {QStringLiteral("affinity"), Group::Art, QStringLiteral("file-image"), Launch::OpenFile, false,
         L{QStringLiteral("afdesign"), QStringLiteral("afphoto")}, {}},
        {QStringLiteral("illustrator"), Group::Art, QStringLiteral("file-image"), Launch::OpenFile, false, L{QStringLiteral("ai")}, {}},
        {QStringLiteral("spine"), Group::Art, QStringLiteral("file-image"), Launch::OpenFile, false, L{QStringLiteral("spine")}, {}},
    };
    return all;
}

const Kind *kindById(const QString &id)
{
    for (const Kind &kind : kinds()) {
        if (kind.id == id)
            return &kind;
    }
    return nullptr;
}

const Kind *kindOfName(const QString &name, bool isFolder)
{
    const QString lower = name.toLower();
    const qsizetype dot = lower.lastIndexOf(QLatin1Char('.'));
    const QString ending = dot > 0 ? lower.mid(dot + 1) : QString();
    for (const Kind &kind : kinds()) {
        if (kind.id == QLatin1String("unity") || kind.folder != isFolder)
            continue;
        if (kind.names.contains(lower) || (!ending.isEmpty() && kind.endings.contains(ending)))
            return &kind;
    }
    return nullptr;
}

QList<Entry> find(const QString &root)
{
    QList<Entry> found;
    int foldersLeft = kSearchFolders;
    const QDir rootDir(root);
    search(rootDir, rootDir.absolutePath(), 0, foldersLeft, found);
    const bool onlyArt = std::all_of(found.cbegin(), found.cend(), [](const Entry &entry) {
        const Kind *kind = kindById(entry.kind);
        return kind && kind->group == Group::Art;
    });
    if (!onlyArt) {
        found.removeIf([](const Entry &entry) {
            const Kind *kind = kindById(entry.kind);
            return kind && kind->group == Group::Art;
        });
    }
    return ordered(found);
}

QList<Entry> ordered(QList<Entry> entries)
{
    const auto key = [](const Entry &entry) {
        const Kind *kind = kindById(entry.kind);
        return std::make_tuple(kind ? int(kind->group) : int(Group::Art) + 1, depthOf(entry.path), -entry.modified, entry.path.toLower());
    };
    std::stable_sort(entries.begin(), entries.end(), [&key](const Entry &a, const Entry &b) { return key(a) < key(b); });
    return entries;
}

std::optional<Entry> mainEntry(const QList<Entry> &entries, const std::optional<QString> &chosen, const QString &root)
{
    if (chosen) {
        for (const Entry &entry : entries) {
            if (entry.path == *chosen)
                return entry;
        }
        // A file chosen by hand that no kind knows: opened with the computer's own program.
        const QFileInfo info(QDir(root).filePath(*chosen));
        if (!chosen->isEmpty() && info.exists()) {
            const Kind *kind = kindOfName(info.fileName(), info.isDir());
            return Entry{kind ? kind->id : QString(), *chosen, versionOf(kind ? kind->id : QString(), info.absoluteFilePath()),
                         info.lastModified().toMSecsSinceEpoch()};
        }
    }
    if (entries.isEmpty())
        return std::nullopt;
    return entries.first();
}

QString unityVersion(const QByteArray &projectVersionTxt)
{
    static const QRegularExpression pattern(QStringLiteral("^m_EditorVersion:\\s*(\\S+)"), QRegularExpression::MultilineOption);
    return pattern.match(QString::fromUtf8(projectVersionTxt)).captured(1);
}

QString godotVersion(const QByteArray &projectGodot)
{
    const QString text = QString::fromUtf8(projectGodot);
    static const QRegularExpression features(QStringLiteral("^config/features\\s*=\\s*PackedStringArray\\(\\s*\"(\\d+\\.\\d+)\""),
                                             QRegularExpression::MultilineOption);
    const QRegularExpressionMatch feature = features.match(text);
    if (feature.hasMatch())
        return feature.captured(1);
    static const QRegularExpression format(QStringLiteral("^config_version\\s*=\\s*(\\d+)"), QRegularExpression::MultilineOption);
    const QRegularExpressionMatch match = format.match(text);
    if (!match.hasMatch())
        return {};
    return match.captured(1).toInt() >= 5 ? QStringLiteral("4") : QStringLiteral("3");
}

QString unrealVersion(const QByteArray &uproject)
{
    const QString association = QJsonDocument::fromJson(uproject).object().value(QStringLiteral("EngineAssociation")).toString().trimmed();
    static const QRegularExpression release(QStringLiteral("^\\d+\\.\\d+$"));
    return release.match(association).hasMatch() ? association : QString();
}

System thisSystem()
{
#if defined(Q_OS_WIN)
    return System::Windows;
#elif defined(Q_OS_MACOS)
    return System::Mac;
#else
    return System::Linux;
#endif
}

Places thisComputer()
{
    Places places;
    places.home = QDir::homePath();
    const QDir home(places.home);
    switch (thisSystem()) {
    case System::Windows:
        places.appData = qEnvironmentVariable("APPDATA");
        places.localAppData = qEnvironmentVariable("LOCALAPPDATA");
        for (const char *name : {"ProgramW6432", "ProgramFiles", "ProgramFiles(x86)"}) {
            const QString folder = QDir::fromNativeSeparators(qEnvironmentVariable(name));
            if (!folder.isEmpty() && !places.programFiles.contains(folder, Qt::CaseInsensitive))
                places.programFiles << folder;
        }
        break;
    case System::Mac:
        places.appData = home.filePath(QStringLiteral("Library/Application Support"));
        places.programFiles << QStringLiteral("/Applications") << home.filePath(QStringLiteral("Applications")) << QStringLiteral("/Users/Shared");
        break;
    case System::Linux:
        places.appData = qEnvironmentVariable("XDG_CONFIG_HOME", home.filePath(QStringLiteral(".config")));
        places.programFiles << QStringLiteral("/opt") << home.filePath(QStringLiteral("UnrealEngine"));
        break;
    }
    for (const QString &folder : qEnvironmentVariable("PATH").split(QDir::listSeparator(), Qt::SkipEmptyParts))
        places.path << QDir::fromNativeSeparators(folder);
    return places;
}

QString foundProgram(const Entry &entry, const QString &root, System system, const Places &places)
{
    const Kind *kind = kindById(entry.kind);
    if (!kind)
        return {};
    switch (kind->launch) {
    case Launch::Unity:
        return entry.version.isEmpty() ? QString() : firstExisting(unityCandidates(entry.version, system, places));
    case Launch::Godot:
        return findGodot(QFileInfo(QDir(root).filePath(entry.path)).absolutePath(), entry.version, system, places);
    case Launch::Unreal:
        return entry.version.isEmpty() ? QString() : firstExisting(unrealCandidates(entry.version, system, places));
    case Launch::OpenFile:
        break;
    }
    return {};
}

QString unityHub(System system, const Places &places)
{
    QStringList candidates;
    switch (system) {
    case System::Windows:
        for (const QString &folder : places.programFiles)
            candidates << QDir(folder).filePath(QStringLiteral("Unity Hub/Unity Hub.exe"));
        break;
    case System::Mac:
        for (const QString &folder : places.programFiles)
            candidates << QDir(folder).filePath(QStringLiteral("Unity Hub.app"));
        break;
    case System::Linux:
        candidates << QStringLiteral("/opt/unityhub/unityhub");
        for (const QString &folder : places.path)
            candidates << QDir(folder).filePath(QStringLiteral("unityhub"));
        break;
    }
    return firstExisting(candidates);
}

bool needsProgram(const Entry &entry)
{
    const Kind *kind = kindById(entry.kind);
    return kind && (kind->launch == Launch::Unity || kind->launch == Launch::Godot);
}

QString chosenProgram(const QString &localFolder, const QString &kind)
{
    const QJsonObject programs = QJsonDocument::fromJson(readStart(programsFile(localFolder))).object().value(QStringLiteral("programs")).toObject();
    return programs.value(programKey(kind)).toString();
}

bool setChosenProgram(const QString &localFolder, const QString &kind, const QString &program)
{
    QJsonObject object = QJsonDocument::fromJson(readStart(programsFile(localFolder))).object();
    QJsonObject programs = object.value(QStringLiteral("programs")).toObject();
    if (program.isEmpty())
        programs.remove(programKey(kind));
    else
        programs.insert(programKey(kind), program);
    object.insert(QStringLiteral("programs"), programs);
    QDir().mkpath(localFolder);
    QSaveFile file(programsFile(localFolder));
    if (!file.open(QIODevice::WriteOnly))
        return false;
    file.write(QJsonDocument(object).toJson());
    return file.commit();
}

LaunchPlan plan(const Entry &entry, const QString &root, const QString &program, System system)
{
    const QFileInfo target(QDir(root).filePath(entry.path));
    const Kind *kind = kindById(entry.kind);
    const Launch launch = kind ? kind->launch : Launch::OpenFile;
    LaunchPlan result;
    result.workingFolder = launch == Launch::Unity ? target.absoluteFilePath() : target.absolutePath();
    if (program.isEmpty()) {
        result.openFile = target.absoluteFilePath();
        return result;
    }
    QStringList arguments;
    if (launch == Launch::Unity)
        arguments = {QStringLiteral("-projectPath"), QDir::toNativeSeparators(target.absoluteFilePath())};
    else if (launch == Launch::Godot)
        arguments = {QStringLiteral("-e"), QStringLiteral("--path"), QDir::toNativeSeparators(target.absolutePath())};
    else
        arguments = {QDir::toNativeSeparators(target.absoluteFilePath())};

    if (system == System::Mac && program.endsWith(QLatin1String(".app"), Qt::CaseInsensitive)) {
        result.program = QStringLiteral("/usr/bin/open");
        if (launch == Launch::Unity || launch == Launch::Godot)
            result.arguments = QStringList{QStringLiteral("-n"), QStringLiteral("-a"), program, QStringLiteral("--args")} + arguments;
        else
            result.arguments = QStringList{QStringLiteral("-a"), program} + arguments;
        return result;
    }
    result.program = program;
    result.arguments = arguments;
    return result;
}

} // namespace gitease::core::ProjectEditors
