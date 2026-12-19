param([string]$BuildDir = (Join-Path $PSScriptRoot '../build/Desktop_Qt_6_5_3_MinGW_64_bit-Debug'))
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'deploy_runtime.ps1')
Copy-LinkRuntime $BuildDir $BuildDir
