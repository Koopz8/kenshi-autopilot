# kb-meitou-kill.ps1 - end a Kenshi Bets run on Meitou: close only the Meitou that
# kb-meitou-launch started (PID + start time must match), remove the run files so a
# normal game is never taken over, release the lock. Exit 0 = nothing of ours runs.
param([switch]$KeepState, [switch]$KeepLock)
$Lock   = 'C:\Users\mason\dev\kenshi.lock'
$Owner  = 'kenshi-bets stream'
$Kenshi = if ($env:KENSHI_DIR) { $env:KENSHI_DIR } else { 'C:\Program Files (x86)\Steam\steamapps\common\Kenshi' }
$Dir    = Join-Path $Kenshi 'kenshibets'
$PidFile = Join-Path $Dir 'kb-meitou.pid'
$p = $null
if (Test-Path $PidFile) {
    $rec = (Get-Content $PidFile -Raw).Trim() -split '\s+'
    $p = Get-Process -Id ([int]$rec[0]) -ErrorAction SilentlyContinue
    if ($p -and ($p.ProcessName -ne 'MeitouClient' -or ($rec.Count -gt 1 -and $p.StartTime.ToFileTimeUtc() -ne [int64]$rec[1]))) { $p = $null }
}
if ($p) {
    Stop-Process -Id $p.Id -Force
    if (-not $p.WaitForExit(20000)) { Write-Host "Meitou (pid $($p.Id)) did not exit" -ForegroundColor Red; exit 1 }
    Write-Host "closed Meitou pid $($p.Id)"
} else { Write-Host "no Meitou of ours running" }
Remove-Item $PidFile -ErrorAction SilentlyContinue
Remove-Item (Join-Path $Dir 'run.json'), (Join-Path $Dir 'go.txt'), (Join-Path $Dir 'vote.json') -ErrorAction SilentlyContinue
Remove-Item (Join-Path $Dir 'meitou-ctl') -Recurse -Force -ErrorAction SilentlyContinue
if (-not $KeepState) { Remove-Item (Join-Path $Dir 'state.json') -ErrorAction SilentlyContinue }
if (-not $KeepLock -and (Test-Path $Lock)) {
    $txt = Get-Content $Lock -Raw
    if ($txt -like "$Owner*" -or $txt -like 'meitou-test*') { Remove-Item $Lock -Force }
}
exit 0
