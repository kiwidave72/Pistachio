<#
.SYNOPSIS
    Installs the ready-made OpenCASCADE 7.9.3 package, which the STEP plugin
    (pistachio_step) needs.

.DESCRIPTION
    Downloads about 260 MB from OpenCASCADE's GitHub releases, checks the file,
    and unpacks the parts we use. Run build.ps1 afterwards.

.EXAMPLE
    .\install-opencascade.ps1
#>
param(
    # CMakeLists.txt looks here. For another folder, set the environment variable
    # OpenCASCADE_DIR to its opencascade-7.9.3-vc14-64 subfolder.
    [string]$Folder = 'C:\opencascade-7.9.3'
)

$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'   # The progress bar makes the download much slower.

$name = 'opencascade-7.9.3-vc14-64'
$url = "https://github.com/Open-Cascade-SAS/OCCT/releases/download/V7_9_3/$name-combined.zip"
$sha256 = 'AFBEF3457FBC4A2BDCA0608E0FE284392F51E4C2C42CCBFB9DF7168D8E4EB9B3'

# The package also holds Qt, VTK and more, which only OpenCASCADE's own tools use.
$parts = @($name) + (@(
    'ffmpeg-3.3.4-64', 'freeimage-3.18.0-x64', 'freetype-2.13.3-x64',
    'jemalloc-vc14-64', 'openvr-1.14.15-64', 'tbb-2021.13.0-x64'
) | ForEach-Object { "3rdparty-vc14-64/$_" })

if (Test-Path (Join-Path $Folder "$name\inc\Standard_Version.hxx")) {
    Write-Host "OpenCASCADE is already in $Folder" -ForegroundColor Green
    exit 0
}

$zip = Join-Path $env:TEMP "$name-combined.zip"
Write-Host "== Downloading $url" -ForegroundColor Cyan
Invoke-WebRequest -Uri $url -OutFile $zip -UseBasicParsing

if ((Get-FileHash $zip -Algorithm SHA256).Hash -ne $sha256) {
    Remove-Item $zip
    Write-Host 'ERROR: The download is damaged. Run this again.' -ForegroundColor Red
    exit 1
}

Write-Host "== Unpacking to $Folder" -ForegroundColor Cyan
New-Item -ItemType Directory -Force $Folder | Out-Null
# Windows' own tar reads zip files. A tar from Git would not.
& "$env:SystemRoot\System32\tar.exe" -xf $zip -C $Folder $parts
if ($LASTEXITCODE -ne 0) {
    Write-Host "ERROR: Could not unpack $zip" -ForegroundColor Red
    exit 1
}

Remove-Item $zip
Write-Host "== OpenCASCADE 7.9.3 is in $Folder. Now run build.ps1" -ForegroundColor Green
