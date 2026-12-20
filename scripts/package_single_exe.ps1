param([string]$BuildDir = (Join-Path $PSScriptRoot '../build/regression'))
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'deploy_runtime.ps1')
$root = Split-Path -Parent $PSScriptRoot
$BuildDir = (Resolve-Path -LiteralPath $BuildDir).Path
if ((Get-LinkBuildValue $BuildDir 'CMAKE_BUILD_TYPE') -ne 'Release' -or
    (Get-LinkBuildValue $BuildDir 'BUILD_TESTING') -ne 'ON' -or
    (Resolve-Path -LiteralPath (Get-LinkBuildValue $BuildDir 'CMAKE_HOME_DIRECTORY')).Path -ne $root) {
    throw 'Use a Release build with BUILD_TESTING=ON from this checkout (cmake --preset tests).'
}
cmake --build $BuildDir --parallel 6
if ($LASTEXITCODE) { throw 'Release build failed.' }
ctest --test-dir $BuildDir --no-tests=error --output-on-failure -j 3
if ($LASTEXITCODE) { throw 'Regression tests failed.' }
$version = Get-LinkBuildValue $BuildDir 'CMAKE_PROJECT_VERSION'
$changes = Get-Content -LiteralPath (Join-Path $root 'CHANGELOG.md') -Raw -Encoding UTF8
$entry = [regex]::Match($changes, '(?ms)^## ' + [regex]::Escape($version) + '\s+(.+?)(?=^## |\z)')
if (!$entry.Success) { throw "Missing release notes for $version" }

# Create the package outside outputs. Never zip a previous deployment.
$stage = Join-Path $root ('build/package-' + [guid]::NewGuid().ToString('N'))
$portable = Join-Path $stage 'Vector_Link_Portable'
$releaseExe = Join-Path $BuildDir 'Vector_Link.exe'
$payloadZip = Join-Path $stage 'Vector_Link_payload.zip'
$latestJson = Join-Path $stage 'latest.json'
$iconPath = Join-Path $stage 'launcher_motor.ico'
$launcherSource = Join-Path $PSScriptRoot 'Vector_LinkLauncher.cs'
$logoPath = Join-Path $root 'resources/launcher_motor.png'
$kit = Join-Path $stage 'Vector_Link_AI_Kit.zip'
New-Item -ItemType Directory -Path $portable -Force | Out-Null
Copy-Item -LiteralPath $releaseExe -Destination $portable
Copy-Item -LiteralPath (Join-Path $BuildDir 'Vector_Link_AI_Kit.zip') -Destination $kit
Copy-LinkRuntime $BuildDir $portable
Copy-Item -LiteralPath (Join-Path $root 'LICENSE') -Destination $portable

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

[System.IO.Compression.ZipFile]::CreateFromDirectory(
    $portable,
    $payloadZip,
    [System.IO.Compression.CompressionLevel]::Optimal,
    $false)

$csc = Join-Path $env:WINDIR 'Microsoft.NET\Framework64\v4.0.30319\csc.exe'
if (!(Test-Path -LiteralPath $csc)) {
    throw "C# compiler is missing: $csc"
}
$launcher = Join-Path $stage 'Vector_Link.exe'
$versionSource = Join-Path $stage 'Version.cs'
@"
using System.Reflection;
[assembly: AssemblyProduct("Vector Link")]
[assembly: AssemblyVersion("$version.0")]
[assembly: AssemblyFileVersion("$version.0")]
[assembly: AssemblyInformationalVersion("$version")]
"@ | Set-Content -LiteralPath $versionSource -Encoding ASCII
$arguments = @(
    '/nologo',
    '/target:winexe',
    '/platform:x64',
    "/out:$launcher",
    "/win32icon:$iconPath",
    "/resource:$payloadZip,Vector_Link_payload.zip",
    '/reference:System.IO.Compression.dll',
    '/reference:System.IO.Compression.FileSystem.dll',
    $launcherSource,
    $versionSource
)
& $csc @arguments
if ($LASTEXITCODE -ne 0 -or !(Test-Path -LiteralPath $launcher)) {
    throw "Launcher compilation failed."
}

& (Join-Path $PSScriptRoot 'test_mcp_launcher.ps1') -Executable $launcher
# Read the resource from the finished launcher, not only the staging ZIP.
$assembly = [Reflection.Assembly]::Load([IO.File]::ReadAllBytes($launcher))
$payload = $assembly.GetManifestResourceStream('Vector_Link_payload.zip')
$zip = [IO.Compression.ZipArchive]::new($payload, [IO.Compression.ZipArchiveMode]::Read, $true)
try {
    $inner = $zip.GetEntry('Vector_Link.exe').Open()
    try { $embeddedHash = (Get-FileHash -InputStream $inner -Algorithm SHA256).Hash }
    finally { $inner.Dispose() }
} finally {
    $zip.Dispose()
    $payload.Dispose()
}
if ($embeddedHash -ne (Get-FileHash -LiteralPath $releaseExe).Hash) {
    throw 'Packaged application does not match Release.'
}
$export = Join-Path $stage 'check.zip'
$process = Start-Process -FilePath $launcher -ArgumentList ('--export-ai-kit "' + $export + '"') -WindowStyle Hidden -PassThru -Wait
if ($process.ExitCode -ne 0 -or (Get-FileHash $export).Hash -ne (Get-FileHash $kit).Hash) {
    throw 'Embedded AI Kit does not match Release.'
}
$exeItem = Get-Item -LiteralPath $launcher
$sha256 = (Get-FileHash -LiteralPath $launcher -Algorithm SHA256).Hash.ToLowerInvariant()
$manifest = [ordered]@{
    version      = $version
    tag          = "v$version"
    published_at = (Get-Date).ToUniversalTime().ToString('yyyy-MM-ddTHH:mm:ssZ')
    exe_name     = 'Vector_Link.exe'
    download_url = "https://github.com/VarlarMorghulis/Vector_Link/releases/download/v$version/Vector_Link.exe"
    sha256       = $sha256
    size         = [int64]$exeItem.Length
    notes        = "## Vector Link v$version`n" + $entry.Groups[1].Value.Trim()
}
$manifestJson = $manifest | ConvertTo-Json -Depth 4
[System.IO.File]::WriteAllText($latestJson, $manifestJson, (New-Object System.Text.UTF8Encoding($false)))

$sums = Join-Path $stage 'SHA256SUMS.txt'
$checks = foreach ($file in @($launcher, $kit, $latestJson, $payloadZip)) {
    (Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash.ToLowerInvariant() + '  ' + (Split-Path -Leaf $file)
}
[IO.File]::WriteAllLines($sums, [string[]]$checks, [Text.Encoding]::ASCII)

$output = Join-Path $root 'outputs'
New-Item -ItemType Directory -Force -Path $output | Out-Null
$previous = Join-Path $output 'Vector_Link_Portable'
if (Test-Path -LiteralPath $previous) {
    $item = Get-Item -LiteralPath $previous
    if ($item.LinkType -or !$item.PSIsContainer -or $item.FullName -ne $previous) {
        throw "Unexpected portable output path: $previous"
    }
    Move-Item -LiteralPath $previous -Destination (Join-Path $stage 'previous')
}
Move-Item -LiteralPath $portable -Destination $output
foreach ($file in @($launcher, $kit, $payloadZip, $iconPath, $latestJson, $sums)) {
    Move-Item -LiteralPath $file -Destination (Join-Path $output (Split-Path -Leaf $file)) -Force
}
Write-Host "Vector Link $version verified in $output"
