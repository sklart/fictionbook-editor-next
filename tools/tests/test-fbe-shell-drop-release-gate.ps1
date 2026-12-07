[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$FbeExe,
    [Parameter(Mandatory)][string]$EvidenceDirectory
)

$ErrorActionPreference = 'Stop'
$shellDropTest = Join-Path $PSScriptRoot 'test-fbe-shell-import-drop-runtime.ps1'
& $shellDropTest -FbeExe $FbeExe -EvidenceDirectory $EvidenceDirectory

$compatibility = @{
    FbeExe = $FbeExe
    EvidenceDirectory = Join-Path $EvidenceDirectory 'compatibility'
    DriverExe = Join-Path $EvidenceDirectory 'ImportDropOleDriver.exe'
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
