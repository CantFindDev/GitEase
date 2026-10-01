param(
    [string]$Qt = "C:\Qt\6.8.3\msvc2022_64",
    [string]$Build = "",
    [string]$CLion = "C:\Program Files\JetBrains\CLion 2025.3.1.1"
)

# Compiles every non-Windows source with CLion's bundled GCC and runs Clang diagnostics (clang-tidy) on them with
# the same warning flags as CI, to catch GCC/Clang-only warnings before pushing. Needs a Debug build first
# (for generated headers and the moc output of tests). Nothing is linked or written to the project.
$repo = Split-Path -Parent $PSScriptRoot
if (-not $Build) { $Build = Join-Path $repo "build\windows-msvc-debug" }
$mingw = "$CLion\bin\mingw"
$gcc = "$mingw\bin\g++.exe"
$tidy = "$CLion\bin\clang\win\x64\bin\clang-tidy.exe"
$gccInc = (Get-ChildItem "$mingw\lib\gcc\x86_64-w64-mingw32" -Directory | Select-Object -First 1).FullName + "\include"
$env:PATH = "$mingw\bin;$env:PATH"

$warnings = @("-std=c++20", "-Wall", "-Wextra", "-Wpedantic", "-Wshadow", "-Wnon-virtual-dtor", "-Wno-missing-field-initializers",
              "-DQT_CORE_LIB", "-DQT_GUI_LIB", "-DQT_WIDGETS_LIB", "-DQT_CONCURRENT_LIB", "-DQT_NETWORK_LIB", "-DQT_TESTLIB_LIB",
              "-DQT_MULTIMEDIA_LIB", "-DQT_MULTIMEDIAWIDGETS_LIB", "-DQT_QML_LIB", "-DQT_QUICK_LIB", "-DQT_QUICKWIDGETS_LIB")
$qtInc = @("-isystem", "$Qt\include")
foreach ($module in "QtCore", "QtGui", "QtWidgets", "QtConcurrent", "QtNetwork", "QtSvg", "QtTest",
                   "QtMultimedia", "QtMultimediaWidgets", "QtQml", "QtQmlIntegration", "QtQmlMeta", "QtQmlModels",
                   "QtQuick", "QtQuickWidgets", "QtOpenGL") { $qtInc += @("-isystem", "$Qt\include\$module") }
$projectInc = @("-I$repo\src", "-I$repo\tests", "-I$Build\src\generated", "-isystem", "$repo\third_party\TinySoundFont")

# Keychain sources need each system's own SDK (Security.framework, libsecret); CI compiles them.
$files = Get-ChildItem "$repo\src", "$repo\tests" -Recurse -Filter *.cpp | Where-Object { $_.Name -notmatch "^(platform_win|keychain_\w+)\.cpp$" }
$clean = $true
foreach ($file in $files) {
    $extra = @()
    if ($file.Name -like "tst_*") { $extra = @("-I$Build\tests\$($file.BaseName)_autogen\include") }
    # The Photoshop plugin includes its own .moc, which lives in its target's autogen folder.
    if ($file.Name -eq "PsdPlugin.cpp") { $extra = @("-I$Build\src\gitease_psd_autogen\include") }
    # ModelMeasure reads Qt Quick 3D's importer through its private headers (see the file).
    if ($file.Name -eq "ModelMeasure.cpp") {
        foreach ($module in "QtQuick3DAssetImport", "QtQuick3DAssetUtils", "QtQuick3DUtils", "QtQuick3D",
                            "QtQuick3DRuntimeRender", "QtCore", "QtGui", "QtQml", "QtQuick") {
            $extra += @("-isystem", "$Qt\include\$module", "-isystem", "$Qt\include\$module\6.8.3",
                        "-isystem", "$Qt\include\$module\6.8.3\$module")
        }
    }

    # A real compile (not -fsyntax-only): some warnings, e.g. unused functions, only appear then.
    $gccOut = & $gcc -c -o NUL @warnings @projectInc @extra @qtInc $file.FullName 2>&1 | ForEach-Object { "$_" } |
        Where-Object { $_ -match "(warning|error):" }
    $clangOut = & $tidy "--checks=-*,clang-diagnostic-*,misc-definitions-in-headers" $file.FullName -- `
        --target=x86_64-w64-windows-gnu -nostdinc++ @warnings `
        -isystem "$gccInc\c++" -isystem "$gccInc\c++\x86_64-w64-mingw32" -isystem "$gccInc\c++\backward" -isystem $gccInc `
        -isystem "$mingw\x86_64-w64-mingw32\include" @projectInc @extra @qtInc 2>&1 | ForEach-Object { "$_" } |
        Where-Object { $_ -match ": (warning|error):" }
    # Qt Quick 3D's private headers pull in x86 intrinsics, and clang cannot read GCC 13's own
    # intrinsic headers (__builtin_ia32_* it does not have). GCC above still compiles the file fully.
    if ($file.Name -eq "ModelMeasure.cpp") { $clangOut = @() }

    if ($gccOut -or $clangOut) {
        $clean = $false
        "=== $($file.Name)"
        $gccOut | Select-Object -First 5 | ForEach-Object { "  gcc:   $_" }
        $clangOut | Select-Object -First 5 | ForEach-Object { "  clang: $_" }
    }
}
if ($clean) { "PORTABLE CHECK CLEAN ($($files.Count) files)" } else { exit 1 }
