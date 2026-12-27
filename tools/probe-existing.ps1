$ErrorActionPreference='Stop'
. "$PSScriptRoot/windows-build-tools.ps1"
$script:UnoAbiProbeRoot=Join-Path (Split-Path -Parent $PSScriptRoot) 'preflight-qa'
$t=Get-RecompBuildTools
$t | ConvertTo-Json -Compress
