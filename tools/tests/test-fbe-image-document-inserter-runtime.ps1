[CmdletBinding()]
param([string]$FbeExe = (Join-Path $PSScriptRoot '..\..\out\Release\FBE.exe'), [int]$TimeoutSeconds = 180, [ValidateSet('Win32','x64')][string]$Platform = 'Win32')
$ErrorActionPreference='Stop'

. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
. (Join-Path $PSScriptRoot '../build/PeBinaryMetrics.ps1')
$expectedMachine = if ($Platform -eq 'x64') { '0x8664' } else { '0x014c' }
if ((Get-FbePeMetrics -Path $FbeExe).machine -ne $expectedMachine) { throw 'Image inserter runtime has the wrong editor platform.' }
$isolation = New-IsolatedFbeRuntime -FbeExe $FbeExe -Name 'ci-runtime'
$FbeExe = $isolation.Exe
$isolationPassed = $false
try {
$contract=Join-Path $PSScriptRoot 'test-fbe-image-document-inserter-contract.ps1'
& $contract -Platform $Platform
$test=Join-Path $PSScriptRoot 'test-fbe-image-import-generated-id-production.ps1'
& $test -FbeExe $FbeExe -TimeoutSeconds $TimeoutSeconds -Inline '0'
& $test -FbeExe $FbeExe -TimeoutSeconds $TimeoutSeconds -Inline '1'
Write-Host 'Image document inserter block/inline runtime passed.'

$isolationPassed = $true
} finally { Complete-IsolatedFbeRuntime -Isolation $isolation -Passed $isolationPassed }
