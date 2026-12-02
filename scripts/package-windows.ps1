param(
    [string]$QtRoot,
    [string]$CairoDirectory = 'C:\Program Files\Inkscape\bin',
    [string]$CrtDirectory,
    [string]$AppVersion,
    [switch]$RebuildNative
)
$ErrorActionPreference = 'Stop'
$ProjectRoot = Split-Path $PSScriptRoot -Parent
if (-not $AppVersion) { $AppVersion = & "$PSScriptRoot\get-windows-version.ps1" }
$env:PYTHONUTF8 = '1'
if (-not $QtRoot) { $QtRoot = Join-Path $ProjectRoot '.tools\Qt\6.8.3\msvc2022_64' }
$Tools = Join-Path $ProjectRoot '.tools\Scripts'
$Python = Join-Path $Tools 'python.exe'
$Cmake = Join-Path $Tools 'cmake.exe'
function Invoke-Checked([string]$Command, [string[]]$Arguments) {
    & $Command @Arguments
    if ($LASTEXITCODE -ne 0) { throw "$Command failed (exit $LASTEXITCODE)." }
}
Push-Location $ProjectRoot
try {
    if ($RebuildNative) { & "$PSScriptRoot\build-windows.ps1" -QtRoot $QtRoot -AppVersion $AppVersion }
    $Archive = Join-Path $ProjectRoot '.tools\nsis-download\nsis-3.11.zip'
    $Compiler = Join-Path $ProjectRoot '.tools\nsis-download\nsis-3.11\makensis.exe'
    if (-not (Test-Path -LiteralPath $Archive)) {
        New-Item -ItemType Directory -Force (Split-Path $Archive) | Out-Null
        Invoke-WebRequest -UseBasicParsing -Uri 'https://github.com/tauri-apps/binary-releases/releases/download/nsis-3.11/nsis-3.11.zip' -OutFile $Archive
    }
    if ((Get-FileHash -LiteralPath $Archive -Algorithm SHA256).Hash.ToLowerInvariant() -ne 'c7d27f780ddb6cffb4730138cd1591e841f4b7edb155856901cdf5f214394fa1') {
        throw 'The NSIS archive SHA256 does not match the pinned compiler.'
    }
    if (-not (Test-Path -LiteralPath $Compiler)) {
        Expand-Archive -LiteralPath $Archive -DestinationPath (Split-Path $Archive) -Force
    }
    Invoke-Checked $Cmake @('-S', 'desktop', '-B', 'desktop/build/package', '-G', 'Visual Studio 17 2022', '-A', 'x64', "-DCMAKE_PREFIX_PATH=$QtRoot", "-DEBSD_APP_VERSION=$AppVersion")
    Invoke-Checked $Cmake @('--build', 'desktop/build/package', '--config', 'Release', '--parallel', '4')
    $PackageArguments = @('scripts/package_windows.py', '--version', $AppVersion, '--qt', $QtRoot, '--cairo', $CairoDirectory, '--nsis', $Compiler)
    if ($CrtDirectory) { $PackageArguments += @('--crt', $CrtDirectory) }
    Invoke-Checked $Python $PackageArguments
    Write-Host "Installer ready: dist\EBSD-Studio-$AppVersion-win-x64-Setup.exe"
} finally { Pop-Location }
