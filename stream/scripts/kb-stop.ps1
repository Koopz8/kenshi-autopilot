# kb-stop.ps1 - stop the Kenshi Bets show: the server, its restart loop, and the
# Kenshi it launched (through kb-kill.ps1). OBS is left alone.
$ErrorActionPreference = 'Continue'
$stream = Split-Path -Parent $PSScriptRoot
$data   = Join-Path $stream 'data'
New-Item -ItemType Directory -Force $data | Out-Null
Set-Content (Join-Path $data 'stop.flag') (Get-Date -Format s) -Encoding ASCII
foreach ($f in @('supervisor.pid', 'node.pid')) {
    $pf = Join-Path $data $f
    if (Test-Path $pf) {
        $id = Get-Content $pf -ErrorAction SilentlyContinue
        if ($id) { Stop-Process -Id $id -Force -ErrorAction SilentlyContinue; Write-Host "stopped $f $id" }
        Remove-Item $pf -ErrorAction SilentlyContinue
    }
}
& powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $PSScriptRoot 'kb-kill.ps1')
Write-Host "Kenshi Bets stopped."
exit 0
