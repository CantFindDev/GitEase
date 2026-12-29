param(
    [string]$Qt = "C:\Qt\6.8.3\msvc2022_64",
    [switch]$SkipBuild
)

# Builds the Release preset and packs GitEase for Windows (docs/11): a portable zip, and an installer when
# Inno Setup's ISCC.exe is installed. Everything lands in dist\. The version comes from CMakeLists.txt.
$ErrorActionPreference = "Stop"
$repo = Split-Path -Parent $PSScriptRoot
$version = (Select-String -Path "$repo\CMakeLists.txt" -Pattern '^\s+VERSION\s+([0-9.]+)' | Select-Object -First 1).Matches[0].Groups[1].Value
$name = "GitEase-$version-windows-x64"
$build = "$repo\build\windows-msvc-release\bin"
$dist = "$repo\dist"
$stage = "$dist\$name"

if (-not $SkipBuild) {
    & powershell -NoProfile -ExecutionPolicy Bypass -File "$repo\tools\build-windows.ps1" -Preset windows-msvc-release
    if ($LASTEXITCODE -ne 0) { throw "Release build failed" }
}
if (-not (Test-Path "$build\GitEase.exe")) { throw "No release build at $build" }

if (Test-Path $stage) { Remove-Item -Recurse -Force $stage }
New-Item -ItemType Directory -Force $stage | Out-Null
Copy-Item "$build\GitEase.exe" $stage
foreach ($folder in "resources", "runtime") {
    if (Test-Path "$build\$folder") { Copy-Item -Recurse "$build\$folder" "$stage\$folder" }
}
Get-ChildItem $build -Filter *.dll | Where-Object { $_.Name -notmatch '^Qt6' } | Copy-Item -Destination $stage

& "$Qt\bin\windeployqt.exe" --release --no-translations --compiler-runtime --qmldir "$repo\src\ui\qml" "$stage\GitEase.exe"
if ($LASTEXITCODE -ne 0) { throw "windeployqt failed" }
Copy-Item "$repo\resources\licenses\LICENSES.md" "$stage\LICENSES.md"
Copy-Item "$repo\LICENSE" "$stage\LICENSE.txt"

$zip = "$dist\$name.zip"
if (Test-Path $zip) { Remove-Item -Force $zip }
Compress-Archive -Path "$stage\*" -DestinationPath $zip
Write-Output "PORTABLE $zip"

$iscc = @("${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe", "$env:ProgramFiles\Inno Setup 6\ISCC.exe") | Where-Object { Test-Path $_ } | Select-Object -First 1
if ($iscc) {
    & $iscc "/DAppVersion=$version" "/DSourceDir=$stage" "/DOutputDir=$dist" "$repo\packaging\windows\GitEase.iss"
    if ($LASTEXITCODE -ne 0) { throw "Inno Setup failed" }
    Write-Output "INSTALLER $dist\GitEase-$version-windows-x64-setup.exe"
} else {
    Write-Output "INSTALLER skipped: Inno Setup 6 is not installed"
}
