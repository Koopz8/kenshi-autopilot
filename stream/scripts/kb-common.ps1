# kb-common.ps1 - shared bits for kb-launch.ps1 / kb-kill.ps1.
$ErrorActionPreference = 'Stop'

$KbRepo  = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$KbLock  = 'C:\Users\mason\dev\kenshi.lock'
$KbOwner = 'kenshi-bets stream'

function Get-KenshiDir {
    if ($env:KENSHI_DIR -and (Test-Path $env:KENSHI_DIR)) { return $env:KENSHI_DIR }
    foreach ($k in @('HKCU:\Software\Valve\Steam', 'HKLM:\SOFTWARE\WOW6432Node\Valve\Steam')) {
        try {
            $p = Get-ItemProperty -Path $k -ErrorAction Stop
            $s = if ($p.SteamPath) { $p.SteamPath } else { $p.InstallPath }
            if ($s) {
                $d = Join-Path ($s -replace '/', '\') 'steamapps\common\Kenshi'
                if (Test-Path $d) { return $d }
            }
        } catch {}
    }
    $d = 'C:\Program Files (x86)\Steam\steamapps\common\Kenshi'
    if (Test-Path $d) { return $d }
    throw 'Kenshi not found'
}

$KbKenshi = Get-KenshiDir
$KbDir    = Join-Path $KbKenshi 'kenshibets'
$KbPid    = Join-Path $KbDir 'kb.pid'
$KbSaves  = Join-Path $env:LOCALAPPDATA 'kenshi\save'
$KbWorkshop = Join-Path (Split-Path -Parent (Split-Path -Parent $KbKenshi)) 'workshop\content\233860'

# The shared game lock (other dev sessions use it too). Returns $true if we hold it.
function Enter-KbLock {
    if (Test-Path $KbLock) {
        $txt = (Get-Content $KbLock -Raw -ErrorAction SilentlyContinue)
        $age = (Get-Date) - (Get-Item $KbLock).LastWriteTime
        if ($txt -and $txt -notlike "$KbOwner*" -and $age.TotalHours -lt 2) {
            Write-Host "kenshi.lock is held: $($txt.Trim())" -ForegroundColor Yellow
            return $false
        }
    }
    Set-Content -Path $KbLock -Value "$KbOwner $(Get-Date -Format s)" -Encoding ASCII
    return $true
}
function Exit-KbLock {
    if ((Test-Path $KbLock) -and ((Get-Content $KbLock -Raw) -like "$KbOwner*")) { Remove-Item $KbLock -Force }
}

# The kenshi_x64 that kb-launch started, or $null. Matches PID and start time,
# so a reused PID never points at someone else's game.
function Get-KbKenshi {
    if (-not (Test-Path $KbPid)) { return $null }
    $rec = (Get-Content $KbPid -Raw).Trim() -split '\s+'
    $p = Get-Process -Id ([int]$rec[0]) -ErrorAction SilentlyContinue
    if (-not $p -or $p.ProcessName -ne 'kenshi_x64') { return $null }
    if ($rec.Count -gt 1 -and $p.StartTime.ToFileTimeUtc() -ne [int64]$rec[1]) { return $null }
    return $p
}

# kenshi.cfg / mods.cfg swaps, undone by kb-kill.
function Backup-Once($path) { if ((Test-Path $path) -and -not (Test-Path "$path.kb-backup")) { Copy-Item $path "$path.kb-backup" } }
function Restore-Backup($path) { if (Test-Path "$path.kb-backup") { Copy-Item "$path.kb-backup" $path -Force; Remove-Item "$path.kb-backup" -Force } }
