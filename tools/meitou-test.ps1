# meitou-test.ps1 - build the Meitou port, install it beside the RE_Kenshi mod
# in Kenshi\mods\Autopilot, run a headless Meitou game and show the mod's log.
#   -Seconds n     how long to let it run (default 240)
#   -Exec "a; b"   agent-channel commands to run once the world is up
#   -Load <save>   load a save instead of a new game
#   -Start <name>  new-game start (default Wanderer)
param([int]$Seconds = 240, [string]$Exec = "", [string]$Load = "", [string]$Start = "", [switch]$NoBuild, [switch]$Keep, [switch]$Ui)
$ErrorActionPreference = 'Stop'
$repo   = Split-Path $PSScriptRoot -Parent
$proj   = Join-Path $repo 'meitou\KenshiAutopilot'
$dotnet = 'C:\Users\mason\dev\dotnet11\dotnet.exe'
$game   = Get-ChildItem 'C:\Users\mason\dev\meitou-game' -Directory -Filter 'Meitou-*-win-x64' | Sort-Object Name | Select-Object -Last 1
$kenshi = 'C:\Program Files (x86)\Steam\steamapps\common\Kenshi'
$lock   = 'C:\Users\mason\dev\kenshi.lock'
if (-not $NoBuild) { & $dotnet build $proj -c Release -v q -nologo | Out-Host; if ($LASTEXITCODE) { throw 'build failed' } }
$dest = Join-Path $kenshi 'mods\Autopilot'
Copy-Item (Join-Path $proj 'meitou.json') $dest -Force
Copy-Item (Join-Path $proj 'bin\Release\net11.0\KenshiAutopilot.dll') $dest -Force
Remove-Item (Join-Path $dest 'autopilot_chronicle.txt') -ErrorAction SilentlyContinue
if (Get-Process MeitouClient -ErrorAction SilentlyContinue) { Write-Host 'Meitou is already running; not starting another.'; exit 4 }
if (Test-Path $lock) { Write-Host ("Locked: " + (Get-Content $lock -Raw)); exit 5 }
"autopilot thread (meitou-test.ps1, headless Meitou) $(Get-Date -Format s)" | Set-Content $lock
try {
  $D = Join-Path $env:TEMP ("meitou-ctl-" + [guid]::NewGuid().ToString('N').Substring(0,8)); New-Item -ItemType Directory $D | Out-Null
  $env:KENSHI_PATH = $kenshi
  $args = @('--control-dir', "`"$D`"")
  if ($Ui) { $args += @('--headless', '--ui', 'meitou') } else { $args += '--no-gpu' }
  if ($Load) { $args += @('--load', "`"$Load`"") } else { $args += '--new-game'; if ($Start) { $args += "`"$Start`"" } }
  if ($Exec) { $args += @('--exec', "`"$Exec`"") }
  $p = Start-Process (Join-Path $game.FullName 'MeitouClient.exe') -WorkingDirectory $game.FullName -ArgumentList ($args -join ' ') -PassThru `
        -RedirectStandardOutput "$D\stdout.txt" -RedirectStandardError "$D\stderr.txt"
  Write-Host "Meitou pid $($p.Id), control dir $D"
  $t = 0; while ($t -lt $Seconds -and -not $p.HasExited) { Start-Sleep 5; $t += 5 }
  if (-not $p.HasExited -and -not $Keep) { Stop-Process -Id $p.Id }
  Write-Host "---- mod log ----"
  Select-String -Path "$D\stdout.txt","$D\stderr.txt" -Pattern 'kenshi-autopilot|code mod|refus|Unhandled|Exception' | ForEach-Object Line
} finally { if (-not $Keep) { Remove-Item $lock -ErrorAction SilentlyContinue } }
