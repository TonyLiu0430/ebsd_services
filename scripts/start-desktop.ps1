param([string]$DataDirectory)
$ErrorActionPreference = 'Stop'
$ProjectRoot = Split-Path $PSScriptRoot -Parent
$DesktopExe = Join-Path $ProjectRoot 'desktop\build\windows\Release\ebsd_desktop.exe'
foreach ($Required in @($DesktopExe, "$ProjectRoot\py_backend\.venv\Scripts\python.exe", "$ProjectRoot\cpp_backend\build\windows\Release\ebsd_cpp_backend.exe", "$ProjectRoot\frontend\.output\public\index.html")) {
    if (-not (Test-Path -LiteralPath $Required)) {
        throw "Missing: $Required. Run scripts\build-windows.ps1 first."
    }
}
$LaunchArguments = @('--project-root', ('"{0}"' -f $ProjectRoot))
if ($DataDirectory) { $LaunchArguments += @('--data-dir', ('"{0}"' -f $DataDirectory)) }
# The user explicitly launches this interactive desktop window. Backend child
# consoles are hidden by the Qt process supervisor.
Start-Process -FilePath $DesktopExe -ArgumentList $LaunchArguments -WorkingDirectory $ProjectRoot -WindowStyle Normal
