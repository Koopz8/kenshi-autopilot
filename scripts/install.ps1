# install.ps1 — finds Kenshi and copies the built mods into it.

. (Join-Path $PSScriptRoot 'common.ps1')

$root = RepoRoot

Write-Host ""
Write-Host "  Kenshi Autopilot - install" -ForegroundColor White
Write-Host "  ==========================" -ForegroundColor White

# ---------------------------------------------------------------------------
Step "Finding Kenshi"

$kenshi = $env:KENSHI_DIR
if ($kenshi -and -not (Test-Path $kenshi)) { $kenshi = $null }
if (-not $kenshi) { $kenshi = Find-Kenshi }

if (-not $kenshi) {
    Write-Host ""
    Warn "Couldn't find Kenshi automatically."
    Say  "   Paste the full path to your Kenshi folder (the one containing kenshi_x64.exe),"
    Say  "   or press Enter to give up:"
    $kenshi = (Read-Host "   Path").Trim('"').Trim()
    if (-not $kenshi -or -not (Test-Path $kenshi)) { Fail "No valid Kenshi folder given." }
}
Good $kenshi

$modsDir = Join-Path $kenshi 'mods'
if (-not (Test-Path $modsDir)) {
    New-Item -ItemType Directory -Force -Path $modsDir | Out-Null
    Good "created mods folder"
}

# ---------------------------------------------------------------------------
Step "Checking RE_Kenshi is installed"

$rek = @('RE_Kenshi.dll','re_kenshi.dll','dinput8.dll') |
       Where-Object { Test-Path (Join-Path $kenshi $_) }

if (-not $rek) {
    Warn "Couldn't see RE_Kenshi in the Kenshi folder."
    Warn "These plugins do nothing without it: https://www.nexusmods.com/kenshi/mods/847"
    Warn "Install it and confirm it works on its own, then come back. Continuing anyway."
} else {
    Good "RE_Kenshi present ($($rek -join ', '))"
}

# ---------------------------------------------------------------------------
Step "Installing mods"

$installed = @()
$skipped   = @()

foreach ($dir in (Get-ChildItem (Join-Path $root 'mods') -Directory)) {
    $name = $dir.Name
    $dll  = Join-Path $dir.FullName "$name.dll"

    if (-not (Test-Path $dll)) {
        $skipped += $name
        Warn "$name - no DLL yet, skipping (run 2-build.bat)"
        continue
    }

    # Folder name must equal the .mod basename, or the launcher may not list it.
    $dest = Join-Path $modsDir $name
    New-Item -ItemType Directory -Force -Path $dest | Out-Null
    Copy-Item (Join-Path $dir.FullName '*') $dest -Force
    $installed += $name
    Good "$name -> $dest"
}

if ($installed.Count -eq 0) {
    Fail "Nothing was installed - no DLLs found. Run 2-build.bat first."
}

# ---------------------------------------------------------------------------
Write-Host ""
Write-Host "  Installed: $($installed -join ', ')" -ForegroundColor Green
if ($skipped.Count) { Write-Host "  Skipped:   $($skipped -join ', ')" -ForegroundColor Yellow }

Write-Host ""
Write-Host "  ONE MANUAL STEP LEFT" -ForegroundColor Yellow
Write-Host "  --------------------" -ForegroundColor Yellow
Write-Host "  Open the Kenshi launcher and TICK these in the mod list:" -ForegroundColor Yellow
foreach ($n in $installed) { Write-Host "      [x] $n" -ForegroundColor Yellow }
Write-Host ""
Write-Host "  RE_Kenshi only loads plugins from mods that are enabled." -ForegroundColor Yellow
Write-Host "  Nothing warns you if you forget - it just silently does nothing." -ForegroundColor Yellow
Write-Host ""
Write-Host "  Then: start Kenshi, and check this file for 'SmokeTest: toolchain OK':" -ForegroundColor White
Write-Host "      $(Join-Path $kenshi 'RE_Kenshi_log.txt')" -ForegroundColor White
Write-Host ""
Write-Host "  If that line is there, everything works. Disable SmokeTest afterwards -" -ForegroundColor White
Write-Host "  it has served its purpose." -ForegroundColor White
Write-Host ""
Pause-IfInteractive
