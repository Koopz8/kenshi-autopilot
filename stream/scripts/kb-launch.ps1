# kb-launch.ps1 - start one Kenshi Bets run. Called by the stream server.
#
#   powershell -ExecutionPolicy Bypass -File stream\scripts\kb-launch.ps1 -RunFile C:\path\run.json
#
# 1. takes the shared kenshi.lock (exit 5 if another session holds it)
# 2. refuses (exit 4) if a Kenshi it didn't start is running; closes its own
# 3. copies run.json into <Kenshi>\kenshibets\ and picks the way in:
#    a template save for the start (copied to kb_live), or a new game from
#    the start id (the plugin presses New Game and randomises the squad)
# 4. writes mods.cfg for the stream (Autopilot + the start packs in mods.txt)
#    and borderless 1920x1080 windowed video, both undone by kb-kill
# 5. launches RE_Kenshi\Kenshi_x64.exe, presses the launcher's Play button,
#    prints the PID and exits 0. The plugin then loads the run, pauses in
#    phase "ready" and waits for kenshibets\go.txt.
param(
    [Parameter(Mandatory = $true)][string]$RunFile,
    [switch]$KeepVideo        # leave kenshi.cfg alone (fullscreen etc.)
)
. (Join-Path $PSScriptRoot 'kb-common.ps1')
$t0 = Get-Date

if (-not (Test-Path $RunFile)) { Write-Host "no run file $RunFile" -ForegroundColor Red; exit 2 }
$run = Get-Content $RunFile -Raw | ConvertFrom-Json

# --- Meitou client: its own launcher (same contract: PID last, 4 foreign game, 5 lock held)
if ($run.client -eq 'meitou') {
    $ml = 'C:\Users\mason\dev\kenshi-autopilot\tools\kb-meitou-launch.ps1'
    if (-not (Test-Path $ml)) { Write-Host "Meitou launcher missing: $ml" -ForegroundColor Red; exit 2 }
    & powershell -NoProfile -ExecutionPolicy Bypass -File $ml -RunFile $RunFile
    exit $LASTEXITCODE
}

if (-not (Enter-KbLock)) { exit 5 }

# --- the game --------------------------------------------------------------
$ours = Get-KbKenshi
foreach ($p in @(Get-Process kenshi_x64 -ErrorAction SilentlyContinue)) {
    if ($ours -and $p.Id -eq $ours.Id) { Stop-Process -Id $p.Id -Force; $p.WaitForExit(15000) | Out-Null }
    else { Write-Host "a Kenshi kb-launch didn't start is running (pid $($p.Id)); not touching it" -ForegroundColor Yellow; Exit-KbLock; exit 4 }
}

New-Item -ItemType Directory -Force $KbDir | Out-Null
Remove-Item (Join-Path $KbDir 'go.txt'), (Join-Path $KbDir 'state.json'), (Join-Path $KbDir 'vote.json') -ErrorAction SilentlyContinue

# A dev self-test trigger left behind by an interrupted tools\dev.ps1 would
# load its own save on top of the run. We hold the lock, so it is stale: move
# it (not delete) to kenshibets\set-aside\.
foreach ($t in 'autopilot_selftest.txt', 'doctrineprobe_autorun.txt') {
    $f = Join-Path $KbKenshi $t
    if (Test-Path $f) {
        $aside = Join-Path $KbDir 'set-aside'
        New-Item -ItemType Directory -Force $aside | Out-Null
        Move-Item $f (Join-Path $aside ("{0}-{1}" -f (Get-Date -Format 'yyyyMMdd-HHmmss'), $t)) -Force
        Write-Host "moved a leftover $t to kenshibets\set-aside"
    }
}

# --- way in: template save or new game --------------------------------------
$startId = "$($run.start.id)"
$save = if ($run.save) { "$($run.save)" } else { 'kb_live' }
$newGame = $true
$startsFile = Join-Path $PSScriptRoot 'starts.json'
$gameStartId = $null
$gameStartIdFromRun = "$($run.gameStartId)"
if (Test-Path $startsFile) {
    $start = @((Get-Content $startsFile -Raw | ConvertFrom-Json) | ForEach-Object { $_ }) | Where-Object { $_.id -eq $startId } | Select-Object -First 1
    if ($start) {
        $gameStartId = $start.gameStartId
        $tpls = @($start.templates | Where-Object { $_ -and (Test-Path (Join-Path $KbSaves $_)) })
        if ($tpls.Count -gt 0) {
            $rng = New-Object System.Random ([int]([int64]$run.seed % [int]::MaxValue))
            $tpl = $tpls[$rng.Next($tpls.Count)]
            $dst = Join-Path $KbSaves $save
            if ($save -notlike 'kb_*') { Write-Host "refusing to overwrite save '$save' (only kb_* saves)" -ForegroundColor Red; Exit-KbLock; exit 2 }
            if (Test-Path $dst) { Remove-Item $dst -Recurse -Force }
            Copy-Item (Join-Path $KbSaves $tpl) $dst -Recurse
            Write-Host "save: $tpl -> $save"
            $newGame = $false
        }
    }
}
if ($run.newGame -eq $true) { $newGame = $true }
if ($newGame -and -not $startId -and -not $gameStartIdFromRun) { Write-Host "run file has no start.id" -ForegroundColor Red; Exit-KbLock; exit 2 }

# The plugin reads its own copy. start.id stays the stream's id; the game's
# own start record id (from starts.json) rides as gameStartId.
$spec = [ordered]@{}
foreach ($pr in $run.PSObject.Properties) { $spec[$pr.Name] = $pr.Value }
$spec['save'] = $(if ($newGame) { '' } else { $save })
$spec['newGame'] = $newGame
if ($gameStartIdFromRun) { $gameStartId = $gameStartIdFromRun }
if (-not $gameStartId) { $gameStartId = $startId }
$spec['gameStartId'] = $gameStartId
($spec | ConvertTo-Json -Depth 6) | Set-Content -Path (Join-Path $KbDir 'run.json') -Encoding ASCII
Write-Host ("run {0}: {1} ({2})" -f $run.runId, $run.start.name, $(if ($newGame) { "new game $gameStartId" } else { "save $save" }))

# --- mods ---------------------------------------------------------------------
$src = Join-Path $KbRepo 'mods\Autopilot'
if (Test-Path (Join-Path $src 'Autopilot.dll')) {
    $dst = Join-Path $KbKenshi 'mods\Autopilot'
    New-Item -ItemType Directory -Force $dst | Out-Null
    Copy-Item "$src\*" $dst -Force
}
$cfg = Join-Path $KbKenshi 'data\mods.cfg'
Backup-Once $cfg
$list = @()
$modsTxt = Join-Path $PSScriptRoot 'mods.txt'
if (Test-Path $modsTxt) { $list += @(Get-Content $modsTxt | ForEach-Object { $_.Trim() } | Where-Object { $_ -and -not $_.StartsWith('#') }) }
$list += 'Autopilot.mod'
Set-Content -Path $cfg -Value ($list | Select-Object -Unique) -Encoding ASCII

# --- video: borderless window, so focus changes never minimise the game ------
if (-not $KeepVideo) {
    $kcfg = Join-Path $KbKenshi 'kenshi.cfg'
    Backup-Once $kcfg
    $c = Get-Content $kcfg
    $c = $c -replace '^Full Screen=.*', 'Full Screen=No' -replace '^Border=.*', 'Border=None' `
            -replace '^Video Mode=.*', 'Video Mode=1920 x 1080 @ 32-bit colour'
    Set-Content -Path $kcfg -Value $c -Encoding ASCII
}

# --- RE_Kenshi: no settings window or update check over the stream ----------------
$rek = Join-Path $KbKenshi 'RE_Kenshi.ini'
if (Test-Path $rek) {
    Backup-Once $rek
    $t = Get-Content $rek -Raw
    $t = $t -replace '"OpenSettingOnStart":\s*true', '"OpenSettingOnStart": false' -replace '"CheckUpdates":\s*true', '"CheckUpdates": false'
    [IO.File]::WriteAllText($rek, $t)
}

# --- launch ---------------------------------------------------------------------
Add-Type -TypeDefinition @"
using System; using System.Text; using System.Runtime.InteropServices;
public static class KbWin {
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
  public static bool ClickButton(int pid, string want) {
    bool clicked = false;
    EnumWindows((top, _) => {
      uint p; GetWindowThreadProcessId(top, out p);
      if (p != pid || !IsWindowVisible(top)) return true;
      EnumChildWindows(top, (c, __) => {
        if (!clicked && Cls(c) == "Button" && IsWindowVisible(c) && Text(c).Replace("&", "").Trim().Equals(want, StringComparison.OrdinalIgnoreCase)) {
          SendMessage(c, 0x00F5, IntPtr.Zero, IntPtr.Zero); clicked = true; }
        return true; }, IntPtr.Zero);
      return true; }, IntPtr.Zero);
    return clicked;
  }
}
"@
$exe = Join-Path $KbKenshi 'RE_Kenshi\Kenshi_x64.exe'
if (-not (Test-Path $exe)) { $exe = Join-Path $KbKenshi 'kenshi_x64.exe' }
$proc = Start-Process $exe -WorkingDirectory $KbKenshi -PassThru
Start-Sleep -Milliseconds 300
Set-Content $KbPid "$($proc.Id) $($proc.StartTime.ToFileTimeUtc())" -Encoding ASCII
$pressed = $false
# A press that lands before the dialog is ready is lost (seen 12/20), so keep
# pressing until the launcher's button is gone.
for ($i = 0; $i -lt 90; $i++) {
    Start-Sleep -Milliseconds 500
    if ($proc.HasExited) { Write-Host "Kenshi exited at the launcher" -ForegroundColor Red; exit 3 }
    # The launcher's Play is the dialog's IDOK button (its window text is "OK").
    $hit = [KbWin]::ClickButton($proc.Id, 'OK')
    if ($hit) { $pressed = $true; Start-Sleep -Milliseconds 1000 }
    elseif ($pressed) { break }
}
if (-not $pressed) { Write-Host "launcher Play button not found (the game may have started straight away)" -ForegroundColor Yellow }
Write-Host ("launched in {0:N0}s" -f ((Get-Date) - $t0).TotalSeconds)
Write-Output $proc.Id
exit 0
