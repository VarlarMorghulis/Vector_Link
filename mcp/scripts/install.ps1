param(
    [Parameter(Mandatory)][string]$Executable,
    [string]$SkillRoot
)
$ErrorActionPreference = 'Stop'
$item = Get-Item -LiteralPath $Executable
if ($item.PSIsContainer -or $item.Extension -ne '.exe' -or $item.FullName -match '[\\/]Vector_Link_Package[\\/]') {
    throw 'Select the stable outer executable, not the extracted cache.'
}
if ($SkillRoot) {
    $destination = Join-Path $SkillRoot 'vector-link'
    if (Test-Path -LiteralPath $destination) {
        Write-Warning 'Existing vector-link skill preserved. Review it before upgrading.'
    } else {
        $source = Split-Path -Parent $PSScriptRoot
        New-Item -ItemType Directory -Path $destination | Out-Null
        foreach ($name in @('SKILL.md', 'SAFETY.md', 'TOOLS.md', 'INSTALL.md', 'examples', 'scripts')) {
            Copy-Item -LiteralPath (Join-Path $source $name) -Destination $destination -Recurse
        }
    }
}
@{mcpServers = @{'vector-link' = @{command = $item.FullName; args = @('--mcp')}}} | ConvertTo-Json -Depth 6
