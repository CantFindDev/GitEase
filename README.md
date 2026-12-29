<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="Logo/brand/lockup/gitease-lockup-horizontal-on-dark.svg">
    <img src="Logo/brand/lockup/gitease-lockup-horizontal.svg" alt="GitEase" width="420">
  </picture>
</p>

<p align="center">
  <b>Version history for people who make things.</b><br>
  Save your project, go back to any moment and work as a team, without learning Git first.
</p>

<p align="center">
  <a href="LICENSE"><img alt="Licence: GPL v3 or later" src="https://img.shields.io/badge/licence-GPL--3.0--or--later-3DBB62"></a>
  <img alt="Windows, macOS and Linux" src="https://img.shields.io/badge/Windows%20%C2%B7%20macOS%20%C2%B7%20Linux-1F74C2">
  <img alt="C++20 and Qt 6.8" src="https://img.shields.io/badge/C%2B%2B20%20%C2%B7%20Qt%206.8-23262F">
  <img alt="Status: early preview" src="https://img.shields.io/badge/status-early%20preview-D9A066">
</p>

<p align="center">
  <a href="#what-you-get">Features</a> ·
  <a href="#build-it-yourself">Build it</a> ·
  <a href="resources/manual/en">Documentation</a> ·
  <a href="CONTRIBUTING.md">Contribute</a> ·
  <a href="SECURITY.md">Security</a>
</p>

![The GitEase window: the project's timeline on the left, changed files in the middle](resources/manual/en/images/window.png)

GitEase is a desktop Git client for artists, designers, writers and game makers. It is real Git underneath, so
programmers on the same project keep using whatever they like. What changes is everything you see: plain words,
buttons that say what they do, and a safety copy before anything risky.

> [!NOTE]
> GitEase is an **early preview** (0.1.0). Windows is the main platform; macOS and Linux build too but are less
> tested. Any packages on the [Releases](https://github.com/CantFindDev/GitEase/releases) page are not signed yet, so
> Windows and macOS warn before opening them.

## Nothing is ever lost

```mermaid
flowchart LR
    A[Your folder] -->|Save| B[Snapshot]
    B -->|Sync| C[Your team]
    C -->|Sync| A
    A -.->|before anything risky| D[(Safety copy)]
    D -.->|Bring back| A
```

Discarding, switching, syncing, restoring: GitEase first keeps a copy and then offers **Undo** or **Bring back**.
Force pushes, hard resets and other sharp edges are simply not there, unless you turn on Advanced mode and ask for
them.

## Plain words

| In GitEase | In Git |
|---|---|
| Snapshot | Commit |
| Version | Branch |
| Sync | Fetch, rebase or merge, push |
| Put aside | Stash |
| Bring in | Merge |
| Reserve a file | `git lfs lock` |
| You and someone else changed the same file | Merge conflict |

Curious about the real thing? Advanced mode can switch every label to Git's own words, so the app teaches instead of
hiding.

## What you get

### See your project's story

Every version of the project on one canvas you can pan and zoom, with who did what and where the lines meet.

![All versions: the project's versions drawn as a graph of cards](resources/manual/en/images/all-versions.png)

### Settle a clash without panic

When two people change the same file, GitEase shows both sides and asks. Keep yours, keep theirs, keep both, or
combine them line by line.

![The same file changed by two people, with the choices for each file](resources/manual/en/images/same-file.png)

### Look inside the files you really use

Before and after for pictures and Photoshop files, video, 3D models, Unity materials and Shader Graphs, FMOD Studio
projects, MIDI, Markdown and code. No other program needed.

![The Content Viewer comparing a picture before and after](resources/manual/en/images/viewer.png)

### Work as a team

Leave notes on a file or a snapshot and mention people, reserve a file so nobody else edits it, and see who is working
on what.

![Notes shown as cards under their snapshot](resources/manual/en/images/notes.png)

### And also

- **Big files handled for you.** Photoshop, video and 3D files are stored with Git LFS, set up in a few clicks.
- **A warning before a password or key is saved** into the project.
- **GitHub, GitLab or any Git server.** GitEase has no account and no server of its own; sign-ins live in your
  computer's own keychain.
- **Actions**: chain Git commands into a button, with values and conditions (Advanced mode).
- **A hands-on tutorial** in a practice project, and a full manual in the Help menu.
- **Dark and light themes**, plus a theme editor for your own.

![The light theme: the Activity page, with who saved how much and when](.github/images/light-theme.png)

## Build it yourself

You need CMake 3.25+, Ninja, Qt 6.8.3 and a C++20 compiler. On Windows with Visual Studio 2022:

```powershell
git clone https://github.com/CantFindDev/GitEase.git
cd GitEase
python -m pip install aqtinstall
python -m aqt install-qt windows desktop 6.8.3 win64_msvc2022_64 -m qtmultimedia qtimageformats qtshadertools qtquicktimeline qtquick3d -O C:\Qt
powershell -NoProfile -ExecutionPolicy Bypass -File tools\build-windows.ps1
build\windows-msvc-debug\bin\GitEase.exe
```

[BUILDING.md](BUILDING.md) has the macOS and Linux steps, the tests, packaging, and what to do when
something fails.

## Find your way around

| Folder | What is in it |
|---|---|
| [`src/`](src) | The program: `platform` ← `core` (all Git work, no widgets) ← `ui` ← `app` |
| [`resources/`](resources) | Wording, themes, icons, the manual, the tutorial: change these without touching C++ |
| [`tests/`](tests) | One Qt Test program per area, running on throwaway repositories |
| [`tools/`](tools) | Build, check and packaging scripts |
| [`Logo/`](Logo/BRAND-GUIDELINES.md), [`appicons/`](appicons) | The brand, the mascot and the program's icons |
| [`third_party/`](third_party), [`cmake/`](cmake), [`packaging/`](packaging) | Bundled libraries, build modules and installers |

## Helping out

Bug reports, wording fixes, translations, themes and code are all welcome: start with
[CONTRIBUTING.md](CONTRIBUTING.md). Found a security problem? Please report it privately, as
[SECURITY.md](SECURITY.md) explains.

## Licence

GitEase is free software under the [GNU General Public License, version 3 or later](LICENSE). The projects it is built
on, and their licences, are listed in [resources/licenses/LICENSES.md](resources/licenses/LICENSES.md).

<p align="center">
  <img src="Logo/emotions/capybara-happy.svg" alt="The GitEase capybara, happy" width="96"><br>
  <sub>Stay calm. It's all saved.</sub>
</p>
