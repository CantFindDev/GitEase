# Building GitEase

## What you need

| | Windows 10/11 x64 | macOS | Linux x64 |
|---|---|---|---|
| Compiler | Visual Studio 2022, "Desktop development with C++" | Xcode Command Line Tools | GCC with C++20 (CI uses Ubuntu 22.04) |
| CMake 3.25+ and Ninja | Come with Visual Studio | `brew install cmake ninja` | `pip install cmake ninja`, or your distribution's |
| Git 2.30+ and Python 3 | [git-scm.com](https://git-scm.com), [python.org](https://www.python.org) | `brew install git git-lfs python` | your distribution's `git git-lfs python3` |
| Qt | 6.8.3 with five add-ons (below) | same | same |

Budget about 5 GB for Qt and one build.

## Windows

```powershell
git clone https://github.com/CantFindDev/GitEase.git
cd GitEase

# Qt, without a Qt account (once)
python -m pip install aqtinstall
python -m aqt install-qt windows desktop 6.8.3 win64_msvc2022_64 -m qtmultimedia qtimageformats qtshadertools qtquicktimeline qtquick3d -O C:\Qt

# Optional: the Git and Git LFS that GitEase ships with (once). Without them it uses yours.
powershell -NoProfile -ExecutionPolicy Bypass -File tools\fetch-runtime.ps1

# Build, then run
powershell -NoProfile -ExecutionPolicy Bypass -File tools\build-windows.ps1
build\windows-msvc-debug\bin\GitEase.exe
```

The first build takes a while and prints nothing until it is done; later ones only build what changed.

| Option of `build-windows.ps1` | What it does |
|---|---|
| `-Test` | Runs every test after building |
| `-Target tst_online` | Builds one program only |
| `-Preset windows-msvc-release` | A Release build |
| `-VisualStudio "<folder>"` | For an edition other than Community, for example `...\2022\Professional` |

**CLion or Visual Studio:** open the folder and pick the preset `windows-msvc-debug`.

## macOS

```sh
git clone https://github.com/CantFindDev/GitEase.git
cd GitEase
python3 -m venv ~/.aqt && ~/.aqt/bin/pip install aqtinstall
~/.aqt/bin/aqt install-qt mac desktop 6.8.3 clang_64 -m qtmultimedia qtimageformats qtshadertools qtquicktimeline qtquick3d -O ~/Qt
export CMAKE_PREFIX_PATH=~/Qt/6.8.3/macos

cmake --preset macos-debug
cmake --build --preset macos-debug
open build/macos-debug/bin/GitEase.app
```

## Linux

```sh
sudo apt-get install -y build-essential libgl1-mesa-dev libegl1 libxkbcommon0 libfontconfig1 libdbus-1-3 libsecret-1-dev pkg-config
git clone https://github.com/CantFindDev/GitEase.git
cd GitEase
python3 -m venv ~/.aqt && ~/.aqt/bin/pip install aqtinstall
~/.aqt/bin/aqt install-qt linux desktop 6.8.3 linux_gcc_64 -m qtmultimedia qtimageformats qtshadertools qtquicktimeline qtquick3d -O ~/Qt
export CMAKE_PREFIX_PATH=~/Qt/6.8.3/gcc_64

cmake --preset linux-debug
cmake --build --preset linux-debug
./build/linux-debug/bin/GitEase
```

## Tests and checks

```sh
ctest --preset windows-msvc-debug       # or macos-debug, linux-debug
python tools/check-wording.py           # every wording key exists
python tools/check-icons.py             # every icon exists
python tools/check-translations.py      # translations match English
python tools/check-secrets.py           # no keys or passwords; --history for everything ever saved
```

Tests work on throwaway repositories in your temporary folder. Some use GitEase's own settings on this computer, so close
GitEase first.

The tests start Git thousands of times, which a virus scanner can slow down a lot. A test that reports `Timeout` has not
failed: start its program on its own instead (`build\windows-msvc-debug\bin\tst_history.exe`).

`tst_uishots` pictures the whole interface when it is told where to put the pictures:

```powershell
$env:GITEASE_UI_SHOTS = "$env:TEMP\shots"; $env:GITEASE_UI_THEME = "light"
build\windows-msvc-debug\bin\tst_uishots.exe
```

## Packages

| System | Command, after a Release build | Makes |
|---|---|---|
| Windows | `tools\package-windows.ps1` (the installer needs Inno Setup 6) | `dist\*.zip`, `dist\*-setup.exe` |
| macOS | `tools/package-macos.sh` | `dist/*.dmg` |
| Linux | `tools/package-linux.sh` (needs `linuxdeploy` and its Qt plugin) | `dist/*.AppImage` |

Pushing a `v*` tag builds all three on GitHub and attaches them to a **draft** release.

## When something fails

| You see | Do this |
|---|---|
| `CONFIGURE FAILED` and Qt is not found | Install Qt to `C:\Qt`, or in a Visual Studio developer prompt run `cmake --preset windows-msvc-debug -DCMAKE_PREFIX_PATH=<your Qt>\6.8.3\msvc2022_64` once |
| `Quick3D` or `Multimedia` not found | One of the five add-ons is missing: run the `aqt` line again |
| `Microsoft.VisualStudio.DevShell.dll` not found | Pass your Visual Studio folder with `-VisualStudio` |
| `CMakeCache.txt directory is different` | The project folder moved: delete `build\` and build again |
| `LNK1168` | GitEase is still running: close it |
| A magenta square or text in the app | A colour or icon name is missing from the theme: run `check-icons.py` |
