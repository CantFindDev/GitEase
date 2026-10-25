#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QHash>
#include <QList>
#include <QPair>
#include <QString>
#include <QStringList>

namespace gitease::core {

/// One object of an FMOD Studio project as its Metadata XML writes it: an event, a bus, a bank, or
/// one of the parts inside them (tracks, instruments, effects, automation points...).
struct FmodObject {
    QString id;                 ///< its GUID with the braces, "{040b1306-...}"
    QString className;          ///< "Event", "SingleSound", "MixerBusFader"...
    QString file;               ///< the Metadata file it was read from
    QString owner;              ///< the id of the file's first object, the thing a person knows it by
    int order = 0;              ///< its place in its file, which is the order Studio shows parts in
    QList<QPair<QString, QString>> properties;        ///< name and value, in the file's order
    QList<QPair<QString, QStringList>> relationships; ///< name and the ids it links to, in order

    /// The value of the property `name`, or empty when the file leaves it at Studio's default.
    QString property(const QString &name) const;
    bool hasProperty(const QString &name) const;
    /// The ids the relationship `name` links to, or none.
    QStringList relationship(const QString &name) const;
    bool isTopLevel() const { return owner == id; }
};

/// Every object of one FMOD Studio project's Metadata folder, by id. Files that are not FMOD's
/// XML are kept out and named in `unreadable`.
struct FmodProject {
    bool ok = false;            ///< at least one file read as FMOD Metadata
    QString model;              ///< serializationModel, e.g. "Studio.02.03.00"
    QHash<QString, FmodObject> objects;
    QStringList unreadable;     ///< Metadata files that did not read as FMOD's XML
    /// Each object's part above it in its file, found by following the file's relationships from its
    /// first object; a top-level object has none.
    QHash<QString, QString> parents;

    const FmodObject *object(const QString &id) const;
};

/// One part on the way from a changed thing to what changed inside it: its class and the name it
/// shows in Studio, when it has one ("Audio 1", "step_03.wav"). `about` is the setting a modulator
/// or an automation changes ("volume").
struct FmodPart {
    QString className;
    QString name;
    QString about;
    bool operator==(const FmodPart &) const = default;
};

/// One thing that differs inside a changed event, bus, bank...
struct FmodDetail {
    enum class What {
        Setting,      ///< `name` was `before`, now `now`; an empty side is Studio's default
        PartAdded,    ///< `part` was added (its own parts are not listed again)
        PartRemoved,  ///< `part` was taken out
        LinkAdded,    ///< the relationship `name` now also links to `now` (a path or a name)
        LinkRemoved,  ///< the relationship `name` no longer links to `before`
        Reordered,    ///< the relationship `name` links to the same things in another order
        Renamed,      ///< `part` (or the thing itself, when `where` is empty) was renamed `before` -> `now`
    };
    What what = What::Setting;
    QList<FmodPart> where;      ///< the parts from the thing down to, not including, `part`
    FmodPart part;              ///< the part the change is in; empty className for the thing itself
    QString name;               ///< the setting or relationship
    bool link = false;          ///< a Setting that is a relationship: an empty side links to nothing
    QString before;
    QString now;
};

/// What happened to one thing a person knows in Studio.
struct FmodThingChange {
    enum class Kind { Added, Removed, Changed };
    Kind kind = Kind::Changed;
    QString id;
    QString className;
    QString path;               ///< "event:/Ambience/A_Wind", "bus:/SFX", "bank:/Music", an asset path
    QString beforePath;         ///< the path it had, when it was renamed or moved; else empty
    QList<FmodDetail> details;  ///< for Changed only
};

/// Everything that differs between two versions of a project, the things in Studio's browser order:
/// events, then buses, banks, parameters, audio files and the rest, each by path.
struct FmodChanges {
    bool ok = false;            ///< both sides read (an empty side counts as read)
    QString model;
    QList<FmodThingChange> things;
    QStringList unreadable;     ///< files on either side that did not read
    bool isEmpty() const { return things.isEmpty(); }
};

/// Both sides of an FMOD project's Metadata folder, path -> contents, as read from snapshots or the
/// project folder; an empty side is a project that wasn't there yet (or is gone).
struct FmodFiles {
    QHash<QString, QByteArray> before;
    QHash<QString, QByteArray> now;
    QString beforeRevision;     ///< the snapshot the before side is, by id; empty when there is none
    QString nowRevision;        ///< the snapshot the now side is; empty for the project folder itself
};

/// A bank file Studio built (".bank", ".assets.bank", ".streams.bank", ".strings.bank") matched to the
/// bank in its project it was built from.
struct FmodBuiltBank {
    QString projectFolder;      ///< the FMOD project's folder, absolute; empty when no project built it
    QString bankId;             ///< the Bank object; empty when the project has no bank of that name
    QString bankPath;           ///< "bank:/SFX"
    QStringList events;         ///< the events assigned to it, by path, sorted
};

/// What changed inside a built bank between two versions of its project, read from the project, never
/// from the bank file: the events that went into it or out of it and the ones in it that changed.
struct FmodBankChange {
    bool found = false;         ///< either side has a bank of that name
    QStringList added;          ///< event paths, sorted
    QStringList removed;
    QStringList changed;
    QStringList soundsChanged;  ///< audio files (asset paths) its events play that were added or changed
    bool isEmpty() const { return added.isEmpty() && removed.isEmpty() && changed.isEmpty() && soundsChanged.isEmpty(); }
};

/// Reading and comparing FMOD Studio projects from their Metadata XML (docs/16). All pure.
class FmodProjects {
public:
    /// Whether `path` is a file of an FMOD project's Metadata folder:
    /// "<project>/Metadata/<Class>/{guid}.xml".
    static bool isMetadataObjectPath(const QString &path);
    /// The Metadata folder ("<project>/Metadata", repository-relative) of every FMOD project
    /// `paths` holds a file of, by GUID-named object files or an ".fspro" beside a Metadata folder.
    static QStringList metadataFolders(const QStringList &paths);
    /// The Metadata folder of `folders` that `path` belongs to: an object file, one of Metadata's own
    /// files (Workspace.xml...) or the project's ".fspro"; empty for any other file.
    static QString metadataFolderOf(const QString &path, const QStringList &folders);
    /// The project written in `files` (path -> contents, the paths only for naming); files that are
    /// not ".xml" are passed over.
    static FmodProject parse(const QHash<QString, QByteArray> &files);
    /// Where `id` sits in Studio's browser: "event:/Folder/Name" for events, "bus:/" for buses,
    /// "bank:/", "parameter:/", "snapshot:/", "vca:/", the asset path for an audio file; just
    /// its name otherwise. Empty for an id the project does not have.
    static QString pathOf(const FmodProject &project, const QString &id);
    /// The part `id` is, as the change list names it.
    static FmodPart partOf(const FmodProject &project, const QString &id);
    /// What differs from `before` to `now`.
    static FmodChanges compare(const FmodProject &before, const FmodProject &now);
    /// A value as a person reads it: numbers shortened ("0.28699999999999998" -> "0.287"),
    /// everything else as written.
    static QString valueText(const QString &value);
    /// The events that play the audio file at `assetPath` (its path inside the project's Assets folder,
    /// as Studio writes it), by their paths, sorted.
    static QStringList eventsUsing(const FmodProject &project, const QString &assetPath);
    /// Where the file `absolutePath` sits in an FMOD project on disk: the project's folder (the nearest
    /// folder above it with an ".fspro" and a Metadata folder) and its path inside that project's Assets
    /// folder. Both empty when it isn't an FMOD project's asset. Reads folders.
    static QPair<QString, QString> assetOnDisk(const QString &absolutePath);
    /// The project in the FMOD project folder `projectFolder` as it is on disk. Reads files: run it off
    /// the interface's thread.
    static FmodProject readOnDisk(const QString &projectFolder);
    /// The folder Studio builds banks into for `project` in the folder `projectFolder` (its Build folder
    /// unless the project chose another), clean and absolute, without the platform's folder.
    static QString builtBanksFolder(const FmodProject &project, const QString &projectFolder);
    /// The folder of each platform the project builds for ("Desktop", "Mobile"), inside builtBanksFolder.
    static QStringList platformFolders(const FmodProject &project);
    /// The bank's name in a built bank's file name: "SFX.assets.bank" -> "SFX"; empty for another file.
    static QString bankNameOfFile(const QString &fileName);
    /// The Bank named `name` ("Master.strings.bank" names the master bank), or empty.
    static QString bankNamed(const FmodProject &project, const QString &name);
    /// The events assigned to the bank `bankId`, by path, sorted.
    static QStringList eventsInBank(const FmodProject &project, const QString &bankId);
    /// The banks (ids) the event `eventId` is assigned to.
    static QStringList banksOf(const FmodProject &project, const QString &eventId);
    /// The project and bank the built bank `absolutePath` came from, found among the FMOD projects under
    /// `root` (".fspro" files up to four folders down) whose build folder holds it. Reads files: run it
    /// off the interface's thread.
    static FmodBuiltBank builtBankOnDisk(const QString &absolutePath, const QString &root);
    /// The banks (by path, sorted) that hold an event `changes` added or changed in `now` but that none of
    /// `changedBankFiles` (file names of built banks that changed alongside) is a build of.
    static QStringList banksNotBuilt(const FmodProject &now, const FmodChanges &changes, const QStringList &changedBankFiles);
    /// Which of the kept copies of older projects (folder name -> when it was last used) to remove so
    /// only the `keep` used most lately stay; `inUse` is never removed.
    static QStringList copiesToForget(const QHash<QString, QDateTime> &lastUsed, int keep, const QString &inUse = {});
    /// What changed inside the bank named `bankName` ("SFX", "Master" for a strings bank) from `before`
    /// to `now`, with `changes` = compare(before, now).
    static FmodBankChange bankChanges(const FmodProject &before, const FmodProject &now, const QString &bankName,
                                      const FmodChanges &changes);
    /// Whether a part of class `className` only holds other parts together and is left out of
    /// the way to a change (EventMixer, effect chains, automation curves).
    static bool isPlumbing(const QString &className);
};

} // namespace gitease::core
