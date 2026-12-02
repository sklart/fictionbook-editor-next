#Requires -Version 7.0
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$FbeExe,
    [string]$BookPath,
    [string]$ArtifactDirectory
)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
$cases = [ordered]@{ fixture = (Join-Path $PSScriptRoot 'fixtures\search-typographic-spaces.fb2') }
if ($BookPath) { $cases.book = (Resolve-Path -LiteralPath $BookPath).Path }
$scenario = 'search-typographic-spaces'
$names = 'FBE_NEXT_TEST_MODE', 'FBE_NEXT_TEST_SCENARIO', 'FBE_NEXT_TEST_SEARCH_VILCZEK', 'FBE_NEXT_TEST_SEARCH_OPTION_RESTART'
$old = @{}
$failures = [System.Collections.Generic.List[string]]::new()
foreach ($name in $names) { $old[$name] = [Environment]::GetEnvironmentVariable($name) }
try {
    foreach ($case in $cases.Keys) {
        $isolation = New-IsolatedFbeRuntime -FbeExe $FbeExe -Name "search-spaces-$case"
        $passed = $false
        try {
            New-IsolatedFbeSettingsSeed -Isolation $isolation -StartupScriptsDirectory (Join-Path $isolation.Root 'empty-scripts') | Out-Null
            $inputBook = Join-Path $isolation.DataPath 'input.fb2'
            Copy-Item -LiteralPath $cases[$case] -Destination $inputBook
            $hash = (Get-FileHash -LiteralPath $inputBook -Algorithm SHA256).Hash
            $report = Join-Path $isolation.DataPath 'search-spaces.txt'
            $env:FBE_NEXT_TEST_MODE = '1'
            $env:FBE_NEXT_TEST_SCENARIO = $scenario
            $env:FBE_NEXT_TEST_SEARCH_VILCZEK = if ($case -eq 'book') { '1' } else { $null }
            $arguments = @('--portable', '-b', ('"' + $report + '"'), ('"' + $inputBook + '"'))
            $process = Start-Process -FilePath $isolation.Exe -WorkingDirectory $isolation.Runtime -ArgumentList $arguments -PassThru
            $code = Wait-IsolatedFbeProcess -Process $process -Isolation $isolation -Scenario $scenario -Report $report -TimeoutSeconds 100
            $result = Get-Content -Raw -LiteralPath $report
            if ($ArtifactDirectory) {
                $null = New-Item -ItemType Directory -Force $ArtifactDirectory
                Copy-Item -LiteralPath $report -Destination (Join-Path $ArtifactDirectory "$case.txt") -Force
            }
            if ($code -ne 0 -or $result -notmatch '(?m)^result=PASS\r?$') {
                throw "Search spaces ($case) failed: $result"
            }
            if ((Get-FileHash -LiteralPath $inputBook -Algorithm SHA256).Hash -ne $hash) { throw "Input file changed ($case)." }
            if ($case -eq 'fixture') {
                $env:FBE_NEXT_TEST_SEARCH_OPTION_RESTART = '1'
                try {
                    $process = Start-Process -FilePath $isolation.Exe -WorkingDirectory $isolation.Runtime -ArgumentList $arguments -PassThru
                    $code = Wait-IsolatedFbeProcess -Process $process -Isolation $isolation -Scenario "$scenario-restart" -Report $report -TimeoutSeconds 100
                    $restart = Get-Content -Raw -LiteralPath $report
                    if ($code -ne 0 -or $restart -notmatch '(?m)^search-option-restored-on-restart=1\r?$') { throw $restart }
                    if ($ArtifactDirectory) { Copy-Item -LiteralPath $report -Destination (Join-Path $ArtifactDirectory 'restart.txt') -Force }
                    Write-Output $restart
                } finally {
                    $env:FBE_NEXT_TEST_SEARCH_OPTION_RESTART = $null
                }
            }
            $passed = $true
            Write-Output $result
        } catch {
            $failures.Add($_.ToString())
        } finally {
            Complete-IsolatedFbeRuntime -Isolation $isolation -Passed $passed
        }
    }
} finally {
    foreach ($name in $names) { [Environment]::SetEnvironmentVariable($name,$old[$name]) }
}
if ($failures.Count) { throw ($failures -join "`n") }
