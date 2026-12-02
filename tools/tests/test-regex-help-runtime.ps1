[CmdletBinding()]
param(
    [string]$FbeExe = (Join-Path $PSScriptRoot '..\..\out\Release\FBE.exe'),
    [int]$TimeoutSeconds = 60,
    [switch]$ScriptingApi,
    [string]$Locale = 'en-US'
)
$ErrorActionPreference = 'Stop'
$FbeExe = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($FbeExe)
if(-not (Test-Path -LiteralPath $FbeExe)) { throw "FBE not found: $FbeExe" }
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
$isolation = New-IsolatedFbeRuntime -FbeExe $FbeExe -Name 'html-help' -AbandonedRuntimeSweepDone
$root = $isolation.Root
$passed = $false
try {
    New-IsolatedFbeSettingsSeed -Isolation $isolation -StartupScriptsDirectory (Join-Path $isolation.DataPath 'EmptyScripts') | Out-Null
    $fixture = Join-Path $PSScriptRoot 'fb2-validate-valid-smoke.fb2'
    $report = Join-Path $root 'report.txt'
    $oldMode,$oldScenario,$oldLocale = $env:FBE_NEXT_TEST_MODE,$env:FBE_NEXT_TEST_SCENARIO,$env:FBE_NEXT_UI_LOCALE
    try {
        $env:FBE_NEXT_TEST_MODE='1'
        $env:FBE_NEXT_TEST_SCENARIO=if($ScriptingApi) { 'scripting-api-help-runtime' } else { 'regex-help-launcher-runtime' }
        if($ScriptingApi) { $env:FBE_NEXT_UI_LOCALE=$Locale }
        $process = Start-Process -FilePath $isolation.Exe -WorkingDirectory $isolation.Runtime -ArgumentList '--portable','-b',("`"$report`""),("`"$fixture`"") -WindowStyle Hidden -PassThru
        if(-not $process.WaitForExit($TimeoutSeconds * 1000) -and -not $process.HasExited) {
            Stop-Process -Id $process.Id -Force -ErrorAction SilentlyContinue
            throw "HTML Help launcher runtime timed out after $TimeoutSeconds seconds."
        }
        if($process.ExitCode -ne 0) {
            $details = if(Test-Path -LiteralPath $report) { Get-Content -LiteralPath $report -Raw }
            throw "HTML Help launcher exit code $($process.ExitCode): $details"
        }
    } finally { $env:FBE_NEXT_TEST_MODE,$env:FBE_NEXT_TEST_SCENARIO,$env:FBE_NEXT_UI_LOCALE=$oldMode,$oldScenario,$oldLocale }
    $rows=@{}; Get-Content -LiteralPath $report | ForEach-Object { $pair=$_ -split '=',2; if($pair.Count -eq 2){$rows[$pair[0]]=$pair[1]} }
    $expected=if($ScriptingApi) { 'api_menu_command','api_fallback','api_missing','help_menu_order' }
        else { 'ru_design','ru_source','other_locale','fallback','unicode','missing','portable_layout','installed_layout' }
    foreach($key in $expected) { if($rows[$key] -ne '1') { throw "HTML Help launcher failed: $key=$($rows[$key]); report=$(Get-Content $report -Raw)" } }
    if($rows.result -ne 'pass') { throw "HTML Help launcher result: $(Get-Content $report -Raw)" }
    $passed = $true
    if($ScriptingApi) { Write-Host "Scripting API Help menu launcher passed ($Locale)." }
    else { Write-Host 'Regex Help HTML launcher runtime passed.' }
} finally { Complete-IsolatedFbeRuntime -Isolation $isolation -Passed $passed }
