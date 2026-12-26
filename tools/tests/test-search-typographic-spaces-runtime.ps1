#Requires -Version 7.0
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$FbeExe,
    [string]$BookPath,
    [string]$ArtifactDirectory,
    [switch]$CheckViewport,
    [switch]$DialogLifetimeOnly,
    [switch]$SourceZeroLengthOnly
)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
$fixturePath = Join-Path $PSScriptRoot 'fixtures\search-typographic-spaces.fb2'
$cases = [ordered]@{}
if (-not $SourceZeroLengthOnly) { $cases.'dialog-lifetime' = $fixturePath }
if ($SourceZeroLengthOnly) { $cases.'source-zero-length' = $fixturePath }
if (-not ($DialogLifetimeOnly -or $SourceZeroLengthOnly)) {
    if ($CheckViewport) { $cases.viewport = $fixturePath }
    $cases.fixture = $fixturePath
    $cases.'semantic-default' = $fixturePath
    $cases.'semantic-square' = $fixturePath
    if ($BookPath) { $cases.book = (Resolve-Path -LiteralPath $BookPath).Path }
}
$scenario = 'search-typographic-spaces'
$names = 'FBE_NEXT_TEST_MODE', 'FBE_NEXT_TEST_SCENARIO', 'FBE_NEXT_TEST_SEARCH_DIALOG_LIFETIME', 'FBE_NEXT_TEST_SOURCE_ZERO_LENGTH', 'FBE_NEXT_TEST_SEARCH_VILCZEK', 'FBE_NEXT_TEST_SEARCH_OPTION_RESTART', 'FBE_NEXT_TEST_SEARCH_SAVE_FILE', 'FBE_NEXT_TEST_NBSP_VIEWPORT'
$old = @{}
$failures = [System.Collections.Generic.List[string]]::new()
foreach ($name in $names) { $old[$name] = [Environment]::GetEnvironmentVariable($name) }
try {
    foreach ($case in $cases.Keys) {
        $isolation = New-IsolatedFbeRuntime -FbeExe $FbeExe -Name "search-spaces-$case"
        $passed = $false
        try {
            $settings = New-IsolatedFbeSettingsSeed -Isolation $isolation -StartupScriptsDirectory (Join-Path $isolation.Root 'empty-scripts')
            if ($case -eq 'semantic-square') {
                $seed = [IO.File]::ReadAllText($settings).Replace('</Settings>', '<NBSPChar>&#x25A1;</NBSPChar></Settings>')
                [IO.File]::WriteAllText($settings, $seed)
            }
            $inputBook = Join-Path $isolation.DataPath 'input.fb2'
            if ($case -eq 'viewport') {
                $fixture = [IO.File]::ReadAllText($cases.fixture)
                $long = '<p id="long">' + ('Long&#160;line with ordinary text. ' * 160) + '</p>'
                $fixture = $fixture.Replace('<section id="second">', '<section id="second">' + $long + '<p id="bottom">Z&#160;end</p>')
                $fixture = $fixture.Replace('<p>Pair x</p>', '<p id="top">A&#160;start</p><p>Pair x</p>')
                [IO.File]::WriteAllText($inputBook, $fixture)
            } else {
                Copy-Item -LiteralPath $cases[$case] -Destination $inputBook
            }
            $hash = (Get-FileHash -LiteralPath $inputBook -Algorithm SHA256).Hash
            $report = Join-Path $isolation.DataPath 'search-spaces.txt'
            $env:FBE_NEXT_TEST_MODE = '1'
            $env:FBE_NEXT_TEST_SCENARIO = $scenario
            $env:FBE_NEXT_TEST_SEARCH_DIALOG_LIFETIME = if ($case -eq 'dialog-lifetime') { '1' } else { $null }
            $env:FBE_NEXT_TEST_SOURCE_ZERO_LENGTH = if ($case -eq 'source-zero-length') { '1' } else { $null }
            $env:FBE_NEXT_TEST_SEARCH_VILCZEK = if ($case -eq 'book') { '1' } else { $null }
            $env:FBE_NEXT_TEST_SEARCH_OPTION_RESTART = $null
            $env:FBE_NEXT_TEST_NBSP_VIEWPORT = if ($case -eq 'viewport') { '1' } else { $null }
            $saved = if ($case -like 'semantic-*') { Join-Path $isolation.DataPath 'roundtrip.fb2' }
            $env:FBE_NEXT_TEST_SEARCH_SAVE_FILE = $saved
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
            if ($saved) {
                $marker = if ($case -eq 'semantic-square') { '25A1' } else { '00A0' }
                if ($result -notmatch "(?m)^semantic-marker=$marker\r?$") { throw "Wrong NBSP mode in $case." }
                & (Join-Path $PSScriptRoot 'Compare-Fb2Semantic.ps1') -Expected $inputBook -Actual $saved
            }
            if ($case -eq 'fixture') {
                if (Test-Path -LiteralPath $settings -PathType Leaf) {
                    Copy-Item -LiteralPath $settings -Destination (Join-Path $isolation.DataPath 'settings-before-restart.xml')
                }
                $restartReport = Join-Path $isolation.DataPath 'search-spaces-restart.txt'
                $restartArguments = @('--portable', '-b', ('"' + $restartReport + '"'), ('"' + $inputBook + '"'))
                $env:FBE_NEXT_TEST_SEARCH_OPTION_RESTART = '1'
                try {
                    $process = Start-Process -FilePath $isolation.Exe -WorkingDirectory $isolation.Runtime -ArgumentList $restartArguments -PassThru
                    $code = Wait-IsolatedFbeProcess -Process $process -Isolation $isolation -Scenario "$scenario-restart" -Report $restartReport -TimeoutSeconds 100
                    $restart = Get-Content -Raw -LiteralPath $restartReport
                    if ($ArtifactDirectory) { Copy-Item -LiteralPath $restartReport -Destination (Join-Path $ArtifactDirectory 'restart.txt') -Force }
                    if ($code -ne 0 -or $restart -notmatch '(?m)^search-option-restored-on-restart=1\r?$') { throw $restart }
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
    # The Env provider restores an absent variable as absent. PowerShell's
    # .NET string binding can turn null into an empty but present test flag.
    foreach ($name in $names) { Set-Item -LiteralPath "Env:$name" -Value $old[$name] }
}
if ($failures.Count) { throw ($failures -join "`n") }
