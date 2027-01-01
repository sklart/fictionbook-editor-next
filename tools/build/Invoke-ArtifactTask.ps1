[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$ScriptPath,
    [hashtable]$Arguments = @{},
    [ValidateSet('Build','SanitizerBuild','Package','Test','Scratch')][string]$Kind = 'Scratch'
)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'ArtifactTasks.ps1')
$path = (Resolve-Path -LiteralPath $ScriptPath).Path
Invoke-FbeArtifactEntry -Path $path -Arguments $Arguments -Kind $Kind -ExclusiveBuild:($Kind -in 'Build','SanitizerBuild','Package')
exit $LASTEXITCODE
