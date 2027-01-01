<#
.SYNOPSIS
    Fetches the third-party code, then configures and builds Pistachio.

.EXAMPLE
    .\build.ps1                 Build Release
    .\build.ps1 -Run            Build, then start the app
    .\build.ps1 -Open           Generate the solution and open it in Visual Studio
    .\build.ps1 -Config Debug   Build Debug
    .\build.ps1 -Clean          Reconfigure from scratch first
#>
param(
    [ValidateSet('Debug', 'Release', 'RelWithDebInfo', 'MinSizeRel')]
    [string]$Config = 'Release',
    [switch]$Run,
    [switch]$Open,
    [switch]$Clean
)

$ErrorActionPreference = 'Stop'
Set-Location $PSScriptRoot

function Fail([string]$Message) {
    Write-Host "ERROR: $Message" -ForegroundColor Red
    exit 1
}

# --- Tools -------------------------------------------------------------------
if (-not (Get-Command git -ErrorAction SilentlyContinue)) {
    Fail 'Git was not found. Install it from https://git-scm.com and open a new terminal.'
}

$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
if (-not (Test-Path $vswhere)) {
    Fail 'Visual Studio was not found. Install it with the "Desktop development with C++" workload.'
}

$vsQuery = @('-latest', '-products', '*', '-requires', 'Microsoft.VisualStudio.Component.VC.Tools.x86.x64')
$vsPath = & $vswhere @vsQuery -property installationPath | Select-Object -First 1
$vsVersion = & $vswhere @vsQuery -property installationVersion | Select-Object -First 1
if (-not $vsPath) {
    Fail 'Visual Studio has no C++ tools. Add the "Desktop development with C++" workload in the Visual Studio Installer.'
}

switch (([string]$vsVersion).Split('.')[0]) {
    '18'    { $generator = 'Visual Studio 18 2026'; $minCMake = [version]'4.2' }
    '17'    { $generator = 'Visual Studio 17 2022'; $minCMake = [version]'3.21' }
    default { Fail "Visual Studio version $vsVersion is not supported. Use Visual Studio 2022 or 2026." }
}

$cmake = 'cmake'
if (-not (Get-Command cmake -ErrorAction SilentlyContinue)) {
    # Visual Studio ships its own copy.
    $cmake = Join-Path $vsPath 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'
    if (-not (Test-Path $cmake)) { Fail 'CMake was not found. Install it from https://cmake.org/download' }
}

$versionLine = & $cmake --version | Select-Object -First 1
if ($versionLine -match '(\d+\.\d+(\.\d+)?)' -and [version]$Matches[1] -lt $minCMake) {
    Fail "CMake $($Matches[1]) is too old for $generator. Version $minCMake or newer is needed."
}

# --- Third-party code --------------------------------------------------------
Write-Host '== Fetching third-party code' -ForegroundColor Cyan
for ($attempt = 1; ; $attempt++) {
    & git submodule update --init --depth 1
    # Older clones still have FreeType set to be skipped, --checkout overrides that.
    if ($LASTEXITCODE -eq 0) { & git submodule update --init --depth 1 --checkout external/freetype }
    if ($LASTEXITCODE -eq 0) { break }
    if ($attempt -ge 3) { Fail 'Could not fetch the submodules. Check your connection to github.com and run this again.' }
    Write-Host "Fetch failed, retrying ($attempt of 2)..." -ForegroundColor Yellow
    Start-Sleep -Seconds 5
}

# --- Configure and build -----------------------------------------------------
if ($Clean -and (Test-Path build)) { Remove-Item -Recurse -Force build }

Write-Host "== Configuring ($generator)" -ForegroundColor Cyan
& $cmake -S . -B build -G $generator -A x64
if ($LASTEXITCODE -ne 0) { Fail 'CMake configure failed. If you changed Visual Studio version, try again with -Clean.' }

# Visual Studio 2026 gets a .slnx, 2022 a .sln.
$solution = @('build\Pistachio.slnx', 'build\Pistachio.sln') | Where-Object { Test-Path $_ } | Select-Object -First 1

if ($Open) {
    if (-not $solution) { Fail 'CMake did not generate a solution file.' }
    Write-Host "== Opening $solution" -ForegroundColor Cyan
    & (Join-Path $vsPath 'Common7\IDE\devenv.exe') (Resolve-Path $solution).Path
    exit 0
}

Write-Host "== Building $Config" -ForegroundColor Cyan
& $cmake --build build --config $Config --parallel
if ($LASTEXITCODE -ne 0) { Fail 'Build failed. Look for the first line containing "error" above.' }

$exe = "build\bin\$Config\Pistachio.exe"
Write-Host "== Built $exe" -ForegroundColor Green
Write-Host "   Solution: $solution"

# The app finds its assets relative to the working directory: the repo root.
if ($Run) { & ".\$exe" }
