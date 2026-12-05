# NOVA installer for Windows (PowerShell 5.1+).
#
#   irm https://github.com/Netherbound-Studios/NOVA-ENGINE/releases/latest/download/install.ps1 | iex
#
# Piped through iex it takes options from the environment: $env:NOVA_VERSION
# (a release, default the latest) and $env:NOVA_HOME (default %LOCALAPPDATA%\nova).
# Saved to a file it also takes parameters:
#   .\install.ps1 [-Version X.Y.Z] [-From NOVA-X.Y.Z-windows-x64.zip] [-NoModifyPath] [-Uninstall]
#
# Layout (NOVA_HOME):
#   versions\<version>\   the runtime: nova.exe, nova_player.exe, docs, examples
#   bin\nova.cmd          runs the installed version; bin\ goes on the user PATH
#
# Downloads are checked against the release's SHA256SUMS. `nova update` runs the
# latest copy of this script again.

param(
    [string]$Version = $env:NOVA_VERSION,
    [string]$From = "",
    [switch]$NoModifyPath,
    [switch]$Uninstall
)

$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'  # Invoke-WebRequest's progress bar makes downloads very slow on 5.1
[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12

$Repo = if ($env:NOVA_REPO) { $env:NOVA_REPO } else { 'Netherbound-Studios/NOVA-ENGINE' }
$NovaHome = if ($env:NOVA_HOME) { $env:NOVA_HOME } else { Join-Path $env:LOCALAPPDATA 'nova' }
$BinDir = Join-Path $NovaHome 'bin'
$Platform = 'windows-x64'
if ($Version) { $Version = $Version.TrimStart('v') }

# throw, not exit: under `irm | iex` exit would close the user's PowerShell window
function Fail([string]$Message) { throw "nova install: error: $Message" }

function Get-UserPath { [Environment]::GetEnvironmentVariable('Path', 'User') }

function Set-UserPathEntry([bool]$Present) {
    $parts = @((Get-UserPath) -split ';' | Where-Object { $_ -and ($_.TrimEnd('\') -ne $BinDir.TrimEnd('\')) })
    if ($Present) { $parts = @($BinDir) + $parts }
    [Environment]::SetEnvironmentVariable('Path', ($parts -join ';'), 'User')
}

if ($Uninstall) {
    if (Test-Path $NovaHome) {
        Remove-Item -Recurse -Force $NovaHome
        Write-Host "Removed $NovaHome"
    } else {
        Write-Host "Nothing installed in $NovaHome"
    }
    Set-UserPathEntry $false
    Write-Host "Removed $BinDir from your PATH"
    return
}

$Temp = Join-Path ([IO.Path]::GetTempPath()) ("nova-install-" + [Guid]::NewGuid())
New-Item -ItemType Directory -Path $Temp | Out-Null
try {
    if ($From) {
        if (-not (Test-Path $From)) { Fail "no such file: $From" }
        $Zip = (Resolve-Path $From).Path
        $ZipName = Split-Path $Zip -Leaf
        if (-not $Version) {
            if ($ZipName -match '^NOVA-([0-9][0-9.]*)-.*\.zip$') { $Version = $Matches[1] }
            else { Fail "can't tell the version from '$ZipName'; add -Version" }
        }
    } else {
        if (-not $Version) {
            try {
                $release = Invoke-RestMethod -UseBasicParsing "https://api.github.com/repos/$Repo/releases/latest"
            } catch {
                Fail "no NOVA release found at https://github.com/$Repo/releases ($($_.Exception.Message))"
            }
            $Version = $release.tag_name.TrimStart('v')
        }
        $ZipName = "NOVA-$Version-$Platform.zip"
        $Base = "https://github.com/$Repo/releases/download/v$Version"
        $Zip = Join-Path $Temp $ZipName
        Write-Host "Downloading NOVA $Version ($Platform)..."
        try {
            Invoke-WebRequest -UseBasicParsing "$Base/$ZipName" -OutFile $Zip
            Invoke-WebRequest -UseBasicParsing "$Base/SHA256SUMS" -OutFile (Join-Path $Temp 'SHA256SUMS')
        } catch {
            Fail "cannot download NOVA $Version for $Platform ($($_.Exception.Message))"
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
    if (-not $Source -or -not (Test-Path (Join-Path $Source.FullName 'nova.exe'))) {
        Fail "$ZipName doesn't contain a NOVA runtime for Windows"
    }
    $Versions = Join-Path $NovaHome 'versions'
    $Dest = Join-Path $Versions $Version
    New-Item -ItemType Directory -Force -Path $Versions, $BinDir | Out-Null
    if (Test-Path $Dest) { Remove-Item -Recurse -Force $Dest }
    Move-Item $Source.FullName $Dest
    Set-Content -Path (Join-Path $Dest '.nova-install') -Value $NovaHome -Encoding ASCII  # for `nova update`

    # bin\nova.cmd -> this version (a .cmd, so no admin rights or symlinks needed)
    Set-Content -Path (Join-Path $BinDir 'nova.cmd') -Encoding ASCII -Value "@`"%~dp0..\versions\$Version\nova.exe`" %*"

    # older versions; one still running (e.g. the nova.exe doing `nova update`) stays until next time
    Get-ChildItem $Versions -Directory | Where-Object { $_.Name -ne $Version } | ForEach-Object {
        Remove-Item -Recurse -Force $_.FullName -ErrorAction SilentlyContinue
    }
} finally {
    Remove-Item -Recurse -Force $Temp -ErrorAction SilentlyContinue
}

Write-Host "Installed NOVA $Version in $NovaHome"
$onPath = ((Get-UserPath) -split ';') -contains $BinDir
if (-not $NoModifyPath -and -not $onPath) {
    Set-UserPathEntry $true
    Write-Host "Added $BinDir to your PATH"
}
if (-not (($env:Path -split ';') -contains $BinDir)) { $env:Path = "$BinDir;$env:Path" }  # this session too

Write-Host ""
Write-Host "Open a new terminal, then:"
Write-Host "  nova new mygame; nova mygame"
Write-Host "Docs: $Dest\README.md and $Dest\docs\lua-api.md. Update later with: nova update"
