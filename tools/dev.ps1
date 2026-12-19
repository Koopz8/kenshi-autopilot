# dev.ps1 - the whole dev loop in one command, no clicking:
#   build -> copy mods into Kenshi -> enable them in data\mods.cfg ->
#   launch Kenshi with the self-test armed -> wait for "SELFTEST DONE" ->
#   close Kenshi -> print the results and keep the log.
#
#   powershell -ExecutionPolicy Bypass -File tools\dev.ps1            # build + self-test
#   powershell -ExecutionPolicy Bypass -File tools\dev.ps1 -NoBuild   # reuse the last build
#   powershell -ExecutionPolicy Bypass -File tools\dev.ps1 -Save gg   # test on another save
#   powershell -ExecutionPolicy Bypass -File tools\dev.ps1 -Play      # install + launch, no self-test
#   powershell -ExecutionPolicy Bypass -File tools\dev.ps1 -Probe     # also run DoctrineProbe's four questions
#
# Exit code 0 = every SELFTEST line passed.
param(
    [string]$Save = 'autopilot_test',     # copied from -FromSave the first time
    [string]$FromSave = 'TIKTOK',
    [int]$TimeoutSec = 420,
    [switch]$NoBuild,
    [switch]$Play,
    [switch]$Probe,
    [switch]$Survey,     # only survey for recruitables (save-scouting)
    [switch]$Force,      # also close a Kenshi this script didn't start
    [string[]]$Mods = @('Autopilot')      # add DoctrineProbe / SmokeTest when needed
)
$ErrorActionPreference = 'Stop'
if ($Probe -and $Mods -notcontains 'DoctrineProbe') { $Mods += 'DoctrineProbe' }
$root = Split-Path -Parent $PSScriptRoot
. (Join-Path $root 'scripts\common.ps1')
$env:KA_NOPAUSE = '1'

# Env vars from 1-setup.bat may not be in this shell yet.
foreach ($k in 'KENSHILIB_DIR','KENSHILIB_DEPS_DIR','BOOST_INCLUDE_PATH','BOOST_ROOT') {
    if (-not (Test-Path "env:$k")) { Set-Item "env:$k" ([Environment]::GetEnvironmentVariable($k,'User')) }
}

$kenshi = if ($env:KENSHI_DIR) { $env:KENSHI_DIR } else { Find-Kenshi }
if (-not $kenshi) { throw "Kenshi not found" }
$log    = Join-Path $kenshi 'RE_Kenshi_log.txt'
$out    = Join-Path $root 'tools\out'
New-Item -ItemType Directory -Force $out | Out-Null

# --- build ----------------------------------------------------------------
if (-not $NoBuild) {
    & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $root 'scripts\build.ps1')
    if ($LASTEXITCODE -ne 0) { throw "build failed" }
}

# --- close any running Kenshi (it locks the DLLs) ---------------------------
# Never close a game the player is in. Only a Kenshi this script started
# (its PID is recorded below) gets closed without -Force.
New-Item -ItemType Directory -Force $out | Out-Null
$pidFile = Join-Path $out 'kenshi.pid'
$ours = if (Test-Path $pidFile) { [int](Get-Content $pidFile) } else { 0 }
foreach ($p in @(Get-Process kenshi_x64 -ErrorAction SilentlyContinue)) {
    if ($p.Id -eq $ours -or $Force) { Stop-Process -Id $p.Id -Force; Start-Sleep -Seconds 2 }
    else {
        Write-Host "Kenshi is running (pid $($p.Id)) and this script didn't start it." -ForegroundColor Yellow
        Write-Host "Close the game first, or pass -Force." -ForegroundColor Yellow
        exit 4
    }
}
Start-Sleep -Milliseconds 500

# --- install + enable -----------------------------------------------------
$cfg = Join-Path $kenshi 'data\mods.cfg'
if (-not (Test-Path "$cfg.ka-backup")) { Copy-Item $cfg "$cfg.ka-backup" }
# Start from the player's own list each run, so test-only mods don't stick around.
$active = @(Get-Content "$cfg.ka-backup" | Where-Object { $_.Trim() })
foreach ($m in $Mods) {
    $src = Join-Path $root "mods\$m"
    if (-not (Test-Path "$src\$m.dll")) { throw "mods\$m\$m.dll missing - build first" }
    $dst = Join-Path $kenshi "mods\$m"
    New-Item -ItemType Directory -Force $dst | Out-Null
    Copy-Item "$src\*" $dst -Force
    if ($active -notcontains "$m.mod") { $active += "$m.mod" }
}
Set-Content -Path $cfg -Value $active -Encoding ASCII
Write-Host "mods.cfg: $($active -join ', ')"

# --- arm the self-test ----------------------------------------------------
$trigger = Join-Path $kenshi 'autopilot_selftest.txt'
$probeTrigger = Join-Path $kenshi 'doctrineprobe_autorun.txt'
Remove-Item $trigger, $probeTrigger -ErrorAction SilentlyContinue
if (-not $Play) {
    $saves = Join-Path $env:LOCALAPPDATA 'kenshi\save'
    if (-not (Test-Path (Join-Path $saves $Save))) {
        if (-not (Test-Path (Join-Path $saves $FromSave))) { throw "no save '$Save' or '$FromSave' in $saves" }
        Copy-Item (Join-Path $saves $FromSave) (Join-Path $saves $Save) -Recurse
        Write-Host "copied save '$FromSave' -> '$Save' (the test never touches your real save)"
    }
    Set-Content -Path $trigger -Value (@($Save) + @(if ($Probe) { 'probe' } elseif ($Survey) { 'survey' })) -Encoding ASCII
    if ($Probe) { Set-Content -Path $probeTrigger -Value 'on' -Encoding ASCII }
}

# Kenshi's launcher is a plain MFC dialog, so its Play button can be pressed
# with window messages - no screen control, no mouse.
Add-Type -TypeDefinition @"
using System; using System.Text; using System.Collections.Generic; using System.Runtime.InteropServices;
public static class KaWin {
  delegate bool EnumProc(IntPtr h, IntPtr l);
  [DllImport("user32.dll")] static extern bool EnumWindows(EnumProc f, IntPtr l);
  [DllImport("user32.dll")] static extern bool EnumChildWindows(IntPtr p, EnumProc f, IntPtr l);
  [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern int GetWindowText(IntPtr h, StringBuilder s, int n);
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern int GetClassName(IntPtr h, StringBuilder s, int n);
  [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr h);
  [DllImport("user32.dll")] static extern IntPtr SendMessage(IntPtr h, uint m, IntPtr w, IntPtr l);
  static string Text(IntPtr h) { var b = new StringBuilder(256); GetWindowText(h, b, 256); return b.ToString(); }
  static string Cls(IntPtr h)  { var b = new StringBuilder(256); GetClassName(h, b, 256); return b.ToString(); }
  // Returns the captions of buttons it saw; clicks the first whose caption matches.
  public static string ClickButton(int pid, string want) {
    var seen = new List<string>(); string clicked = null;
    EnumWindows((top, _) => {
      uint p; GetWindowThreadProcessId(top, out p);
      if (p != pid || !IsWindowVisible(top)) return true;
      EnumChildWindows(top, (c, __) => {
        if (Cls(c) != "Button") return true;
        string t = Text(c).Replace("&", ""); seen.Add(t);
        if (clicked == null && IsWindowVisible(c) && t.Trim().Equals(want, StringComparison.OrdinalIgnoreCase)) {
          SendMessage(c, 0x00F5 /*BM_CLICK*/, IntPtr.Zero, IntPtr.Zero); clicked = t;
        }
        return true; }, IntPtr.Zero);
      return true; }, IntPtr.Zero);
    return (clicked != null ? "CLICKED " + clicked : "none") + " | buttons: " + string.Join(", ", seen.ToArray());
  }
}
"@
function Press-Play($proc) {
    for ($i = 0; $i -lt 60; $i++) {
        Start-Sleep -Milliseconds 500
        if ($proc.HasExited) { return $false }
        # The launcher's Play is the dialog's IDOK button; its window text is "OK"
        # (the label is drawn over it).
        $r = [KaWin]::ClickButton($proc.Id, 'OK')
        if ($r -like 'CLICKED*') { Write-Host "launcher: $r"; return $true }
    }
    Write-Host "launcher: no Play button found ($r)" -ForegroundColor Yellow
    return $false
}

# --- launch ---------------------------------------------------------------
Remove-Item $log -ErrorAction SilentlyContinue
$started = Get-Date
# RE_Kenshi's own copy of the exe goes straight into the game; the stock
# kenshi_x64.exe stops at the launcher window and waits for a click.
$exe = Join-Path $kenshi 'RE_Kenshi\Kenshi_x64.exe'
if (-not (Test-Path $exe)) { $exe = Join-Path $kenshi 'kenshi_x64.exe' }
$proc = Start-Process $exe -WorkingDirectory $kenshi -PassThru
Set-Content $pidFile $proc.Id
$null = Press-Play $proc
Write-Host "Kenshi launched$(if (-not $Play) { ", self-test on save '$Save'" })"
if ($Play) { return }

# --- wait for the result --------------------------------------------------
$done = $false
while (((Get-Date) - $started).TotalSeconds -lt $TimeoutSec) {
    Start-Sleep -Seconds 3
    if ((Test-Path $log) -and (Select-String -Path $log -Pattern 'SELFTEST DONE' -Quiet)) { $done = $true; break }
    if ((Test-Path $log) -and (Select-String -Path $log -Pattern 'Crash detected' -Quiet)) {
        Write-Host "Kenshi crashed (RE_Kenshi caught it)" -ForegroundColor Red; Start-Sleep -Seconds 8; break
    }
    if (((Get-Date) - $started).TotalSeconds -gt 30 -and -not (Get-Process kenshi_x64 -ErrorAction SilentlyContinue)) {
        Write-Host "Kenshi exited before the test finished (crash?)" -ForegroundColor Red; break
    }
}
Start-Sleep -Seconds 1
Get-Process kenshi_x64 -ErrorAction SilentlyContinue | Where-Object { $_.Id -eq $proc.Id -or $_.StartTime -ge $started } |
    Stop-Process -Force
Remove-Item $pidFile -ErrorAction SilentlyContinue
Remove-Item $trigger, $probeTrigger -ErrorAction SilentlyContinue

# --- report ---------------------------------------------------------------
$stamp = $started.ToString('yyyyMMdd-HHmmss')
if (Test-Path $log) { Copy-Item $log (Join-Path $out "RE_Kenshi_log-$stamp.txt") }
$crash = Get-ChildItem (Join-Path $kenshi 'crashDump*'), (Join-Path $kenshi 'RE_Kenshi\crashDump*') -ErrorAction SilentlyContinue |
         Where-Object { $_.LastWriteTime -gt $started }
if ($crash) {
    Write-Host "crash dump(s): $($crash.FullName -join ', ')" -ForegroundColor Red
    foreach ($z in $crash) {
        $dir = Join-Path $out "crash-$stamp"
        Copy-Item $z.FullName $out
        if ($z.Extension -eq '.zip') { Expand-Archive $z.FullName $dir -Force }
        Get-ChildItem $dir -Filter *.dmp -ErrorAction SilentlyContinue | ForEach-Object { & py (Join-Path $root 'tools\crashinfo.py') $_.FullName | Select-Object -First 4 }
    }
}

if (-not (Test-Path $log)) { Write-Host "no RE_Kenshi_log.txt - RE_Kenshi didn't load" -ForegroundColor Red; exit 2 }
$lines = Select-String -Path $log -Pattern 'SELFTEST|Autopilot|autopilot|doctrine|plugin|error|probe|===|priority=|HELD|CLOBBERED|periodicUpdate: ' -CaseSensitive:$false | ForEach-Object { $_.Line }
$lines | ForEach-Object {
    $c = if ($_ -match 'FAIL|error|could not') { 'Red' } elseif ($_ -match 'PASS') { 'Green' } else { 'Gray' }
    Write-Host $_ -ForegroundColor $c
}
Write-Host "log saved to tools\out\RE_Kenshi_log-$stamp.txt"
if (-not $done) { Write-Host "TIMED OUT after $TimeoutSec s" -ForegroundColor Red; exit 3 }
$fail = @($lines | Where-Object { $_ -match 'SELFTEST FAIL' }).Count
exit ([int]($fail -gt 0))
