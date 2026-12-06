# NETHER installer for Windows (PowerShell 5.1+).
#
#   irm https://github.com/Netherbound-Studios/NETHER-ENGINE/releases/latest/download/install.ps1 | iex
#
# Piped through iex it takes options from the environment: $env:NETHER_VERSION
# (a release, default the latest) and $env:NETHER_HOME (default %LOCALAPPDATA%\nether).
# Saved to a file it also takes parameters:
#   .\install.ps1 [-Version X.Y.Z] [-From NETHER-X.Y.Z-windows-x64.zip] [-NoModifyPath] [-Force] [-Uninstall]
#   (-Force reinstalls a version that is already installed)
#
# Layout (NETHER_HOME):
#   versions\<version>\   the runtime: nether.exe, nether_player.exe, docs, examples
#   bin\nether.cmd          runs the installed version; bin\ goes on the user PATH
#
# Downloads are checked against the release's SHA256SUMS. `nether update` runs the
# latest copy of this script again.

param(
    [string]$Version = $env:NETHER_VERSION,
    [string]$From = "",
    [switch]$NoModifyPath,
    [switch]$Force,
    [switch]$Uninstall
)

$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'  # Invoke-WebRequest's progress bar makes downloads very slow on 5.1
[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12

$Repo = if ($env:NETHER_REPO) { $env:NETHER_REPO } else { 'Netherbound-Studios/NETHER-ENGINE' }
$NetherHome = if ($env:NETHER_HOME) { $env:NETHER_HOME } else { Join-Path $env:LOCALAPPDATA 'nether' }
$BinDir = Join-Path $NetherHome 'bin'
$Platform = 'windows-x64'
if ($Version) { $Version = $Version.TrimStart('v') }

# throw, not exit: under `irm | iex` exit would close the user's PowerShell window
function Fail([string]$Message) { throw "nether install: error: $Message" }

function Get-UserPath { [Environment]::GetEnvironmentVariable('Path', 'User') }

function Set-UserPathEntry([bool]$Present) {
    $parts = @((Get-UserPath) -split ';' | Where-Object { $_ -and ($_.TrimEnd('\') -ne $BinDir.TrimEnd('\')) })
    if ($Present) { $parts = @($BinDir) + $parts }
    [Environment]::SetEnvironmentVariable('Path', ($parts -join ';'), 'User')
}

if ($Uninstall) {
    if (Test-Path $NetherHome) {
        Remove-Item -Recurse -Force $NetherHome
        Write-Host "Removed $NetherHome"
    } else {
        Write-Host "Nothing installed in $NetherHome"
    }
    Set-UserPathEntry $false
    Write-Host "Removed $BinDir from your PATH"
    return
}

$Temp = Join-Path ([IO.Path]::GetTempPath()) ("nether-install-" + [Guid]::NewGuid())
New-Item -ItemType Directory -Path $Temp | Out-Null
try {
    if ($From) {
        if (-not (Test-Path $From)) { Fail "no such file: $From" }
        $Zip = (Resolve-Path $From).Path
        $ZipName = Split-Path $Zip -Leaf
        if (-not $Version) {
            if ($ZipName -match '^NETHER-([0-9][0-9.]*)-.*\.zip$') { $Version = $Matches[1] }
            else { Fail "can't tell the version from '$ZipName'; add -Version" }
        }
    } else {
        if (-not $Version) {
            try {
                $release = Invoke-RestMethod -UseBasicParsing "https://api.github.com/repos/$Repo/releases/latest"
            } catch {
                Fail "no NETHER release found at https://github.com/$Repo/releases ($($_.Exception.Message))"
            }
            $Version = $release.tag_name.TrimStart('v')
        }
        # already there (`nether update` with nothing new): say so instead of reinstalling
        $shim = Join-Path $BinDir 'nether.cmd'
        if (-not $Force -and (Test-Path (Join-Path $NetherHome "versions\$Version\nether.exe")) -and
            (Test-Path $shim) -and ((Get-Content $shim -Raw) -like "*\versions\$Version\nether.exe*")) {
            Write-Host "NETHER $Version is already installed and up to date (-Force reinstalls it)."
            return
        }
        $ZipName = "NETHER-$Version-$Platform.zip"
        $Base = "https://github.com/$Repo/releases/download/v$Version"
        $Zip = Join-Path $Temp $ZipName
        Write-Host "Downloading NETHER $Version ($Platform)..."
        try {
            Invoke-WebRequest -UseBasicParsing "$Base/$ZipName" -OutFile $Zip
            Invoke-WebRequest -UseBasicParsing "$Base/SHA256SUMS" -OutFile (Join-Path $Temp 'SHA256SUMS')
        } catch {
            Fail "cannot download NETHER $Version for $Platform ($($_.Exception.Message))"
        }
        $expected = $null
        foreach ($line in Get-Content (Join-Path $Temp 'SHA256SUMS')) {
            $fields = $line -split '\s+', 2
            if ($fields.Count -eq 2 -and $fields[1].TrimStart('*') -eq $ZipName) { $expected = $fields[0] }
        }
        if (-not $expected) { Fail "SHA256SUMS doesn't list $ZipName" }
        $actual = (Get-FileHash -Algorithm SHA256 $Zip).Hash
        if ($actual -ne $expected) { Fail "checksum mismatch for ${ZipName}: download corrupted or tampered with" }
    }

    # unpack, then move into place
    $Unpacked = Join-Path $Temp 'unpacked'
    Expand-Archive -Path $Zip -DestinationPath $Unpacked -Force
    $Source = Get-ChildItem $Unpacked -Directory | Select-Object -First 1
    if (-not $Source -or -not (Test-Path (Join-Path $Source.FullName 'nether.exe'))) {
        Fail "$ZipName doesn't contain a NETHER runtime for Windows"
    }
    $Versions = Join-Path $NetherHome 'versions'
    $Dest = Join-Path $Versions $Version
    New-Item -ItemType Directory -Force -Path $Versions, $BinDir | Out-Null
    if (Test-Path $Dest) { Remove-Item -Recurse -Force $Dest }
    Move-Item $Source.FullName $Dest
    Set-Content -Path (Join-Path $Dest '.nether-install') -Value $NetherHome -Encoding ASCII  # for `nether update`

    # bin\nether.cmd -> this version (a .cmd, so no admin rights or symlinks needed)
    Set-Content -Path (Join-Path $BinDir 'nether.cmd') -Encoding ASCII -Value "@`"%~dp0..\versions\$Version\nether.exe`" %*"

    # older versions; one still running (e.g. the nether.exe doing `nether update`) stays until next time
    Get-ChildItem $Versions -Directory | Where-Object { $_.Name -ne $Version } | ForEach-Object {
        Remove-Item -Recurse -Force $_.FullName -ErrorAction SilentlyContinue
    }
} finally {
    Remove-Item -Recurse -Force $Temp -ErrorAction SilentlyContinue
}

Write-Host "Installed NETHER $Version in $NetherHome"
$onPath = ((Get-UserPath) -split ';') -contains $BinDir
if (-not $NoModifyPath -and -not $onPath) {
    Set-UserPathEntry $true
    Write-Host "Added $BinDir to your PATH"
}
if (-not (($env:Path -split ';') -contains $BinDir)) { $env:Path = "$BinDir;$env:Path" }  # this session too

Write-Host ""
Write-Host "Open a new terminal, then:"
Write-Host "  nether new mygame; nether mygame"
Write-Host "Docs: $Dest\README.md and $Dest\docs\lua-api.md. Update later with: nether update"
