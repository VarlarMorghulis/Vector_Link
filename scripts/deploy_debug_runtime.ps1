$ErrorActionPreference = 'Stop'

$root = Split-Path -Parent $PSScriptRoot
$debugDir = Join-Path $root 'build\Desktop_Qt_6_5_3_MinGW_64_bit-Debug'
$qtBin = 'D:\Qt\6.5.3\mingw_64\bin'
$qtPlatforms = 'D:\Qt\6.5.3\mingw_64\plugins\platforms'
$mingwBin = 'D:\Qt\Tools\mingw1120_64\bin'

if (!(Test-Path -LiteralPath $debugDir)) {
    throw "Debug build directory not found: $debugDir"
}

$runtimeFiles = @(
    (Join-Path $qtBin 'Qt6Core.dll'),
    (Join-Path $qtBin 'Qt6Gui.dll'),
    (Join-Path $qtBin 'Qt6Widgets.dll'),
    (Join-Path $qtBin 'Qt6SerialPort.dll'),
    (Join-Path $qtBin 'Qt6PrintSupport.dll'),
    (Join-Path $mingwBin 'libgcc_s_seh-1.dll'),
    (Join-Path $mingwBin 'libstdc++-6.dll'),
    (Join-Path $mingwBin 'libwinpthread-1.dll')
)

foreach ($file in $runtimeFiles) {
    if (!(Test-Path -LiteralPath $file)) {
        throw "Runtime file not found: $file"
    }
    Copy-Item -LiteralPath $file -Destination $debugDir -Force
}

$platformDest = Join-Path $debugDir 'platforms'
New-Item -ItemType Directory -Force -Path $platformDest | Out-Null
Copy-Item -LiteralPath (Join-Path $qtPlatforms 'qwindows.dll') -Destination $platformDest -Force

Write-Host "Deployed Qt debug runtime to $debugDir"
