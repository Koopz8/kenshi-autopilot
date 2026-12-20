# kb-soak.ps1 - play the stream loop with no server: for each run, write a
# run.json, kb-launch, wait for "ready", write go.txt, watch state.json until
# the run ends (or -MaxMinutes), kb-kill, log everything to stream\scripts\soak\.
#
#   powershell -ExecutionPolicy Bypass -File stream\scripts\kb-soak.ps1 -Runs 6 -MaxMinutes 25
#   ... -Starts rock_bottom,wanderer -Runs 2
param(
    [int]$Runs = 4,
    [int]$MaxMinutes = 25,          # also the run's maxRealMinutes
    [string[]]$Starts = @(),        # default: random from starts.json
    [int]$GameSpeed = 3,
    [int]$FirstRunId = 9000
)
. (Join-Path $PSScriptRoot 'kb-common.ps1')
$ErrorActionPreference = 'Continue'
$soak = Join-Path $PSScriptRoot 'soak'
New-Item -ItemType Directory -Force $soak | Out-Null
# powershell -File passes a,b,c as one string: split it.
$Starts = @($Starts | ForEach-Object { $_ -split ',' } | Where-Object { $_ })
$all = @((Get-Content (Join-Path $PSScriptRoot 'starts.json') -Raw | ConvertFrom-Json) | ForEach-Object { $_ })
$rng = New-Object System.Random
$goals = 'GET_STRONG', 'GET_RICH', 'CONQUER', 'EXPLORE'
$summary = Join-Path $soak 'summary.txt'

for ($r = 0; $r -lt $Runs; $r++) {
    $id = $FirstRunId + $r
    $s = if ($Starts.Count) { $all | Where-Object { $_.id -eq $Starts[$r % $Starts.Count] } | Select-Object -First 1 } else { $all[$rng.Next($all.Count)] }
    $seed = $rng.Next(1, [int]::MaxValue)
    $run = [ordered]@{
        runId = $id; start = @{ id = $s.id; name = $s.name }; save = 'kb_live'; seed = $seed
        gameSpeed = $GameSpeed; maxRealMinutes = $MaxMinutes; maxGameDays = 30
    }
    $rf = Join-Path $soak "run-$id.json"
    ($run | ConvertTo-Json -Depth 5) | Set-Content $rf -Encoding ASCII
    $t0 = Get-Date
    Write-Host "=== run $id : $($s.name) seed $seed"
    $out = & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $PSScriptRoot 'kb-launch.ps1') -RunFile $rf 2>&1
    $code = $LASTEXITCODE
    $out | ForEach-Object { Write-Host "  $_" }
    if ($code -ne 0) { Add-Content $summary "$(Get-Date -Format s) run $id $($s.id): kb-launch exit $code"; if ($code -eq 5) { break } else { continue } }
    $launchSec = ((Get-Date) - $t0).TotalSeconds

    $state = Join-Path $KbDir 'state.json'
    $phase = ''; $st = $null; $readyAt = $null; $last = ''
    $deadline = (Get-Date).AddMinutes($MaxMinutes + 8)
    while ((Get-Date) -lt $deadline) {
        Start-Sleep -Seconds 2
        if (-not (Get-KbKenshi)) { $phase = 'crashed'; break }
        $rk = Join-Path $KbKenshi 'RE_Kenshi_log.txt'
        if ((Test-Path $rk) -and (Select-String -Path $rk -Pattern 'Crash detected' -Quiet)) { $phase = 'crashed'; Start-Sleep -Seconds 5; break }
        try { $st = Get-Content $state -Raw -ErrorAction Stop | ConvertFrom-Json } catch { continue }
        if ($st.phase -ne $phase) { $phase = $st.phase; Write-Host "  phase $phase at $([int]((Get-Date)-$t0).TotalSeconds)s" }
        if ($phase -eq 'ready' -and -not $readyAt) { $readyAt = Get-Date; Start-Sleep -Seconds 3; Set-Content (Join-Path $KbDir 'go.txt') $id -Encoding ASCII }
        if ($phase -eq 'ended') { break }
        $line = "day $($st.gameDay) h $($st.gameHours) alive $($st.squad.alive)/$($st.squad.size) cats $($st.cats) @ $($st.location): $($st.activity)"
        if ($line -ne $last -and ((Get-Date).Second % 30 -lt 2)) { Write-Host "  $line"; $last = $line }
    }
    $copy = Join-Path $soak "state-$id.json"
    if (Test-Path $state) { Copy-Item $state $copy -Force }
    $log = Join-Path $KbKenshi 'RE_Kenshi_log.txt'
    if (Test-Path $log) { Copy-Item $log (Join-Path $soak "RE_Kenshi_log-$id.txt") -Force }
    & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $PSScriptRoot 'kb-kill.ps1') -KeepState | Out-Null
    $end = if ($st -and $st.end) { "$($st.end.reason): $($st.end.text)" } else { "no end ($phase)" }
    $msg = "{0} run {1} {2}: launch {3:N0}s, ready after {4}, phase {5}, day {6} ({7}h), real {8}s, alive {9}/{10}, events {11}, {12}" -f `
        (Get-Date -Format s), $id, $s.id, $launchSec, $(if ($readyAt) { "{0:N0}s" -f ($readyAt - $t0).TotalSeconds } else { 'never' }),
        $phase, $st.gameDay, $st.gameHours, $st.realSeconds, $st.squad.alive, $st.squad.size, @($st.events).Count, $end
    Write-Host $msg
    Add-Content $summary $msg
}
