# kb-start.ps1 - start the Kenshi Bets show: the betting server (restarted if it
# dies) and OBS on the "Kenshi Bets" profile + scene collection.
# It never presses Start Streaming: do that in OBS yourself.
#   kb-start.ps1          start everything (the server launches Kenshi itself)
#   kb-start.ps1 -NoObs   only the server
# Stop it all with kb-stop.ps1 (or the "Kenshi Bets - Stop" desktop shortcut).
param([switch]$NoObs, [switch]$Supervise)
$ErrorActionPreference = 'Stop'
$stream = Split-Path -Parent $PSScriptRoot
$data   = Join-Path $stream 'data'
New-Item -ItemType Directory -Force $data | Out-Null
$stopFlag = Join-Path $data 'stop.flag'
$supPid   = Join-Path $data 'supervisor.pid'
$nodePid  = Join-Path $data 'node.pid'

if ($Supervise) {
    # The loop itself (runs hidden): restart the server whenever it exits.
    $node = (Get-Command node -ErrorAction Stop).Source
    $log  = Join-Path $data 'supervisor.log'
    while (-not (Test-Path $stopFlag)) {
        Add-Content $log "$(Get-Date -Format s) starting server"
        $p = Start-Process $node -ArgumentList @('server.js') -WorkingDirectory $stream -WindowStyle Hidden -PassThru `
             -RedirectStandardOutput (Join-Path $data 'server.out.txt') -RedirectStandardError (Join-Path $data 'server.err.txt')
        Set-Content $nodePid $p.Id -Encoding ASCII
        $p.WaitForExit()
        Add-Content $log "$(Get-Date -Format s) server exited with $($p.ExitCode)"
        if (Test-Path $stopFlag) { break }
        Start-Sleep -Seconds 5
    }
    Remove-Item $supPid, $nodePid -ErrorAction SilentlyContinue
    exit 0
}

if (-not (Test-Path (Join-Path $stream 'config.json'))) {
    Write-Host "stream\config.json is missing: copy config.example.json and fill it in." -ForegroundColor Red; exit 2
}
Remove-Item $stopFlag -ErrorAction SilentlyContinue

# --- server (once) --------------------------------------------------------------
$running = $false
if (Test-Path $supPid) {
    $sp = Get-Content $supPid -ErrorAction SilentlyContinue
    if ($sp -and (Get-Process -Id $sp -ErrorAction SilentlyContinue)) { $running = $true }
}
if ($running) { Write-Host "the Kenshi Bets server is already running" }
else {
    $p = Start-Process powershell -ArgumentList @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-WindowStyle', 'Hidden',
         '-File', $PSCommandPath, '-Supervise') -WindowStyle Hidden -PassThru
    Set-Content $supPid $p.Id -Encoding ASCII
    Write-Host "server started: overlay http://localhost:7777/overlay, host controls http://localhost:7777/admin"
}

# --- OBS ---------------------------------------------------------------------------
if (-not $NoObs) {
    if (Get-Process obs64 -ErrorAction SilentlyContinue) {
        Write-Host "OBS is already open: pick Profile > Kenshi Bets and Scene Collection > Kenshi Bets in it." -ForegroundColor Yellow
    } else {
        $exe = 'C:\Program Files\obs-studio\bin\64bit\obs64.exe'
        Start-Process $exe -ArgumentList @('--profile', '"Kenshi Bets"', '--collection', '"Kenshi Bets"', '--disable-shutdown-check', '--disable-updater') `
            -WorkingDirectory (Split-Path $exe)
        Write-Host "OBS opened on Kenshi Bets. Press Start Streaming when you're ready."
    }
}
exit 0
