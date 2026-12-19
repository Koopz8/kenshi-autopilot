# build.ps1 — compiles all three plugins from the command line. No Visual Studio GUI.

. (Join-Path $PSScriptRoot 'common.ps1')

$root = RepoRoot
$deps = DepsRoot

Write-Host ""
Write-Host "  Kenshi Autopilot - build" -ForegroundColor White
Write-Host "  ========================" -ForegroundColor White

# ---------------------------------------------------------------------------
Step "Checking the Visual C++ 2010 x64 compiler"

$cl = @(
    "${env:ProgramFiles(x86)}\Microsoft Visual Studio 10.0\VC\bin\amd64\cl.exe",
    "${env:ProgramFiles}\Microsoft Visual Studio 10.0\VC\bin\amd64\cl.exe"
) | Where-Object { Test-Path $_ } | Select-Object -First 1

if (-not $cl) {
    Fail @"
The Visual C++ 2010 x64 compiler isn't installed.

This is the one step that can't be scripted - it's a GUI installer.

  1. Get Visual Studio 2010 from https://archive.org/search?query=visual+studio+2010
  2. Run a CUSTOM install and tick ONLY:
        - Visual C++
        - X64 Compilers and Tools
     (Skipping everything else makes it much faster and less likely to fail.)
  3. Re-run this script.

Why it has to be this specific compiler: Kenshi was built in 2010, and types like
std::string have a different memory layout in every MSVC version. A plugin built
with a newer compiler hands the game malformed objects and crashes it - in ways
that look exactly like bugs in the plugin code.

BUILDING.md Part 1 has the full walkthrough.
"@
}
Good "found at $cl"

# ---------------------------------------------------------------------------
Step "Locating MSBuild"

$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$msbuild = $null

if (Test-Path $vswhere) {
    $msbuild = & $vswhere -latest -products * -requires Microsoft.Component.MSBuild `
                          -find 'MSBuild\**\Bin\MSBuild.exe' | Select-Object -First 1
}
if (-not $msbuild) {
    $msbuild = @(
        "${env:ProgramFiles}\Microsoft Visual Studio\2022\Community\MSBuild\Current\Bin\MSBuild.exe",
        "${env:ProgramFiles}\Microsoft Visual Studio\2022\Professional\MSBuild\Current\Bin\MSBuild.exe",
        "${env:ProgramFiles}\Microsoft Visual Studio\2022\BuildTools\MSBuild\Current\Bin\MSBuild.exe",
        "${env:ProgramFiles(x86)}\Microsoft Visual Studio\2019\Community\MSBuild\Current\Bin\MSBuild.exe"
    ) | Where-Object { Test-Path $_ } | Select-Object -First 1
}
if (-not $msbuild) {
    Fail @"
MSBuild not found - Visual Studio 2022 isn't installed.

Install the free Community edition from https://visualstudio.microsoft.com/
and tick the 'Desktop development with C++' workload. Nothing else is needed;
it's only the editor and build engine - VS2010 supplies the actual compiler.
"@
}
Good "using $msbuild"

# ---------------------------------------------------------------------------
Step "Checking dependency paths"

if (-not $env:KENSHILIB_DIR -or -not (Test-Path $env:KENSHILIB_DIR)) {
    Fail "KENSHILIB_DIR isn't set or doesn't exist. Run 1-setup.bat first. (If you just ran it, close this window and open a new one - environment variables don't reach already-open shells.)"
}
$kl = Join-Path $env:KENSHILIB_DIR 'Libraries\KenshiLib.lib'
if (-not (Test-Path $kl)) { Fail "KenshiLib.lib not found at $kl. Re-run 1-setup.bat." }
if ((Get-Item $kl).Length -lt 1MB) {
    Fail "KenshiLib.lib is a Git LFS placeholder (only $((Get-Item $kl).Length) bytes). Re-run 1-setup.bat."
}
Good "dependencies look right"

# ---------------------------------------------------------------------------
Step "Building"

$projects = @(
    @{ Name = 'SmokeTest';     Mod = 'SmokeTest'     },
    @{ Name = 'DoctrineProbe'; Mod = 'DoctrineProbe' },
    @{ Name = 'Autopilot';     Mod = 'Autopilot'     }
)

# Without a full VS2010 install (only the Windows SDK 7.1 compilers), the v100
# toolset can't find VSInstallDir or WindowsSdkDir in the registry: cl.exe then
# dies with 0xC0000135 (mspdb100.dll not found) and Windows.h is missing. Pass
# both explicitly. Harmless when VS2010 is fully installed.
$vs10 = Split-Path -Parent (Split-Path -Parent (Split-Path -Parent (Split-Path -Parent $cl)))
$sdk  = @(
    "${env:ProgramFiles(x86)}\Microsoft SDKs\Windows\v7.0A",
    "${env:ProgramFiles}\Microsoft SDKs\Windows\v7.1",
    "${env:ProgramFiles(x86)}\Microsoft SDKs\Windows\v7.1"
) | Where-Object { Test-Path (Join-Path $_ 'Include\Windows.h') } | Select-Object -First 1
$extra = @("/p:VSInstallDir=$vs10\\")
# Fallback headers the SDK 7.1 compilers forget to install; last on the include path.
$extra += "/p:KA_COMPAT_INCLUDE=" + (Join-Path $root 'tools\compat-sdk71')
if ($sdk) { $extra += "/p:WindowsSdkDir=$sdk\\" } else { Warn "No Windows SDK 7.0A/7.1 found - Windows.h may be missing" }

$built = @()
foreach ($p in $projects) {
    $proj = Join-Path $root "src\$($p.Name)\$($p.Name).vcxproj"
    Say ""
    Say "   --- $($p.Name) ---"

    & $msbuild $proj /p:Configuration=Release /p:Platform=x64 @extra /v:minimal /nologo

    if ($LASTEXITCODE -ne 0) {
        Fail @"
$($p.Name) failed to build.

Most likely causes, in order:
  - 'MSB8020 ... v100 cannot be found'  -> VS2010 C++ compilers missing (see above)
  - 'LNK1107 invalid or corrupt file'   -> Git LFS placeholder; re-run 1-setup.bat
  - 'cannot open boost/...'             -> Boost didn't extract; re-run 1-setup.bat
  - 'LNK1104 libboost_thread-vc100...'  -> same, check deps\...\boost_1_60_0\stage\lib exists

BUILDING.md has the full error table.
"@
    }

    $dll = Join-Path $root "src\$($p.Name)\x64\Release\$($p.Name).dll"
    if (-not (Test-Path $dll)) { $dll = Join-Path $root "src\$($p.Name)\x64\Release\$($p.Name).dll" }
    if (-not (Test-Path $dll)) { Fail "$($p.Name) reported success but no DLL was produced at $dll" }

    $dest = Join-Path $root "mods\$($p.Mod)"
    Copy-Item $dll $dest -Force
    Good ("{0}.dll -> mods\{1}\  ({2:N0} bytes)" -f $p.Name, $p.Mod, (Get-Item $dll).Length)
    $built += $p.Name
}

Write-Host ""
Write-Host "  Built: $($built -join ', ')" -ForegroundColor Green
Write-Host "  Next: run 3-install.bat" -ForegroundColor Green
Write-Host ""
Pause-IfInteractive
