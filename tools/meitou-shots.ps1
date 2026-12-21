# meitou-shots.ps1 - run a headless Meitou game with the UI drawn, send it a
# script of agent-channel commands with pauses, and take screenshots.
#   -Script "cmd; wait 4; shot name; ..."
#       wait n     pause n real seconds
#       shot name  save <Out>\name.png
#       anything else goes to the agent channel as is
#   -Out <dir>     where the pictures go (default: the system temp folder)
#   -Start <name>  new-game start (default Wanderer)
# Builds nothing: run meitou-test.ps1 first, or build and install the mod yourself.
# Same rules as meitou-test.ps1: refuses if Meitou is running (4) or the lock is taken (5).
param([Parameter(Mandatory)][string]$Script, [string]$Out = $env:TEMP, [string]$Start = "")
$ErrorActionPreference = 'Stop'
$kenshi = 'C:\Program Files (x86)\Steam\steamapps\common\Kenshi'
$lock = 'C:\Users\mason\dev\kenshi.lock'
$game = Get-ChildItem 'C:\Users\mason\dev\meitou-game' -Directory | Sort-Object Name -Descending | Select-Object -First 1
if (Get-Process MeitouClient -ErrorAction SilentlyContinue) { Write-Host 'Meitou is already running; not starting another.'; exit 4 }
if (Test-Path $lock) { Write-Host ("Locked: " + (Get-Content $lock -Raw)); exit 5 }
"autopilot thread (meitou-shots.ps1, headless Meitou) $(Get-Date -Format s)" | Set-Content $lock
$p = $null
try {
  $D = Join-Path $env:TEMP ("meitou-ctl-" + [guid]::NewGuid().ToString('N').Substring(0,8)); New-Item -ItemType Directory $D | Out-Null
  $env:KENSHI_PATH = $kenshi
  $a = @('--control-dir', "`"$D`"", '--headless', '--ui', 'meitou', '--new-game')
  if ($Start) { $a += "`"$Start`"" }
  $p = Start-Process (Join-Path $game.FullName 'MeitouClient.exe') -WorkingDirectory $game.FullName -ArgumentList ($a -join ' ') -PassThru `
        -RedirectStandardOutput "$D\stdout.txt" -RedirectStandardError "$D\stderr.txt"
  Write-Host "Meitou pid $($p.Id), control dir $D"
  function Send-Cmd([string]$t) {
    $id = [DateTime]::Now.Ticks
    while (Test-Path "$D\cmd") { Start-Sleep -Milliseconds 100 }
    "$id $t" | Set-Content "$D\.t$id" -NoNewline -Encoding ascii; Move-Item "$D\.t$id" "$D\cmd"
    for ($i = 0; $i -lt 300; $i++) {
      if (Test-Path "$D\out") { $l = Select-String -Path "$D\out" -Pattern "^\{`"id`":$id," | Select-Object -First 1; if ($l) { return $l.Line } }
      if ($p.HasExited) { return "game exited" }
      Start-Sleep -Milliseconds 100
    }
    return "timeout: $t"
  }
  $ready = $false
  for ($i = 0; $i -lt 90 -and -not $p.HasExited; $i++) { if ((Send-Cmd 'state') -match '"screen":"world"') { $ready = $true; break }; Start-Sleep 2 }
  if (-not $ready) { throw 'the world never came up' }
  foreach ($step in $Script -split ';') {
    $s = $step.Trim(); if (-not $s) { continue }
    if ($s -match '^wait (\d+(\.\d+)?)$') { Start-Sleep -Milliseconds ([double]$Matches[1] * 1000); continue }
    if ($s -match '^shot (\S+)$') { $r = Send-Cmd "screenshot $(Join-Path $Out ($Matches[1] + '.png'))" } else { $r = Send-Cmd $s }
    Write-Host ("> $s : " + $r.Substring(0, [Math]::Min(140, $r.Length)))
  }
  Write-Host "---- mod log ----"
  Select-String -Path "$D\stdout.txt","$D\stderr.txt" -Pattern 'kenshi-autopilot|Unhandled|Exception' | ForEach-Object Line
} finally {
  if ($p -and -not $p.HasExited) { Stop-Process -Id $p.Id }
  Remove-Item $lock -ErrorAction SilentlyContinue
}
