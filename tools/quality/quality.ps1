[CmdletBinding()]
param(
    [Parameter(Mandatory)][ValidateSet('clang-tidy','cppcheck','osv','coverage','tracy')][string]$Tool,
    [string[]]$Component,
    [string[]]$File,
    [string]$Baseline,
    [ValidateSet('Selected','Short','Full')][string]$Contour = 'Short',
    [string[]]$Id,
    [switch]$UseExistingBuild,
    [switch]$IncludeHiddenDesktopTests,
    [switch]$VerifyCanary
)
$ErrorActionPreference = 'Stop'
$global:LASTEXITCODE = 0
switch ($Tool) {
    { $_ -in 'clang-tidy','cppcheck' } {
        & (Join-Path $PSScriptRoot 'run-static-analysis.ps1') -Tool $Tool -Component $Component -File $File `
            -Baseline $Baseline -UseExistingBuild:$UseExistingBuild
    }
    'osv' {
        & (Join-Path $PSScriptRoot 'check-security.ps1') -VerifyCanary:$VerifyCanary
    }
    'coverage' {
        & (Join-Path $PSScriptRoot 'run-coverage.ps1') -Contour $Contour -Id $Id -Baseline $Baseline `
            -UseExistingBuild:$UseExistingBuild -IncludeHiddenDesktopTests:$IncludeHiddenDesktopTests
    }
    'tracy' {
        & (Join-Path $PSScriptRoot 'run-tracy.ps1') -UseExistingBuild:$UseExistingBuild
    }
}
exit $LASTEXITCODE
