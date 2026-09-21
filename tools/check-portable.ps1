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
              "-DQT_CORE_LIB", "-DQT_GUI_LIB", "-DQT_WIDGETS_LIB", "-DQT_CONCURRENT_LIB", "-DQT_NETWORK_LIB", "-DQT_TESTLIB_LIB")
$qtInc = @("-isystem", "$Qt\include")
foreach ($module in "QtCore", "QtGui", "QtWidgets", "QtConcurrent", "QtNetwork", "QtSvg", "QtTest") { $qtInc += @("-isystem", "$Qt\include\$module") }
$projectInc = @("-I$repo\src", "-I$repo\tests", "-I$Build\src\generated")

# Keychain sources need each system's own SDK (Security.framework, libsecret); CI compiles them.
$files = Get-ChildItem "$repo\src", "$repo\tests" -Recurse -Filter *.cpp | Where-Object { $_.Name -notmatch "^(platform_win|keychain_\w+)\.cpp$" }
$clean = $true
foreach ($file in $files) {
    $extra = @()
    if ($file.Name -like "tst_*") { $extra = @("-I$Build\tests\$($file.BaseName)_autogen\include") }

    # A real compile (not -fsyntax-only): some warnings, e.g. unused functions, only appear then.
    $gccOut = & $gcc -c -o NUL @warnings @projectInc @extra @qtInc $file.FullName 2>&1 | ForEach-Object { "$_" } |
        Where-Object { $_ -match "(warning|error):" }
    $clangOut = & $tidy "--checks=-*,clang-diagnostic-*,misc-definitions-in-headers" $file.FullName -- `
        --target=x86_64-w64-windows-gnu -nostdinc++ @warnings `
        -isystem "$gccInc\c++" -isystem "$gccInc\c++\x86_64-w64-mingw32" -isystem "$gccInc\c++\backward" -isystem $gccInc `
        -isystem "$mingw\x86_64-w64-mingw32\include" @projectInc @extra @qtInc 2>&1 | ForEach-Object { "$_" } |
        Where-Object { $_ -match ": (warning|error):" }

    if ($gccOut -or $clangOut) {
        $clean = $false
        "=== $($file.Name)"
        $gccOut | Select-Object -First 5 | ForEach-Object { "  gcc:   $_" }
        $clangOut | Select-Object -First 5 | ForEach-Object { "  clang: $_" }
    }
}
if ($clean) { "PORTABLE CHECK CLEAN ($($files.Count) files)" } else { exit 1 }
