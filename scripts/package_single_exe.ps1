$ErrorActionPreference = 'Stop'

$root = Split-Path -Parent $PSScriptRoot
$portable = Join-Path $root 'outputs\Vector_Link_Portable'
$releaseExe = Join-Path $root 'build\Desktop_Qt_6_5_3_MinGW_64_bit-Release\Vector_Link.exe'
$payloadZip = Join-Path $root 'outputs\Vector_Link_payload.zip'
$latestJson = Join-Path $root 'outputs\latest.json'
$iconPath = Join-Path $root 'outputs\launcher_motor.ico'
$launcherSource = Join-Path $PSScriptRoot 'Vector_LinkLauncher.cs'
$desktopExe = Join-Path ([Environment]::GetFolderPath('Desktop')) 'Vector_Link.exe'
$logoPath = Join-Path $root 'resources\launcher_motor.png'
$qtBin = 'D:\Qt\6.5.3\mingw_64\bin'
$qtPlatforms = 'D:\Qt\6.5.3\mingw_64\plugins\platforms'
$qtTls = 'D:\Qt\6.5.3\mingw_64\plugins\tls'
$mingwBin = 'D:\Qt\Tools\mingw1120_64\bin'

New-Item -ItemType Directory -Force -Path $portable | Out-Null
$releaseKit = Join-Path (Split-Path -Parent $releaseExe) 'Vector_Link_AI_Kit.zip'
$kit = Join-Path $root 'outputs\Vector_Link_AI_Kit.zip'
if (!(Test-Path -LiteralPath $releaseExe) -or !(Test-Path -LiteralPath $releaseKit)) {
    throw 'Build Release with its embedded AI Kit before packaging.'
}
Copy-Item -LiteralPath $releaseExe -Destination (Join-Path $portable 'Vector_Link.exe') -Force
Copy-Item -LiteralPath $releaseKit -Destination $kit -Force
if (Test-Path -LiteralPath $qtBin) {
    foreach ($dll in @('Qt6Core.dll', 'Qt6Gui.dll', 'Qt6Widgets.dll', 'Qt6SerialPort.dll', 'Qt6PrintSupport.dll', 'Qt6Network.dll')) {
        $src = Join-Path $qtBin $dll
        if (Test-Path -LiteralPath $src) {
            Copy-Item -LiteralPath $src -Destination $portable -Force
        }
    }
    foreach ($dll in @('libgcc_s_seh-1.dll', 'libstdc++-6.dll', 'libwinpthread-1.dll')) {
        $src = Join-Path $mingwBin $dll
        if (Test-Path -LiteralPath $src) {
            Copy-Item -LiteralPath $src -Destination $portable -Force
        }
    }
    $portablePlatforms = Join-Path $portable 'platforms'
    New-Item -ItemType Directory -Force -Path $portablePlatforms | Out-Null
    Copy-Item -LiteralPath (Join-Path $qtPlatforms 'qwindows.dll') -Destination $portablePlatforms -Force

    $portableTls = Join-Path $portable 'tls'
    New-Item -ItemType Directory -Force -Path $portableTls | Out-Null
    Copy-Item -LiteralPath (Join-Path $qtTls 'qschannelbackend.dll') -Destination $portableTls -Force
}

if (!(Test-Path -LiteralPath (Join-Path $portable 'Vector_Link.exe'))) {
    throw "Portable application is missing: $portable"
}
if (!(Test-Path -LiteralPath $logoPath)) {
    throw "Launcher logo is missing: $logoPath"
}

Add-Type -AssemblyName System.Drawing
Add-Type -AssemblyName System.IO.Compression.FileSystem

$source = [System.Drawing.Image]::FromFile($logoPath)
$sizes = @(16, 32, 48, 64, 128, 256)
$pngs = New-Object System.Collections.Generic.List[byte[]]
try {
    foreach ($size in $sizes) {
        $bitmap = New-Object System.Drawing.Bitmap $size, $size, ([System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
        $graphics = [System.Drawing.Graphics]::FromImage($bitmap)
        try {
            $graphics.Clear([System.Drawing.Color]::Transparent)
            $graphics.CompositingQuality = [System.Drawing.Drawing2D.CompositingQuality]::HighQuality
            $graphics.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
            $graphics.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::HighQuality
            $graphics.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::HighQuality
            $graphics.DrawImage($source, 0, 0, $size, $size)
        } finally {
            $graphics.Dispose()
        }
        $stream = New-Object System.IO.MemoryStream
        try {
            $bitmap.Save($stream, [System.Drawing.Imaging.ImageFormat]::Png)
            $pngs.Add($stream.ToArray())
        } finally {
            $stream.Dispose()
            $bitmap.Dispose()
        }
    }
} finally {
    $source.Dispose()
}

$iconStream = [System.IO.File]::Create($iconPath)
$writer = New-Object System.IO.BinaryWriter $iconStream
try {
    $writer.Write([UInt16]0)
    $writer.Write([UInt16]1)
    $writer.Write([UInt16]$pngs.Count)
    $offset = 6 + 16 * $pngs.Count
    for ($i = 0; $i -lt $pngs.Count; $i++) {
        $size = $sizes[$i]
        $dimension = [byte]$(if ($size -eq 256) { 0 } else { $size })
        $writer.Write($dimension)
        $writer.Write($dimension)
        $writer.Write([byte]0)
        $writer.Write([byte]0)
        $writer.Write([UInt16]1)
        $writer.Write([UInt16]32)
        $writer.Write([UInt32]$pngs[$i].Length)
        $writer.Write([UInt32]$offset)
        $offset += $pngs[$i].Length
    }
    foreach ($png in $pngs) {
        $writer.Write($png)
    }
} finally {
    $writer.Dispose()
    $iconStream.Dispose()
}

if (Test-Path -LiteralPath $payloadZip) {
    Remove-Item -LiteralPath $payloadZip -Force
}
[System.IO.Compression.ZipFile]::CreateFromDirectory(
    $portable,
    $payloadZip,
    [System.IO.Compression.CompressionLevel]::Optimal,
    $false)

$csc = 'C:\Windows\Microsoft.NET\Framework64\v4.0.30319\csc.exe'
if (!(Test-Path -LiteralPath $csc)) {
    throw "C# compiler is missing: $csc"
}
$launcher = Join-Path $root 'outputs\Vector_Link.exe'
$arguments = @(
    '/nologo',
    '/target:winexe',
    '/platform:x64',
    "/out:$launcher",
    "/win32icon:$iconPath",
    "/resource:$payloadZip,Vector_Link_payload.zip",
    '/reference:System.IO.Compression.dll',
    '/reference:System.IO.Compression.FileSystem.dll',
    $launcherSource
)
& $csc @arguments
if ($LASTEXITCODE -ne 0 -or !(Test-Path -LiteralPath $launcher)) {
    throw "Launcher compilation failed."
}

& (Join-Path $PSScriptRoot 'test_mcp_launcher.ps1') -Executable $launcher
Copy-Item -LiteralPath $launcher -Destination $desktopExe -Force
$cmakeContent = Get-Content -LiteralPath (Join-Path $root 'CMakeLists.txt') -Raw -Encoding UTF8
$version = '2026.11.0'
if ($cmakeContent -match 'project\s*\(\s*Vector_Link\s+VERSION\s+([0-9]+\.[0-9]+(?:\.[0-9]+)?)') {
    $version = $Matches[1]
}
$exeItem = Get-Item -LiteralPath $desktopExe
$sha256 = (Get-FileHash -LiteralPath $desktopExe -Algorithm SHA256).Hash.ToLowerInvariant()
$manifest = [ordered]@{
    version      = $version
    tag          = "v$version"
    published_at = (Get-Date).ToUniversalTime().ToString('yyyy-MM-ddTHH:mm:ssZ')
    exe_name     = 'Vector_Link.exe'
    download_url = "https://github.com/VarlarMorghulis/Vector_Link/releases/download/v$version/Vector_Link.exe"
    sha256       = $sha256
    size         = [int64]$exeItem.Length
    notes        = "## Vector Link v$version`n- 统一参数、调试和串口选择器的下拉样式`n- 使用圆角列表、灰色高亮和当前选项勾选标记"
}
$manifestJson = $manifest | ConvertTo-Json -Depth 4
[System.IO.File]::WriteAllText($latestJson, $manifestJson, (New-Object System.Text.UTF8Encoding($false)))

$sums = Join-Path $root 'outputs\SHA256SUMS.txt'
$checks = foreach ($file in @($launcher, $kit, $latestJson)) {
    (Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash.ToLowerInvariant() + '  ' + (Split-Path -Leaf $file)
}
[IO.File]::WriteAllLines($sums, [string[]]$checks, [Text.Encoding]::ASCII)
Get-Item $iconPath, $payloadZip, $latestJson, $kit, $sums, $desktopExe |
    Select-Object FullName, Length, LastWriteTime
