param(
    [string]$VcpkgRoot = $env:VCPKG_ROOT,
    [string]$QtRoot,
    [string]$AppVersion,
    [switch]$SkipDependencies
)
$ErrorActionPreference = 'Stop'
$ProjectRoot = Split-Path $PSScriptRoot -Parent
if (-not $AppVersion) { $AppVersion = & "$PSScriptRoot\get-windows-version.ps1" }
if (-not $QtRoot) { $QtRoot = Join-Path $ProjectRoot '.tools\Qt\6.8.3\msvc2022_64' }
if (-not $VcpkgRoot -or -not (Test-Path "$VcpkgRoot\scripts\buildsystems\vcpkg.cmake")) {
    $VcpkgRoot = Join-Path (Split-Path (Split-Path $ProjectRoot -Parent) -Parent) 'vcpkg'
}
if (-not (Test-Path "$VcpkgRoot\scripts\buildsystems\vcpkg.cmake")) {
    throw 'Specify -VcpkgRoot pointing to an installed vcpkg checkout.'
}
if (-not (Test-Path "$QtRoot\lib\cmake\Qt6WebEngineWidgets")) {
    throw 'Specify -QtRoot pointing to a Qt 6.8+ MSVC SDK with WebEngine, WebChannel and Positioning.'
}
$env:VCPKG_ROOT = (Resolve-Path $VcpkgRoot).Path
$env:PYTHONUTF8 = '1'
$LocalTools = Join-Path $ProjectRoot '.tools\Scripts'
if (Test-Path $LocalTools) { $env:PATH = "$LocalTools;$env:PATH" }
$Cmake = (Get-Command cmake.exe -ErrorAction Stop).Source
$Uv = if (Test-Path "$LocalTools\uv.exe") { "$LocalTools\uv.exe" } else { 'uv.exe' }

function Invoke-Checked([string]$Command, [string[]]$Arguments) {
    & $Command @Arguments
    if ($LASTEXITCODE -ne 0) { throw "$Command failed (exit $LASTEXITCODE)." }
}

# The pinned vcpkg scripts request an MSYS runtime archive that is no longer
# mirrored. Use the same verified native MinGW pkgconf archive directly.
if (-not $env:PKG_CONFIG) {
    $PkgRoot = Join-Path $ProjectRoot '.tools\pkgconf'
    $PkgExe = Join-Path $PkgRoot 'mingw64\bin\pkg-config.exe'
    if (-not (Test-Path -LiteralPath $PkgExe)) {
        New-Item -ItemType Directory -Force -Path $PkgRoot | Out-Null
        $PkgArchive = Join-Path $PkgRoot 'pkgconf-2.3.0.pkg.tar.zst'
        $ExpectedHash = '5373f050060678166968e09a4dd8ad30324c5dc37842c3517ebc9eb7be7e09d37d2873ff9dc4831c283556b68a0776f06fa6f91d799020b04282b4a3f378a2c4'
        # The geo redirector can select a mirror with an interactive bot check.
        # Use fixed mirrors and verify every response before extracting it.
        $PkgMirrors = @(
            'https://repo.msys2.org/mingw/mingw64',
            'https://mirror.umd.edu/msys2/mingw/mingw64',
            'https://mirror.accum.se/mirror/msys2.org/mingw/mingw64'
        )
        $PkgVerified = $false
        foreach ($PkgMirror in $PkgMirrors) {
            try {
                Write-Host "Downloading pinned pkgconf from $PkgMirror"
                Invoke-WebRequest -UseBasicParsing -TimeoutSec 60 -Uri "$PkgMirror/mingw-w64-x86_64-pkgconf-1~2.3.0-1-any.pkg.tar.zst" -OutFile $PkgArchive
                if ((Get-FileHash -LiteralPath $PkgArchive -Algorithm SHA512).Hash.ToLowerInvariant() -ne $ExpectedHash) {
                    throw 'pkgconf archive SHA512 does not match the pinned vcpkg manifest.'
                }
                $PkgVerified = $true
                break
            } catch {
                Write-Warning "Failed to obtain a SHA512-verified pkgconf archive from $PkgMirror; trying the next source."
            }
        }
        if (-not $PkgVerified) {
            throw 'All pkgconf mirrors failed or returned an archive with the wrong SHA512.'
        }
        Push-Location $PkgRoot
        try { Invoke-Checked $Cmake @('-E', 'tar', 'xf', $PkgArchive) } finally { Pop-Location }
        if (-not (Test-Path -LiteralPath $PkgExe)) { throw 'The verified pkgconf archive did not contain pkg-config.exe.' }
    }
    $env:PKG_CONFIG = $PkgExe
}
$env:VCPKG_KEEP_ENV_VARS = (@($env:VCPKG_KEEP_ENV_VARS -split ';') + 'PKG_CONFIG' | Where-Object { $_ } | Select-Object -Unique) -join ';'

Push-Location $ProjectRoot
try {
    if (-not $SkipDependencies) {
        Invoke-Checked $Uv @('sync', '--project', 'py_backend', '--locked', '--python', '3.9', '--link-mode', 'copy')
        Push-Location frontend
        try {
            # Follow the existing Bun lockfile; npm install re-resolves ranges.
            Invoke-Checked 'npm.cmd' @('exec', '--yes', '--package', 'bun@1.3.14', '--', 'bun', 'install', '--frozen-lockfile', '--ignore-scripts')
        } finally { Pop-Location }
    }
    Invoke-Checked $Cmake @('--preset', 'windows-release', '-S', 'cpp_backend', '-DVCPKG_MANIFEST_INSTALL=ON')
    Invoke-Checked $Cmake @('--build', 'cpp_backend/build/windows', '--config', 'Release', '--parallel', '4')
    Push-Location frontend
    try { Invoke-Checked 'npm.cmd' @('run', 'generate:desktop') } finally { Pop-Location }
    Invoke-Checked $Cmake @('-S', 'desktop', '-B', 'desktop/build/windows', '-G', 'Visual Studio 17 2022', '-A', 'x64', "-DCMAKE_PREFIX_PATH=$QtRoot", "-DEBSD_APP_VERSION=$AppVersion")
    Invoke-Checked $Cmake @('--build', 'desktop/build/windows', '--config', 'Release', '--parallel', '4')
    Invoke-Checked "$QtRoot\bin\windeployqt.exe" @('--release', '--no-translations', '--no-system-d3d-compiler', '--no-opengl-sw', 'desktop/build/windows/Release/ebsd_desktop.exe')
    Write-Host 'Desktop build complete. Run rundesktop.bat.'
} finally { Pop-Location }
