param(
    [string]$Preset = "windows-msvc-debug",
    [string]$Target = "",
    [switch]$Test,
    [string]$VisualStudio = "C:\Program Files\Microsoft Visual Studio\2022\Community"
)

# Configures and builds GitEase with MSVC + Ninja inside a Visual Studio developer environment that only
# exists for this process (no system or PATH changes), with warnings as errors. -Test also runs CTest.
$repo = Split-Path -Parent $PSScriptRoot
Import-Module "$VisualStudio\Common7\Tools\Microsoft.VisualStudio.DevShell.dll"
Enter-VsDevShell -VsInstallPath $VisualStudio -SkipAutomaticLocation -DevCmdArguments "-arch=amd64 -host_arch=amd64" 2>$null | Out-Null
Set-Location $repo

$configureLog = Join-Path $env:TEMP "gitease-configure.log"
cmake --preset $Preset -DGITEASE_WARNINGS_AS_ERRORS=ON *> $configureLog
if ($LASTEXITCODE -ne 0) { Get-Content $configureLog | Select-Object -Last 30; "CONFIGURE FAILED"; exit 1 }

$buildArgs = @("--build", "--preset", $Preset)
if ($Target) { $buildArgs += @("--target", $Target) }
$output = & cmake @buildArgs 2>&1 | ForEach-Object { "$_" }
$output | Where-Object { $_ -match "error C|error:|warning C|FAILED:|LNK\d{4}|fatal error" } | Select-Object -First 40
if ($LASTEXITCODE -ne 0) { "BUILD FAILED"; exit 1 }
"BUILD OK"

if ($Test) {
    ctest --preset $Preset 2>&1 | ForEach-Object { "$_" } | Where-Object { $_ -match "Test\s+#|tests passed|FAIL|\*\*\*" }
}
