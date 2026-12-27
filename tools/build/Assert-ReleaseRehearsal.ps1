[CmdletBinding()]
param([string]$Version, [string]$EventName, [string]$RefType, [string]$Contour,
    [string]$DiagnosticMode)
$ErrorActionPreference = 'Stop'
if (!$Version) { return }
. (Join-Path $PSScriptRoot 'UpdateVersion.ps1')
if ($EventName -ne 'workflow_dispatch' -or $RefType -ne 'branch' -or $Contour -ne 'FULL' -or $DiagnosticMode -ne 'none') {
    throw 'Rehearsal requires a manual branch FULL run without partial diagnostics.'
}
$root = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$baseText = Get-Content (Join-Path $root 'src/version.h') -Raw
$baseVersion = [regex]::Match($baseText, 'FBE_VERSION_STRING\s+"(\d+\.\d+\.\d+)"').Groups[1].Value
if (!$baseVersion -or !(Test-FbeSemVer $Version) -or !(Test-FbePrereleaseVersion $Version) -or (Get-FbeBaseVersion $Version) -ne $baseVersion) {
    throw 'Rehearsal version must be a prerelease of the checked-in base version.'
}
