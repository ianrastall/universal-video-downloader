# Build and package the release with the Titania toolchain active.
param([string] $Preset = 'windows-msvc-release')

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'app.ps1')
$root = Split-Path -Parent $PSScriptRoot
$build = Join-Path $root "build\$Preset"

Push-Location $root
try {
    cmake --preset $Preset
    if ($LASTEXITCODE -ne 0) { throw 'Could not configure the release.' }
    cmake --build --preset $Preset
    if ($LASTEXITCODE -ne 0) { throw 'Could not build the release.' }
} finally {
    Pop-Location
}

$legacy = Get-Content -LiteralPath (Join-Path $PSScriptRoot 'jupiter-files.txt') |
    Where-Object { $_ -and !($_.StartsWith('#')) }
$package = @{
    BuildDir = $build
    Files = @('UniversalVideoDownloader.exe', 'universal-video-downloader-cli.exe',
        'universalvideodownloader_c.dll', 'qtadvanceddocking-qt6.dll', 'miniz.dll')
    DeleteFiles = $legacy
    SetupIcon = Join-Path $root 'app\resources\app.ico'
    OutputDir = Join-Path $root 'build\installer'
    Notices = @(
        (Join-Path $root 'LICENSE')
        (Join-Path $root 'THIRD_PARTY.md')
        (Join-Path $root 'installer\licenses\Qt-Advanced-Docking-System-LICENSE.txt')
        (Join-Path $root 'installer\licenses\miniz-LICENSE.txt')
    )
}
& (Join-Path (Get-TitaniaUiRoot $build) 'tools\Build-TitaniaInstaller.ps1') @App @package

$setup = Join-Path $package.OutputDir 'UniversalVideoDownloaderSetup.exe'
$sum = Get-FileHash -LiteralPath $setup -Algorithm SHA256
"$($sum.Hash.ToLowerInvariant())  $([IO.Path]::GetFileName($setup))" |
    Set-Content -LiteralPath (Join-Path $package.OutputDir 'SHA256SUMS.txt') -Encoding ascii
