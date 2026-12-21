# kb-meitou-launch.ps1 - start one Kenshi Bets run on the Meitou client.
# The Meitou twin of stream\scripts\kb-launch.ps1 (kenshi-bets branch), same contract:
#
#   powershell -ExecutionPolicy Bypass -File tools\kb-meitou-launch.ps1 -RunFile C:\path\run.json
#
# 1. takes the shared kenshi.lock (exit 5 if another session holds it)
# 2. refuses (exit 4) if a Meitou or Kenshi it didn't start is running; closes its own
# 3. copies run.json into <Kenshi>\kenshibets\ with gameStartId filled in from starts.json
# 4. starts MeitouClient on a new game from that start, with the run's seed, in a
#    1920x1080 window, its own mods list (data\mods.cfg is never touched) and a
#    control folder. The autopilot mod pauses the game in phase "ready", waits for
#    kenshibets\go.txt, then sets the run's speed and plays.
# 5. prints the PID on its last line and exits 0.
param(
    [Parameter(Mandatory = $true)][string]$RunFile,
    [switch]$Windowed,           # a normal window instead of 1920x1080
    [switch]$Test,               # a test run: lock owner "meitou-test", not the stream's
    [switch]$ShowHud             # keep the game's interface on screen (hidden by default)
)
$ErrorActionPreference = 'Stop'
$Lock   = 'C:\Users\mason\dev\kenshi.lock'
$Owner  = if ($Test) { 'meitou-test' } else { 'kenshi-bets stream' }
$Kenshi = if ($env:KENSHI_DIR) { $env:KENSHI_DIR } else { 'C:\Program Files (x86)\Steam\steamapps\common\Kenshi' }
$Dir    = Join-Path $Kenshi 'kenshibets'
$PidFile = Join-Path $Dir 'kb-meitou.pid'
$Game   = Get-ChildItem 'C:\Users\mason\dev\meitou-game' -Directory -Filter 'Meitou-*-win-x64' | Sort-Object Name | Select-Object -Last 1
$Starts = @('C:\Users\mason\dev\kenshi-bets-wt\stream\scripts\starts.json', (Join-Path $PSScriptRoot 'starts.json')) | Where-Object { Test-Path $_ } | Select-Object -First 1

if (-not (Test-Path $RunFile)) { Write-Host "no run file $RunFile" -ForegroundColor Red; exit 2 }
if (-not $Game) { Write-Host "no Meitou build under C:\Users\mason\dev\meitou-game" -ForegroundColor Red; exit 2 }
$run = Get-Content $RunFile -Raw | ConvertFrom-Json

# --- only our own game may be closed (checked before touching the lock or any file)
function Get-Ours {
    if (-not (Test-Path $PidFile)) { return $null }
    $rec = (Get-Content $PidFile -Raw).Trim() -split '\s+'
    $p = Get-Process -Id ([int]$rec[0]) -ErrorAction SilentlyContinue
    if (-not $p -or $p.ProcessName -ne 'MeitouClient') { return $null }
    if ($rec.Count -gt 1 -and $p.StartTime.ToFileTimeUtc() -ne [int64]$rec[1]) { return $null }
    return $p
}
$ours = Get-Ours
$foreign = @(Get-Process MeitouClient, kenshi_x64 -ErrorAction SilentlyContinue | Where-Object { -not $ours -or $_.Id -ne $ours.Id })
if ($foreign.Count -gt 0) { Write-Host "a game kb-meitou-launch didn't start is running ($($foreign[0].ProcessName) pid $($foreign[0].Id)); not touching it" -ForegroundColor Yellow; exit 4 }

# --- lock: ours if free, stale (2 h) or already the stream's -----------------
if (Test-Path $Lock) {
    $txt = Get-Content $Lock -Raw -ErrorAction SilentlyContinue
    $age = (Get-Date) - (Get-Item $Lock).LastWriteTime
    if ($txt -and $txt -notlike "$Owner*" -and $age.TotalHours -lt 2) { Write-Host "kenshi.lock is held: $($txt.Trim())" -ForegroundColor Yellow; exit 5 }
}
Set-Content -Path $Lock -Value "$Owner$(if (-not $Test) { ' (meitou)' }) $(Get-Date -Format s)" -Encoding ASCII
function Release { if ((Test-Path $Lock) -and ((Get-Content $Lock -Raw) -like "$Owner*")) { Remove-Item $Lock -Force } }
if ($ours) { Stop-Process -Id $ours.Id -Force; $ours.WaitForExit(15000) | Out-Null }

# --- run files -----------------------------------------------------------------
New-Item -ItemType Directory -Force $Dir | Out-Null
Remove-Item (Join-Path $Dir 'go.txt'), (Join-Path $Dir 'state.json'), (Join-Path $Dir 'vote.json') -ErrorAction SilentlyContinue
$startId = "$($run.start.id)"
$gameStartId = "$($run.gameStartId)"
if (-not $gameStartId -and $Starts) {
    $s = @((Get-Content $Starts -Raw | ConvertFrom-Json) | ForEach-Object { $_ }) | Where-Object { $_.id -eq $startId } | Select-Object -First 1
    if ($s) { $gameStartId = $s.gameStartId }
}
if (-not $gameStartId) { $gameStartId = if ($run.start.name) { "$($run.start.name)" } else { $startId } }
if (-not $gameStartId) { Write-Host "run file names no start" -ForegroundColor Red; Release; exit 2 }
$spec = [ordered]@{}
foreach ($pr in $run.PSObject.Properties) { $spec[$pr.Name] = $pr.Value }
$spec['gameStartId'] = $gameStartId
$spec['newGame'] = $true
if ($ShowHud) { $spec['stream'] = $false } elseif ($null -eq $spec['stream']) { $spec['stream'] = $true }
($spec | ConvertTo-Json -Depth 6) | Set-Content -Path (Join-Path $Dir 'run.json') -Encoding ASCII

# --- mods: the install's list plus the autopilot, in a file of our own --------
$cfg = Join-Path $Dir 'mods-meitou.cfg'
$list = @(Get-Content (Join-Path $Kenshi 'data\mods.cfg') -ErrorAction SilentlyContinue | ForEach-Object { $_.Trim() } | Where-Object { $_ })
$extra = Join-Path $PSScriptRoot 'kb-mods.txt'
if (Test-Path $extra) { $list += @(Get-Content $extra | ForEach-Object { $_.Trim() } | Where-Object { $_ -and -not $_.StartsWith('#') }) }
$list += 'Autopilot.mod'
Set-Content -Path $cfg -Value ($list | Select-Object -Unique) -Encoding ASCII

# --- launch --------------------------------------------------------------------
$ctl = Join-Path $Dir 'meitou-ctl'
Remove-Item $ctl -Recurse -Force -ErrorAction SilentlyContinue
New-Item -ItemType Directory $ctl | Out-Null
$seed = [uint64]0
if ($run.seed) { $seed = [uint64]$run.seed } else { $seed = [uint64](Get-Random -Minimum 1 -Maximum ([int]::MaxValue)) }
$args = @('--control-dir', "`"$ctl`"", '--mods-cfg', "`"$cfg`"", '--new-game', "`"$gameStartId`"", '--seed', "$seed", '--ui', 'meitou')
if (-not $Windowed) { $args += @('--size', '1920x1080') } else { $args += '--windowed' }
# Started through WMI so the game inherits none of this script's handles: a caller
# reading our output through a pipe (the stream server) would otherwise never see it close.
$exe = Join-Path $Game.FullName 'MeitouClient.exe'
$out = Join-Path $Dir 'meitou-stdout.txt'; $err = Join-Path $Dir 'meitou-stderr.txt'
$envs = (Get-ChildItem env: | Where-Object Name -like 'AUTOPILOT_*' | ForEach-Object { "set `"$($_.Name)=$($_.Value)`" && " }) -join ''   # test switches pass through
$line = "cmd.exe /c $envs set `"KENSHI_PATH=$Kenshi`" && `"$exe`" $($args -join ' ') > `"$out`" 2> `"$err`""
$r = Invoke-CimMethod -ClassName Win32_Process -MethodName Create -Arguments @{ CommandLine = $line; CurrentDirectory = $Game.FullName }
if ($r.ReturnValue -ne 0) { Write-Host "couldn't start Meitou (WMI $($r.ReturnValue))" -ForegroundColor Red; Release; exit 3 }
$p = $null
foreach ($i in 1..20) {
    Start-Sleep -Milliseconds 500
    $child = Get-CimInstance Win32_Process -Filter "ParentProcessId = $($r.ProcessId) AND Name = 'MeitouClient.exe'" -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($child) { $p = Get-Process -Id $child.ProcessId -ErrorAction SilentlyContinue; break }
}
Start-Sleep 2
if (-not $p -or $p.HasExited) { Write-Host "Meitou didn't stay up; see kenshibets\meitou-stderr.txt" -ForegroundColor Red; Release; exit 3 }
"$($p.Id) $($p.StartTime.ToFileTimeUtc())" | Set-Content $PidFile -Encoding ASCII
Write-Host ("run {0}: {1} on Meitou, start {2}, seed {3}" -f $run.runId, $run.start.name, $gameStartId, $seed)
Write-Output $p.Id
exit 0
