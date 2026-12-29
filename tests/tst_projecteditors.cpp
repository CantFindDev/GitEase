#include "core/launch/ProjectEditors.h"
#include "core/local/ProjectConfig.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

using namespace gitease::core;
namespace pe = gitease::core::ProjectEditors;

namespace {

/// Writes `contents` to `relative` under `root`, making its folders.
void put(const QString &root, const QString &relative, const QByteArray &contents = {})
{
    const QString path = QDir(root).filePath(relative);
    QDir().mkpath(QFileInfo(path).path());
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(contents);
}

/// Makes `relative` under `root` an executable file, like an installed program.
[[maybe_unused]] void putProgram(const QString &root, const QString &relative)
{
    put(root, relative, "#!/bin/sh\n");
    QFile::setPermissions(QDir(root).filePath(relative), QFile::permissions(QDir(root).filePath(relative)) | QFileDevice::ExeOwner);
}

/// Gives `relative` under `root` the modification time `msecs` after the epoch.
void touch(const QString &root, const QString &relative, qint64 msecs)
{
    QFile file(QDir(root).filePath(relative));
    QVERIFY(file.open(QIODevice::ReadWrite));
    QVERIFY(file.setFileTime(QDateTime::fromMSecsSinceEpoch(msecs), QFileDevice::FileModificationTime));
}

/// The paths of `entries`, in order.
QStringList pathsOf(const QList<pe::Entry> &entries)
{
    QStringList paths;
    for (const pe::Entry &entry : entries)
        paths << entry.path;
    return paths;
}

} // namespace

class TestProjectEditors : public QObject {
    Q_OBJECT

private slots:
    void kindsAreKnownByEndingAndName()
    {
        QCOMPARE(pe::kindOfName(QStringLiteral("Beat.FLP"), false)->id, QStringLiteral("flstudio"));
        QCOMPARE(pe::kindOfName(QStringLiteral("project.godot"), false)->id, QStringLiteral("godot"));
        QCOMPARE(pe::kindOfName(QStringLiteral("Game.uproject"), false)->id, QStringLiteral("unreal"));
        QCOMPARE(pe::kindOfName(QStringLiteral("App.xcodeproj"), true)->id, QStringLiteral("xcode"));
        QVERIFY(!pe::kindOfName(QStringLiteral("App.xcodeproj"), false)); // only the folder is a project
        QVERIFY(!pe::kindOfName(QStringLiteral("notes.txt"), false));
        QVERIFY(!pe::kindOfName(QStringLiteral(".flp"), false));
        for (const pe::Kind &kind : pe::kinds())
            QVERIFY2(pe::kindById(kind.id) == &kind, qPrintable(kind.id));
    }

    void versionsAreReadFromProjectFiles()
    {
        QCOMPARE(pe::unityVersion("m_EditorVersion: 2022.3.10f1\nm_EditorVersionWithRevision: 2022.3.10f1 (ff3792e53c62)\n"),
                 QStringLiteral("2022.3.10f1"));
        QCOMPARE(pe::unityVersion("nothing here"), QString());
        QCOMPARE(pe::godotVersion("config_version=5\n\n[application]\nconfig/features=PackedStringArray(\"4.2\", \"Forward Plus\")\n"),
                 QStringLiteral("4.2"));
        QCOMPARE(pe::godotVersion("config_version=4\n"), QStringLiteral("3"));
        QCOMPARE(pe::godotVersion("config_version=5\n"), QStringLiteral("4"));
        QCOMPARE(pe::unrealVersion(R"({"FileVersion": 3, "EngineAssociation": "5.3"})"), QStringLiteral("5.3"));
        // A project tied to an engine built from source names it by an id: no version to look for.
        QCOMPARE(pe::unrealVersion(R"({"EngineAssociation": "{4A3E6C1B-0000-0000-0000-000000000000}"})"), QString());
    }

    void aUnityProjectIsItsFolderAndComesBeforeItsSolution()
    {
        QTemporaryDir root;
        put(root.path(), QStringLiteral("ProjectSettings/ProjectVersion.txt"), "m_EditorVersion: 6000.0.23f1\n");
        put(root.path(), QStringLiteral("Assets/Art/hero.psd"));
        put(root.path(), QStringLiteral("Assets/Sounds/Game.fspro")); // inside Assets: Unity's own data
        put(root.path(), QStringLiteral("Library/cache.blend"));
        put(root.path(), QStringLiteral("My Game.sln"));
        put(root.path(), QStringLiteral("Audio/Game Sounds.fspro"));
        const QList<pe::Entry> found = pe::find(root.path());
        QCOMPARE(pathsOf(found), (QStringList{QString(), QStringLiteral("Audio/Game Sounds.fspro"), QStringLiteral("My Game.sln")}));
        QCOMPARE(found.first().kind, QStringLiteral("unity"));
        QCOMPARE(found.first().version, QStringLiteral("6000.0.23f1"));
    }

    void artCountsOnlyWhenNothingElseIsThere()
    {
        QTemporaryDir root;
        put(root.path(), QStringLiteral("Scenes/Forest.blend"));
        put(root.path(), QStringLiteral("cover.psd"));
        QCOMPARE(pe::find(root.path()).size(), 2);
        put(root.path(), QStringLiteral("Songs/Theme.flp"));
        QCOMPARE(pathsOf(pe::find(root.path())), QStringList{QStringLiteral("Songs/Theme.flp")});
    }

    void songsNearerTheTopAndNewerComeFirst()
    {
        QTemporaryDir root;
        put(root.path(), QStringLiteral("Old.flp"));
        put(root.path(), QStringLiteral("New.flp"));
        put(root.path(), QStringLiteral("Stems/Deep.flp"));
        put(root.path(), QStringLiteral("Backup/New (autosave).flp"));
        put(root.path(), QStringLiteral("a/b/c/d/TooDeep.flp"));
        touch(root.path(), QStringLiteral("Old.flp"), 1'000'000);
        touch(root.path(), QStringLiteral("New.flp"), 2'000'000);
        QCOMPARE(pathsOf(pe::find(root.path())), (QStringList{QStringLiteral("New.flp"), QStringLiteral("Old.flp"), QStringLiteral("Stems/Deep.flp")}));
    }

    void nothingInsideAProjectThatIsAFolder()
    {
        QTemporaryDir root;
        put(root.path(), QStringLiteral("Song.logicx/Alternatives/000/ProjectData"));
        put(root.path(), QStringLiteral("Song.logicx/Resources/inner.flp"));
        QCOMPARE(pathsOf(pe::find(root.path())), QStringList{QStringLiteral("Song.logicx")});
    }

    void theTeamsChoiceWinsWhileItIsThere()
    {
        QTemporaryDir root;
        put(root.path(), QStringLiteral("A.flp"));
        put(root.path(), QStringLiteral("B.flp"));
        put(root.path(), QStringLiteral("readme.txt"));
        const QList<pe::Entry> found = pe::find(root.path());
        QCOMPARE(pe::mainEntry(found, std::nullopt, root.path())->path, found.first().path);
        QCOMPARE(pe::mainEntry(found, QStringLiteral("B.flp"), root.path())->path, QStringLiteral("B.flp"));
        // A file no kind knows, chosen by hand, opens with the computer's own program.
        const std::optional<pe::Entry> byHand = pe::mainEntry(found, QStringLiteral("readme.txt"), root.path());
        QCOMPARE(byHand->path, QStringLiteral("readme.txt"));
        QVERIFY(byHand->kind.isEmpty());
        // Gone since: back to the one found.
        QCOMPARE(pe::mainEntry(found, QStringLiteral("Gone.flp"), root.path())->path, found.first().path);
        QVERIFY(!pe::mainEntry({}, std::nullopt, root.path()));
    }

    void theChoiceIsKeptInTheSharedSettings()
    {
        const QByteArray before = R"({"project": {"name": "Demo"}})";
        const QByteArray after = ProjectConfig::withMainFile(before, QStringLiteral("Songs/Main.flp"));
        QCOMPARE(ProjectConfig::mainFile(after), std::optional<QString>(QStringLiteral("Songs/Main.flp")));
        QCOMPARE(ProjectConfig::look(after).name, QStringLiteral("Demo"));
        QCOMPARE(ProjectConfig::mainFile(ProjectConfig::withMainFile(after, QString())), std::optional<QString>(QString()));
        QVERIFY(!ProjectConfig::mainFile(ProjectConfig::withMainFile(after, std::nullopt)));
        QVERIFY(!ProjectConfig::mainFile(before));
    }

    void theProgramChosenByHandIsKeptOnThisComputer()
    {
        QTemporaryDir local;
        QCOMPARE(pe::chosenProgram(local.path(), QStringLiteral("godot")), QString());
        QVERIFY(pe::setChosenProgram(local.path(), QStringLiteral("godot"), QStringLiteral("/opt/godot/godot")));
        QVERIFY(pe::setChosenProgram(local.path(), QString(), QStringLiteral("/usr/bin/kate")));
        QCOMPARE(pe::chosenProgram(local.path(), QStringLiteral("godot")), QStringLiteral("/opt/godot/godot"));
        QCOMPARE(pe::chosenProgram(local.path(), QString()), QStringLiteral("/usr/bin/kate"));
        QVERIFY(pe::setChosenProgram(local.path(), QStringLiteral("godot"), QString()));
        QCOMPARE(pe::chosenProgram(local.path(), QStringLiteral("godot")), QString());
    }

    void theExactUnityIsFoundWhereUnityHubPutsIt()
    {
        QTemporaryDir computer;
        pe::Places places;
        places.home = computer.path();
        places.appData = QDir(computer.path()).filePath(QStringLiteral("AppData"));
        places.programFiles = {QDir(computer.path()).filePath(QStringLiteral("Program Files"))};
        const pe::Entry unity{QStringLiteral("unity"), QString(), QStringLiteral("2022.3.10f1"), 0};
        QVERIFY(pe::foundProgram(unity, computer.path(), pe::System::Windows, places).isEmpty());
        put(computer.path(), QStringLiteral("Program Files/Unity/Hub/Editor/2022.3.9f1/Editor/Unity.exe")); // close is not enough
        QVERIFY(pe::foundProgram(unity, computer.path(), pe::System::Windows, places).isEmpty());
        // Installed in a folder of the person's choosing, which Unity Hub writes down.
        put(computer.path(), QStringLiteral("AppData/UnityHub/secondaryInstallPath.json"),
            jsonString(QDir(computer.path()).filePath(QStringLiteral("D/Unity"))));
        put(computer.path(), QStringLiteral("D/Unity/2022.3.10f1/Editor/Unity.exe"));
        QCOMPARE(pe::foundProgram(unity, computer.path(), pe::System::Windows, places),
                 QDir(computer.path()).filePath(QStringLiteral("D/Unity/2022.3.10f1/Editor/Unity.exe")));
        put(computer.path(), QStringLiteral("Program Files/Unity/Hub/Editor/2022.3.10f1/Editor/Unity.exe"));
        QCOMPARE(pe::foundProgram(unity, computer.path(), pe::System::Windows, places),
                 QDir(computer.path()).filePath(QStringLiteral("Program Files/Unity/Hub/Editor/2022.3.10f1/Editor/Unity.exe")));
    }

    void godotOfTheProjectsMajorVersionIsFound()
    {
#ifdef Q_OS_WIN
        QSKIP("Windows has no executable bit to find a Linux program by");
#else
        QTemporaryDir computer;
        pe::Places places;
        places.home = computer.path();
        places.path = {QDir(computer.path()).filePath(QStringLiteral("bin"))};
        putProgram(computer.path(), QStringLiteral("bin/godot3"));
        putProgram(computer.path(), QStringLiteral("Downloads/Godot_v4.2.1-stable_linux.x86_64"));
        putProgram(computer.path(), QStringLiteral("Downloads/Godot_v4.2.1-stable_mono_linux_x86_64/Godot_v4.2.1-stable_mono_linux.x86_64"));
        put(computer.path(), QStringLiteral("game/project.godot"), "config_version=5\n");
        const pe::Entry godot{QStringLiteral("godot"), QStringLiteral("game/project.godot"), QStringLiteral("4"), 0};
        QCOMPARE(pe::foundProgram(godot, computer.path(), pe::System::Linux, places),
                 QDir(computer.path()).filePath(QStringLiteral("Downloads/Godot_v4.2.1-stable_linux.x86_64")));
        // A project written in C# needs the .NET build.
        put(computer.path(), QStringLiteral("game/Game.csproj"));
        QVERIFY(pe::foundProgram(godot, computer.path(), pe::System::Linux, places).contains(QLatin1String("mono")));
        const pe::Entry godot3{QStringLiteral("godot"), QStringLiteral("game/project.godot"), QStringLiteral("3"), 0};
        QCOMPARE(pe::foundProgram(godot3, computer.path(), pe::System::Linux, places), QDir(computer.path()).filePath(QStringLiteral("bin/godot3")));
#endif
    }

    void howEachKindIsStarted()
    {
        const QString root = QDir::cleanPath(QDir::tempPath() + QStringLiteral("/My Game"));
        const pe::Entry song{QStringLiteral("flstudio"), QStringLiteral("Songs/Theme.flp"), QString(), 0};
        const pe::LaunchPlan byComputer = pe::plan(song, root, QString(), pe::System::Windows);
        QVERIFY(byComputer.program.isEmpty());
        QCOMPARE(byComputer.openFile, root + QStringLiteral("/Songs/Theme.flp"));

        const pe::LaunchPlan byHand = pe::plan(song, root, QStringLiteral("/Applications/FL Studio.app"), pe::System::Mac);
        QCOMPARE(byHand.program, QStringLiteral("/usr/bin/open"));
        QCOMPARE(byHand.arguments, (QStringList{QStringLiteral("-a"), QStringLiteral("/Applications/FL Studio.app"), QDir::toNativeSeparators(root + QStringLiteral("/Songs/Theme.flp"))}));

        const pe::Entry unity{QStringLiteral("unity"), QString(), QStringLiteral("6000.0.23f1"), 0};
        const pe::LaunchPlan editor = pe::plan(unity, root, QStringLiteral("/x/Unity"), pe::System::Linux);
        QCOMPARE(editor.program, QStringLiteral("/x/Unity"));
        QCOMPARE(editor.arguments, (QStringList{QStringLiteral("-projectPath"), QDir::toNativeSeparators(root)}));
        QCOMPARE(editor.workingFolder, root);
        const pe::LaunchPlan editorApp = pe::plan(unity, root, QStringLiteral("/Applications/Unity/Hub/Editor/6000.0.23f1/Unity.app"), pe::System::Mac);
        QCOMPARE(editorApp.arguments.mid(0, 4), (QStringList{QStringLiteral("-n"), QStringLiteral("-a"),
                                                              QStringLiteral("/Applications/Unity/Hub/Editor/6000.0.23f1/Unity.app"), QStringLiteral("--args")}));

        const pe::Entry godot{QStringLiteral("godot"), QStringLiteral("game/project.godot"), QStringLiteral("4.2"), 0};
        QCOMPARE(pe::plan(godot, root, QStringLiteral("/x/godot"), pe::System::Linux).arguments,
                 (QStringList{QStringLiteral("-e"), QStringLiteral("--path"), QDir::toNativeSeparators(root + QStringLiteral("/game"))}));
        QVERIFY(pe::needsProgram(unity) && pe::needsProgram(godot) && !pe::needsProgram(song));
    }

private:
    /// `text` written as a JSON string, the way Unity Hub writes its folder.
    static QByteArray jsonString(const QString &text)
    {
        QByteArray escaped = text.toUtf8();
        escaped.replace("\\", "\\\\");
        return "\"" + escaped + "\"";
    }
};

QTEST_GUILESS_MAIN(TestProjectEditors)
#include "tst_projecteditors.moc"
