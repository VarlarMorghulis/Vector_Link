# Read paths from the active MinGW kit, including custom Qt Creator builds.
function Get-LinkBuildValue([string]$BuildDir, [string]$Key) {
    $line = Get-Content -LiteralPath (Join-Path $BuildDir 'CMakeCache.txt') |
        Where-Object { $_ -match "^$Key\:[^=]+=" } | Select-Object -First 1
    if (!$line) { throw "Missing $Key in $BuildDir/CMakeCache.txt" }
    return ($line -split '=', 2)[1]
}

function Copy-LinkRuntime([string]$BuildDir, [string]$Destination) {
    $qt = (Resolve-Path -LiteralPath (Join-Path (Get-LinkBuildValue $BuildDir 'Qt6_DIR') '../../..')).Path
    $compiler = Split-Path -Parent (Get-LinkBuildValue $BuildDir 'CMAKE_CXX_COMPILER')
    $files = @{}
    foreach ($name in 'Core','Gui','Widgets','SerialPort','PrintSupport','Network') {
        $files["Qt6$name.dll"] = Join-Path $qt "bin/Qt6$name.dll"
    }
    foreach ($dll in 'libgcc_s_seh-1.dll','libstdc++-6.dll','libwinpthread-1.dll') {
        $files[$dll] = Join-Path $compiler $dll
    }
    foreach ($plugin in 'platforms/qwindows.dll','tls/qschannelbackend.dll') {
        $files[$plugin] = Join-Path $qt "plugins/$plugin"
    }
    foreach ($item in $files.GetEnumerator()) {
        if (!(Test-Path -LiteralPath $item.Value -PathType Leaf)) {
            throw "Runtime file missing: $($item.Value)"
        }
        $target = Join-Path $Destination $item.Key
        New-Item -ItemType Directory -Force -Path (Split-Path -Parent $target) | Out-Null
        Copy-Item -LiteralPath $item.Value -Destination $target -Force
    }
}
