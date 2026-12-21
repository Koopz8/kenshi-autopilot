# kb-overlay-shot.ps1 - what viewers see, without OBS: grabs the Kenshi window,
# renders http://localhost:7777/overlay transparent in headless Edge/Chrome, and
# lays one over the other into stream\shots\<Name>.png.
param([Parameter(Mandatory)][string]$Name, [int]$WaitMs = 2500, [string]$ProcessName = 'kenshi_x64')
$ErrorActionPreference = 'Stop'
$shots = Join-Path (Split-Path -Parent $PSScriptRoot) 'shots'
New-Item -ItemType Directory -Force $shots | Out-Null
$tmp = Join-Path $env:TEMP "kb-shot-$PID"
New-Item -ItemType Directory -Force $tmp | Out-Null
$game = Join-Path $tmp 'game.png'; $ovl = Join-Path $tmp 'overlay.png'

& (Join-Path $PSScriptRoot 'kb-shot.ps1') -Out $game -ProcessName $ProcessName | Out-Null

$browser = @("${env:ProgramFiles(x86)}\Microsoft\Edge\Application\msedge.exe",
             "$env:ProgramFiles\Google\Chrome\Application\chrome.exe") | Where-Object { Test-Path $_ } | Select-Object -First 1
$ErrorActionPreference = 'Continue'
& $browser --headless=new --disable-gpu --hide-scrollbars --window-size=1920,1080 --default-background-color=00000000 `
    --virtual-time-budget=$WaitMs --user-data-dir="$tmp\profile" --screenshot="$ovl" 'http://localhost:7777/overlay' 2>&1 | Out-Null
$ErrorActionPreference = 'Stop'
for ($i = 0; $i -lt 40 -and -not (Test-Path $ovl); $i++) { Start-Sleep -Milliseconds 250 }

Add-Type -AssemblyName System.Drawing
$out = New-Object System.Drawing.Bitmap 1920, 1080
$g = [System.Drawing.Graphics]::FromImage($out)
$g.Clear([System.Drawing.Color]::Black)
if (Test-Path $game) { $gi = [System.Drawing.Image]::FromFile($game); $g.DrawImage($gi, 0, 0, 1920, 1080); $gi.Dispose() }
if (Test-Path $ovl)  { $oi = [System.Drawing.Image]::FromFile($ovl);  $g.DrawImage($oi, 0, 0, 1920, 1080); $oi.Dispose() }
$g.Dispose()
$dest = Join-Path $shots "$Name.png"
$out.Save($dest, [System.Drawing.Imaging.ImageFormat]::Png); $out.Dispose()
Remove-Item $tmp -Recurse -Force -ErrorAction SilentlyContinue
Write-Output $dest
