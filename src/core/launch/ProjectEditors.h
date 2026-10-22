#pragma once

#include <QList>
#include <QString>
#include <QStringList>

#include <optional>

namespace gitease::core {

/// "Open in…" (docs/07): GitEase as the launcher of the program a project is made in. It finds the
/// files and folders a program opens as a project (an engine's project folder, a song, a sound
/// project, a scene, a solution), picks the main one, and works out how to start the program with it:
/// the computer's own program for the file, an engine of the exact version the project was saved
/// with, or a program chosen by hand on this computer.
namespace ProjectEditors {

/// How a kind's program is started when nobody chose one by hand.
enum class Launch {
    OpenFile, ///< open the file with the program the computer uses for it, like a double-click
    Unity,    ///< the editor of the exact version in ProjectSettings/ProjectVersion.txt
    Godot,    ///< a Godot found on this computer, of the project's major version
    Unreal,   ///< the engine of the project's EngineAssociation, else the computer's own program
};

/// Which group a kind belongs to; the main entry is from the first group that has one.
enum class Group { Engine, SoundEngine, Music, Code, Art };

/// A kind of project file a program opens.
struct Kind {
    QString id;      ///< "unity", "flstudio"; the wording key is "editors.kind.<id>"
    Group group = Group::Art;
    QString icon;    ///< registry icon shown with it
    Launch launch = Launch::OpenFile;
    bool folder = false; ///< the project is a folder (an Xcode project), not a file
    QStringList endings; ///< lower-case endings without the dot ("flp")
    QStringList names;   ///< whole lower-case names ("project.godot")
};

/// Every kind GitEase knows, in no particular order.
const QList<Kind> &kinds();
/// The kind with id `id`, or null.
const Kind *kindById(const QString &id);
/// The kind of the file or folder called `name` (only its name), or null when no program opens it as a project.
const Kind *kindOfName(const QString &name, bool isFolder);

/// One thing in the project that a program opens.
struct Entry {
    QString kind;          ///< Kind id; empty for a file chosen by hand that no kind knows
    QString path;          ///< relative to the project root, '/' separated; "" is the root folder itself
    QString version;       ///< the engine version it was saved with ("2022.3.10f1", "4.2", "5.3"); empty when unknown
    qint64 modified = 0;   ///< when it was last changed, ms since the epoch; newer ones of a group come first

    bool operator==(const Entry &) const = default;
};

/// What a search may look at: how deep below the root, and how many folders at most.
inline constexpr int kSearchDepth = 3;
inline constexpr int kSearchFolders = 4000;

/// Everything under `root` a program opens as a project, main one first: by group (engine, sound
/// engine, music, code, art), then nearer the root, then newer, then by name. Build, cache and backup
/// folders are not searched, nor anything inside a project that is a folder. Art files only count when
/// nothing else was found, since they are usually parts of something bigger.
QList<Entry> find(const QString &root);
/// `entries` in the order find() returns them.
QList<Entry> ordered(QList<Entry> entries);

/// The entry that "Open in…" opens: the one at `chosen` (the team's choice, ProjectConfig::mainFile)
/// when it is still there, else the first. Nullopt when `entries` is empty and nothing was chosen.
/// A chosen file that no kind knows is still opened, with the computer's own program.
std::optional<Entry> mainEntry(const QList<Entry> &entries, const std::optional<QString> &chosen, const QString &root);

/// The editor version a Unity project was saved with, from the text of ProjectVersion.txt.
QString unityVersion(const QByteArray &projectVersionTxt);
/// The major.minor version a Godot project was saved with, from the text of project.godot ("4.2"); "3"
/// or "4" when only its format says; empty when unknown.
QString godotVersion(const QByteArray &projectGodot);
/// The engine version an Unreal project is tied to, from the text of its .uproject ("5.3"); empty
/// for a project built with an engine of its own.
QString unrealVersion(const QByteArray &uproject);

/// The computer GitEase runs on, for the places programs are installed.
enum class System { Windows, Mac, Linux };
System thisSystem();

/// Where programs live on this computer, handed in so the searches can be tested.
struct Places {
    QString home;          ///< the person's home folder
    QString appData;       ///< Windows %APPDATA%, macOS ~/Library/Application Support, Linux ~/.config
    QString localAppData;  ///< Windows %LOCALAPPDATA%; empty elsewhere
    QStringList programFiles; ///< Windows Program Files folders; /Applications, ~/Applications on macOS
    QStringList path;      ///< the folders of PATH
};
/// The places of this computer.
Places thisComputer();

/// The program that opens `entry` without being chosen by hand: an installed engine for Unity,
/// Godot and Unreal projects, the first that exists. Empty when none was found, which for a file
/// means the computer's own program, and for a Unity or Godot project that nothing can open it.
QString foundProgram(const Entry &entry, const QString &root, System system, const Places &places);
/// Where Unity Hub is, to offer when the exact Unity a project needs is not installed; empty when none.
QString unityHub(System system, const Places &places);
/// Whether a program of `entry`'s kind has to be found or chosen: Unity and Godot have no file a
/// computer opens by itself.
bool needsProgram(const Entry &entry);

/// The program chosen by hand on this computer for entries of kind `kind` in the project whose
/// local folder (`<git dir>/gitease/`) is `localFolder`; empty when none was.
QString chosenProgram(const QString &localFolder, const QString &kind);
/// Keeps `program` as the one chosen for `kind` in `localFolder`; empty forgets the choice.
bool setChosenProgram(const QString &localFolder, const QString &kind, const QString &program);

/// How to start a program: run `program` with `arguments`, or, when `program` is empty, open
/// `openFile` with the program the computer uses for it.
struct LaunchPlan {
    QString program;
    QStringList arguments;
    QString openFile;
    QString workingFolder;
};
/// How to open `entry` of the project at `root` with `program` (chosen by hand or found; empty for
/// the computer's own program). A macOS app (a folder ending in ".app") is started through `open`.
LaunchPlan plan(const Entry &entry, const QString &root, const QString &program, System system);

} // namespace ProjectEditors

} // namespace gitease::core
