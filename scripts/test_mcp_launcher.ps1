param([Parameter(Mandatory)][string]$Executable)
$ErrorActionPreference = 'Stop'

# Keep stdin open while awaiting each response. A single pipe with EOF masks
# buffering bugs in the outer WinExe launcher. Never connect to a user's GUI.
$info = New-Object System.Diagnostics.ProcessStartInfo
$info.FileName = (Resolve-Path -LiteralPath $Executable).Path
$info.Arguments = '--mcp'
$info.UseShellExecute = $false
$info.CreateNoWindow = $true
$info.RedirectStandardInput = $true
$info.RedirectStandardOutput = $true
$info.StandardOutputEncoding = [Text.Encoding]::UTF8
$info.EnvironmentVariables['VECTOR_LINK_PIPE'] = 'VectorLink.PackageTest.' + [Guid]::NewGuid()
$bridge = [Diagnostics.Process]::Start($info)
function Invoke-VectorLinkRpc([int]$Id, [string]$Method, [hashtable]$Parameters) {
    $request = @{jsonrpc='2.0'; id=$Id; method=$Method; params=$Parameters}
    $bridge.StandardInput.WriteLine(($request | ConvertTo-Json -Compress -Depth 6))
    $bridge.StandardInput.Flush()
    $line = $bridge.StandardOutput.ReadLineAsync()
    if (!$line.Wait(10000)) { throw "MCP timeout during $Method" }
    $reply = $line.Result | ConvertFrom-Json
    if ($reply.id -ne $Id -or $reply.error -or !$reply.result) { throw "Invalid MCP response during $Method" }
    return $reply.result
}
try {
    $hello = Invoke-VectorLinkRpc 1 initialize @{
        protocolVersion='2025-06-18'; capabilities=@{}; clientInfo=@{name='package-test';version='1'}
    }
    if ($hello.protocolVersion -ne '2025-06-18') { throw 'MCP negotiation failed' }
    $bridge.StandardInput.WriteLine('{"jsonrpc":"2.0","method":"notifications/initialized"}')
    $list = Invoke-VectorLinkRpc 2 tools/list @{}
    if ($list.tools.name -notcontains 'vl_get_ui_state') { throw 'Missing MCP tools' }
    $skill = Invoke-VectorLinkRpc 3 resources/read @{uri='vector-link://guide/SKILL.md'}
    if ($skill.contents[0].text -notmatch 'vl_get_status') { throw 'Missing embedded skill' }
    $offline = Invoke-VectorLinkRpc 4 tools/call @{name='vl_get_status'; arguments=@{}}
    if (!$offline.isError -or $offline.content[0].text -notmatch 'unavailable') { throw 'Unexpected GUI response' }
    $bridge.StandardInput.Close()
    if (!$bridge.WaitForExit(5000) -or $bridge.ExitCode -ne 0) { throw 'MCP did not exit cleanly at EOF' }
} finally {
    if (!$bridge.HasExited) {
        $bridge.StandardInput.Close()
        if (!$bridge.WaitForExit(3000)) { $bridge.Kill() }
    }
    $bridge.Dispose()
}
