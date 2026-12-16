[CmdletBinding()]
param(
    [Parameter(Mandatory)][ValidateSet('clang-tidy','cppcheck','pvs-studio','osv','coverage','tracy')][string]$Tool,
    [ValidateSet('Win32','x64')][string]$Platform = 'Win32',
    [string[]]$Component,
    [string[]]$File,
    [string]$Baseline,
    [ValidateSet('Selected','Short','Full')][string]$Contour = 'Short',
    [string[]]$Id,
    [switch]$UseExistingBuild,
    [switch]$IncludeHiddenDesktopTests,
    [switch]$VerifyCanary,
    [string]$PvsExecutable,
    [string]$PvsLicenseFile
)
$ErrorActionPreference = 'Stop'
if ($Platform -eq 'x64' -and $Tool -in 'coverage','tracy') {
    throw "$Tool currently requires the Win32 diagnostic target."
}
$global:LASTEXITCODE = 0
switch ($Tool) {
    { $_ -in 'clang-tidy','cppcheck' } {
        & (Join-Path $PSScriptRoot 'run-static-analysis.ps1') -Tool $Tool -Platform $Platform -Component $Component -File $File `
            -Baseline $Baseline -UseExistingBuild:$UseExistingBuild
    }
    'pvs-studio' {
        if ($Baseline) { throw 'PVS-Studio uses its own reports and does not use a Clang-Tidy or Cppcheck baseline.' }
        & (Join-Path $PSScriptRoot 'run-pvs-studio.ps1') -Platform $Platform -Component $Component -File $File `
            -Executable $PvsExecutable -LicenseFile $PvsLicenseFile -UseExistingBuild:$UseExistingBuild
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
