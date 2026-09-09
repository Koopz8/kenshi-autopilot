# setup.ps1 — clones and configures every dependency. Run once.
# Does NOT need administrator rights: it sets user-scope environment variables.

. (Join-Path $PSScriptRoot 'common.ps1')

$root = RepoRoot
$deps = DepsRoot

Write-Host ""
Write-Host "  Kenshi Autopilot - dependency setup" -ForegroundColor White
Write-Host "  ===================================" -ForegroundColor White

# ---------------------------------------------------------------------------
Step "Checking for git and git-lfs"

if (-not (Have 'git')) {
    Fail "git is not installed. Get it from https://git-scm.com/download/win then re-run this."
}
Good "git found"

if (-not (Have 'git-lfs')) {
    Fail @"
git-lfs is not installed.

This one matters more than it looks. The Kenshi libraries are stored with Git LFS.
Without it, they download as 132-byte placeholder text files and the build fails
later with 'LNK1107: invalid or corrupt file', which tells you nothing useful.

Install from https://git-lfs.com/ then re-run this script.
"@
}
Good "git-lfs found"

git lfs install --skip-repo | Out-Null
Good "git-lfs initialised"

# ---------------------------------------------------------------------------
Step "Fetching dependencies (headers, prebuilt libraries, Boost 1.60)"

if (Test-Path (Join-Path $deps '.git')) {
    Good "already cloned - pulling any updates"
    Push-Location $deps
    git pull --ff-only 2>&1 | Out-Null
    Pop-Location
} else {
    New-Item -ItemType Directory -Force -Path (Split-Path -Parent $deps) | Out-Null
    Say "   Cloning KenshiLib_Examples_deps (this is a few hundred MB, give it a minute)..."
    git clone https://github.com/BFrizzleFoShizzle/KenshiLib_Examples_deps.git $deps
    if ($LASTEXITCODE -ne 0) { Fail "Clone failed. Check your internet connection and try again." }
    Good "cloned"
}

Push-Location $deps
Say "   Pulling LFS objects..."
git lfs pull
Pop-Location

# ---------------------------------------------------------------------------
Step "Verifying the libraries actually downloaded"

$libDir = Join-Path $deps 'KenshiLib\Libraries'
$expected = @{
    'KenshiLib.lib'        = 1MB
    'OgreMain_x64.lib'     = 1MB
    'MyGUIEngine_x64.lib'  = 1MB
}
foreach ($name in $expected.Keys) {
    $f = Join-Path $libDir $name
    if (-not (Test-Path $f)) { Fail "$name is missing from $libDir" }
    $size = (Get-Item $f).Length
    if ($size -lt $expected[$name]) {
        Fail @"
$name is only $size bytes - that's a Git LFS placeholder, not the real library.

Fix:
    cd "$deps"
    git lfs install
    git lfs pull

Then re-run this script. (A correct KenshiLib.lib is about 3.8 MB.)
"@
    }
    Good ("{0} - {1:N0} bytes" -f $name, $size)
}

# ---------------------------------------------------------------------------
Step "Extracting Boost"

$boostRoot = Join-Path $deps 'boost_1_60_0'
$boostZip  = Join-Path $boostRoot 'boost.zip'

if ((Test-Path (Join-Path $boostRoot 'boost')) -and (Test-Path (Join-Path $boostRoot 'stage'))) {
    Good "already extracted"
} else {
    if (-not (Test-Path $boostZip)) { Fail "boost.zip missing - the LFS pull didn't complete. Re-run this script." }
    Say "   Extracting (takes a minute)..."
    tar -xf $boostZip --directory $boostRoot
    if (-not (Test-Path (Join-Path $boostRoot 'boost'))) { Fail "Boost extraction failed." }
    Good "extracted"
}

$stageLib = Join-Path $boostRoot 'stage\lib'
if (-not (Test-Path $stageLib)) {
    Fail "Boost extracted but '$stageLib' is missing. kenshilib.lib needs the Boost thread library from there."
}
Good "stage\lib present"

# ---------------------------------------------------------------------------
Step "Setting environment variables"

$vars = @{
    'KENSHILIB_DIR'      = (Join-Path $deps 'KenshiLib')
    'KENSHILIB_DEPS_DIR' = $deps
    'BOOST_INCLUDE_PATH' = $boostRoot
    'BOOST_ROOT'         = $boostRoot
}
foreach ($k in $vars.Keys) {
    [Environment]::SetEnvironmentVariable($k, $vars[$k], 'User')   # persists
    Set-Item -Path "env:$k" -Value $vars[$k]                        # this session too
    Good "$k = $($vars[$k])"
}

# ---------------------------------------------------------------------------
Step "Checking compilers (informational - build.bat checks properly)"

$vs2010 = @(
    "${env:ProgramFiles(x86)}\Microsoft Visual Studio 10.0\VC\bin\amd64\cl.exe",
    "${env:ProgramFiles}\Microsoft Visual Studio 10.0\VC\bin\amd64\cl.exe"
) | Where-Object { Test-Path $_ } | Select-Object -First 1

if ($vs2010) {
    Good "Visual C++ 2010 x64 compiler found"
} else {
    Warn "Visual C++ 2010 x64 compiler NOT found."
    Warn "You still need it - see BUILDING.md Part 1. Everything else is ready."
}

Write-Host ""
Write-Host "  Setup complete." -ForegroundColor Green
Write-Host "  Next: run 2-build.bat" -ForegroundColor Green
Write-Host ""
Pause-IfInteractive
