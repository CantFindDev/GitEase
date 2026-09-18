# Downloads the Git and Git LFS builds GitEase ships with, so the people who use it never have to
# install anything themselves. Versions and checksums are pinned in tools/runtime.json; a download
# whose sha256 doesn't match is thrown away.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File tools\fetch-runtime.ps1
#   ... -Platform windows-x64 -Force        # fetch again even if it is already there
#
# Everything lands in third_party/runtime/<platform>/, which is not part of the repository.
[CmdletBinding()]
param(
    [string]$Platform = "windows-x64",
    [switch]$Force
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$manifestPath = Join-Path $PSScriptRoot "runtime.json"
$target = Join-Path $root "third_party\runtime\$Platform"
$cache = Join-Path $root "third_party\downloads"

$manifest = Get-Content $manifestPath -Raw | ConvertFrom-Json
if (-not $manifest.PSObject.Properties.Name.Contains($Platform)) {
    throw "runtime.json has nothing for '$Platform'. It knows: $($manifest.PSObject.Properties.Name -join ', ')"
}

New-Item -ItemType Directory -Force -Path $target, $cache | Out-Null

function Get-Pinned($name, $part) {
    $file = Join-Path $cache (Split-Path -Leaf ([uri]$part.url).AbsolutePath)
    if (-not (Test-Path $file)) {
        Write-Host "Downloading $name $($part.version) ..."
        $previous = $ProgressPreference
        $ProgressPreference = "SilentlyContinue"   # a progress bar makes this many times slower
        try { Invoke-WebRequest -Uri $part.url -OutFile $file -UseBasicParsing } finally { $ProgressPreference = $previous }
    } else {
        Write-Host "Already downloaded: $(Split-Path -Leaf $file)"
    }

    $actual = (Get-FileHash -Path $file -Algorithm SHA256).Hash.ToLowerInvariant()
    if ($actual -ne $part.sha256.ToLowerInvariant()) {
        Remove-Item $file -Force
        throw "$name does not match the checksum in runtime.json (got $actual). The download was removed."
    }
    return $file
}

# The archives keep everything in a folder named after the release; lift it to the top so the
# layout is the same whatever was downloaded.
function Move-ToTop($into, $executable) {
    if (Test-Path (Join-Path $into $executable)) { return }
    $found = Get-ChildItem -Path $into -Filter $executable -Recurse -File | Select-Object -First 1
    if (-not $found) { return }
    $folder = $found.Directory.FullName
    Get-ChildItem -Path $folder -Force | Move-Item -Destination $into -Force
    if ((Get-ChildItem -Path $folder -Force | Measure-Object).Count -eq 0) { Remove-Item $folder -Force }
}

function Expand-Pinned($file, $into, $kind) {
    if (Test-Path $into) { Remove-Item $into -Recurse -Force }
    New-Item -ItemType Directory -Force -Path $into | Out-Null
    # Windows' own tar unpacks both kinds. It is named by full path on purpose: a Git Bash tar
    # earlier on PATH reads "C:\..." as a hostname and refuses. It also warns about things it can't
    # reproduce (links, permissions) while leaving a perfectly good copy behind, so what counts is
    # whether files arrived, not the exit code. Expand-Archive is the fallback.
    $tar = Join-Path $env:SystemRoot "System32\tar.exe"
    $previous = $ErrorActionPreference
    $ErrorActionPreference = "Continue"
    try {
        if (Test-Path $tar) {
            if ($kind -eq "zip") { & $tar -xf $file -C $into } elseif ($kind -eq "tar.gz") { & $tar -xzf $file -C $into }
            else { throw "unknown archive kind '$kind'" }
        }
    } finally { $ErrorActionPreference = $previous }

    if ((Get-ChildItem -Path $into -Recurse -File -Force | Measure-Object).Count -eq 0) {
        if ($kind -ne "zip") { throw "could not unpack $file" }
        Expand-Archive -Path $file -DestinationPath $into -Force
    }
}

foreach ($name in $manifest.$Platform.PSObject.Properties.Name) {
    $part = $manifest.$Platform.$name
    $into = Join-Path $target $part.into
    $stamp = Join-Path $into ".version"
    if ((Test-Path $stamp) -and ((Get-Content $stamp -Raw).Trim() -eq $part.version) -and -not $Force) {
        Write-Host "$name $($part.version) is already in place."
        continue
    }
    $file = Get-Pinned $name $part
    Expand-Pinned $file $into $part.archive
    if ($name -eq "git-lfs") { Move-ToTop $into "git-lfs.exe" }
    Set-Content -Path $stamp -Value $part.version -Encoding utf8
    Write-Host "$name $($part.version) -> $into"
}

# `git lfs` looks in git's exec-path first and only then on PATH, so the copy that decides which
# Git LFS the bundled Git uses is the one in libexec/git-core. (MinGit brings an older git-lfs of
# its own along; this is what replaces it.) The one in cmd/ is there for anyone calling it directly.
$lfsExe = Join-Path $target "git-lfs\git-lfs.exe"
if (Test-Path $lfsExe) {
    foreach ($relative in @("git\mingw64\libexec\git-core", "git\mingw64\bin", "git\cmd")) {
        $folder = Join-Path $target $relative
        if (Test-Path $folder) {
            Copy-Item $lfsExe (Join-Path $folder "git-lfs.exe") -Force
            Write-Host "git-lfs -> $relative"
        }
    }
}

Write-Host ""
Write-Host "Ready: $target"
