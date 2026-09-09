# common.ps1 — shared helpers. Not run directly.

$ErrorActionPreference = 'Stop'

function Say  ($m) { Write-Host $m }
function Step ($m) { Write-Host ""; Write-Host "== $m" -ForegroundColor Cyan }
function Good ($m) { Write-Host "   OK   $m" -ForegroundColor Green }
function Warn ($m) { Write-Host "   !!   $m" -ForegroundColor Yellow }
function Fail ($m) {
    Write-Host ""
    Write-Host "   XX   $m" -ForegroundColor Red
    Write-Host ""
    Write-Host "   Stopping here so you don't chase a downstream error." -ForegroundColor Red
    exit 1
}

function Have ($exe) {
    $null -ne (Get-Command $exe -ErrorAction SilentlyContinue)
}

# Repo root = parent of the scripts folder
function RepoRoot {
    Split-Path -Parent $PSScriptRoot
}

# Where we put cloned dependencies
function DepsRoot {
    Join-Path (RepoRoot) 'deps\KenshiLib_Examples_deps'
}

function Pause-IfInteractive {
    if ($Host.Name -eq 'ConsoleHost' -and -not $env:KA_NOPAUSE) {
        Write-Host ""
        Write-Host "Press any key to close..." -ForegroundColor DarkGray
        $null = $Host.UI.RawUI.ReadKey('NoEcho,IncludeKeyDown')
    }
}

# Locate the Kenshi install: Steam registry -> library folders -> app 233860.
# Falls back to common manual paths. Returns $null if not found.
function Find-Kenshi {
    $steam = $null
    foreach ($k in @('HKCU:\Software\Valve\Steam', 'HKLM:\SOFTWARE\WOW6432Node\Valve\Steam', 'HKLM:\SOFTWARE\Valve\Steam')) {
        try {
            $p = Get-ItemProperty -Path $k -ErrorAction Stop
            if ($p.SteamPath)    { $steam = $p.SteamPath;    break }
            if ($p.InstallPath)  { $steam = $p.InstallPath;  break }
        } catch { }
    }

    $libraries = @()
    if ($steam) {
        $steam = $steam -replace '/', '\'
        $libraries += $steam
        $vdf = Join-Path $steam 'steamapps\libraryfolders.vdf'
        if (Test-Path $vdf) {
            # Pull every "path" value out of the VDF. Paths are escaped with \\.
            foreach ($m in [regex]::Matches((Get-Content $vdf -Raw), '"path"\s*"([^"]+)"')) {
                $libraries += ($m.Groups[1].Value -replace '\\\\', '\')
            }
        }
    }

    # Test-Path throws under $ErrorActionPreference='Stop' when a drive doesn't
    # exist (an unplugged external, a stale library entry in the VDF), so every
    # probe is guarded. A missing candidate must be "no", never an exception.
    function Test-KenshiDir ($dir) {
        foreach ($exe in @('kenshi_x64.exe', 'kenshi.exe')) {
            try { if (Test-Path (Join-Path $dir $exe) -ErrorAction Stop) { return $true } } catch { }
        }
        return $false
    }

    foreach ($lib in ($libraries | Select-Object -Unique)) {
        try { $candidate = Join-Path $lib 'steamapps\common\Kenshi' -ErrorAction Stop } catch { continue }
        if (Test-KenshiDir $candidate) { return $candidate }
    }

    # GOG / Epic / manual installs
    foreach ($guess in @(
        'C:\GOG Games\Kenshi',
        'C:\Program Files\Kenshi',
        'C:\Program Files (x86)\Kenshi',
        "$env:LOCALAPPDATA\Kenshi"
    )) {
        if (Test-KenshiDir $guess) { return $guess }
    }

    return $null
}
