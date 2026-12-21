# kb-kill.ps1 - end a Kenshi Bets run: close only the Kenshi that kb-launch
# started (PID + start time must match), remove the run files so a normal
# game is never taken over, put mods.cfg / kenshi.cfg back, release the lock.
#
#   powershell -ExecutionPolicy Bypass -File stream\scripts\kb-kill.ps1 [-KeepState]
# Exit 0 = nothing of ours is running any more.
param([switch]$KeepState, [switch]$KeepLock)
. (Join-Path $PSScriptRoot 'kb-common.ps1')

# A Meitou run (kb-meitou-launch.ps1) is closed by its own kill script.
$mk = 'C:\Users\mason\dev\kenshi-autopilot\tools\kb-meitou-kill.ps1'
if ((Test-Path (Join-Path $KbDir 'kb-meitou.pid')) -and (Test-Path $mk)) {
    $a = @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', $mk)
    if ($KeepState) { $a += '-KeepState' }
    if ($KeepLock) { $a += '-KeepLock' }
    & powershell @a
}

$p = Get-KbKenshi
if ($p) {
    Stop-Process -Id $p.Id -Force
    if (-not $p.WaitForExit(20000)) { Write-Host "Kenshi (pid $($p.Id)) did not exit" -ForegroundColor Red; exit 1 }
    Write-Host "closed Kenshi pid $($p.Id)"
} else { Write-Host "no Kenshi of ours running" }
Remove-Item $KbPid -ErrorAction SilentlyContinue

Remove-Item (Join-Path $KbDir 'run.json'), (Join-Path $KbDir 'go.txt'), (Join-Path $KbDir 'vote.json') -ErrorAction SilentlyContinue
if (-not $KeepState) { Remove-Item (Join-Path $KbDir 'state.json') -ErrorAction SilentlyContinue }

Restore-Backup (Join-Path $KbKenshi 'data\mods.cfg')
Restore-Backup (Join-Path $KbKenshi 'kenshi.cfg')
Restore-Backup (Join-Path $KbKenshi 'RE_Kenshi.ini')
if (-not $KeepLock) { Exit-KbLock }
exit 0
