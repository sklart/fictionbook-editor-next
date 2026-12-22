[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$FbeExe,
    [Parameter(Mandatory)][string]$EvidenceDirectory,
    [ValidateSet('Win32','x64')][string]$Platform = 'Win32'
)

$ErrorActionPreference = 'Stop'
$shellDropTest = Join-Path $PSScriptRoot 'test-fbe-shell-import-drop-runtime.ps1'
& $shellDropTest -FbeExe $FbeExe -EvidenceDirectory $EvidenceDirectory -Platform $Platform

$compatibility = @{
    FbeExe = $FbeExe
    Platform = $Platform
    DriverPlatform = if ($Platform -eq 'x64' -or ![Environment]::Is64BitOperatingSystem) { 'Win32' } else { 'x64' }
    EvidenceDirectory = Join-Path $EvidenceDirectory 'compatibility'
    Mode = 'portable'
    Case = @('fb2-body', 'archive-body')
}
& $shellDropTest @compatibility
$legacy = @{
    FbeExe = $FbeExe
    Scenarios = @('drop-files-runtime', 'drop-normalization-runtime')
}
& (Join-Path $PSScriptRoot 'test-fbe-legacy-todo-runtime.ps1') @legacy 6>&1 |
    Tee-Object -FilePath (Join-Path $compatibility.EvidenceDirectory 'runtime.log')
