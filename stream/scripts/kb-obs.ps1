# kb-obs.ps1 - install the "Kenshi Bets" OBS profile + scene collection
# (once, never overwriting a stream key you pasted) and start OBS on them.
#   powershell -ExecutionPolicy Bypass -File stream\scripts\kb-obs.ps1 [-InstallOnly] [-Stream]
param([switch]$InstallOnly, [switch]$Stream, [switch]$Reinstall)
$ErrorActionPreference = 'Stop'
$src = Join-Path (Split-Path -Parent $PSScriptRoot) 'obs'
$obs = Join-Path $env:APPDATA 'obs-studio\basic'
$prof = Join-Path $obs 'profiles\Kenshi_Bets'
$scn = Join-Path $obs 'scenes\Kenshi_Bets.json'
New-Item -ItemType Directory -Force $prof, (Split-Path $scn) | Out-Null
foreach ($f in 'basic.ini', 'streamEncoder.json', 'service.json') {
    $d = Join-Path $prof $f
    if ($Reinstall -and $f -eq 'service.json' -and (Test-Path $d)) { continue }   # keeps the stream key
    if ($Reinstall -or -not (Test-Path $d)) { Copy-Item (Join-Path $src "profile\$f") $d -Force }
}
if ($Reinstall -or -not (Test-Path $scn)) { Copy-Item (Join-Path $src 'Kenshi_Bets.json') $scn -Force }
Write-Host "OBS profile: $prof"
Write-Host "OBS scenes:  $scn"
if ($InstallOnly) { return }
if (Get-Process obs64 -ErrorAction SilentlyContinue) { Write-Host 'OBS is already running'; return }
$exe = 'C:\Program Files\obs-studio\bin\64bit\obs64.exe'
$args = @('--profile', '"Kenshi Bets"', '--collection', '"Kenshi Bets"', '--disable-shutdown-check', '--disable-updater')
if ($Stream) { $args += '--startstreaming' }
Start-Process $exe -ArgumentList $args -WorkingDirectory (Split-Path $exe)
