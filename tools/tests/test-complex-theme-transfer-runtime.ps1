[CmdletBinding()]
param([string]$FbeExe = (Join-Path $PSScriptRoot '../../out/Release/FBE.exe'))

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
$names = @('FBE_NEXT_TEST_MODE', 'FBE_NEXT_TEST_SCENARIO', 'FBE_NEXT_TEST_SETTINGS_DIRECTORY',
    'FBE_NEXT_TEST_THEME_TRANSFER_SOURCE', 'FBE_NEXT_TEST_THEME_TRANSFER_DESTINATION')
$saved = @{}
foreach($name in $names) { $saved[$name] = [Environment]::GetEnvironmentVariable($name, 'Process') }

$source = (Resolve-Path (Join-Path $PSScriptRoot '../../docs/examples/complex-themes/paper-and-ink.fbestyle')).Path
$profiles = [Collections.Generic.List[object]]::new()
$complete = $false
try {
    $env:FBE_NEXT_TEST_MODE = '1'
    $env:FBE_NEXT_TEST_SCENARIO = 'complex-theme-transfer'
    $expectedHash = $null
    foreach($mode in @('portable', 'installed', 'portable')) {
        $profile = New-IsolatedFbeRuntime -FbeExe $FbeExe -Name "theme-transfer-$mode"
        $profiles.Add($profile)
        $null = New-IsolatedFbeSettingsSeed -Isolation $profile -StartupScriptsDirectory (Join-Path $profile.Root 'empty-scripts')
        $settings = Join-Path $profile.DataPath 'Settings'
        $env:FBE_NEXT_TEST_SETTINGS_DIRECTORY = if($mode -eq 'installed') { $settings } else { $null }
        $reportRoot = if($mode -eq 'installed') { $settings } else { $profile.DataPath }
        $report = Join-Path $reportRoot 'Diagnostics/portable-state-report.txt'
        foreach($phase in @('import', 'restart')) {
            $export = Join-Path $profile.Root "$phase.fbestyle"
            $env:FBE_NEXT_TEST_THEME_TRANSFER_SOURCE = if($phase -eq 'import') { $source } else { $null }
            $env:FBE_NEXT_TEST_THEME_TRANSFER_DESTINATION = $export
            Remove-Item -LiteralPath $report -Force -ErrorAction SilentlyContinue
            $process = Start-Process $profile.Exe -ArgumentList "--$mode" -WorkingDirectory $profile.Root -WindowStyle Hidden -PassThru
            $code = Wait-IsolatedFbeProcess -Process $process -Isolation $profile -Scenario $env:FBE_NEXT_TEST_SCENARIO -Report $report -TimeoutSeconds 90
            $result = if(Test-Path -LiteralPath $report) { Get-Content -LiteralPath $report -Raw } else { '<missing report>' }
            if($code -ne 0 -or $result -notmatch "(?m)^theme-mode=$mode\r?$" -or $result -notmatch '(?m)^result=pass\r?$') {
                throw "Complex theme $phase failed ($mode): $result"
            }
            $hash = (Get-FileHash -LiteralPath $export -Algorithm SHA256).Hash
            if(!$expectedHash) { $expectedHash = $hash }
            if($hash -cne $expectedHash) { throw "Complex theme JSON changed after $phase ($mode)." }
        }
        $source = $export
        Write-Host "Complex theme transfer, active appearance and restart: PASS ($mode)."
    }
    Write-Host "Portable -> Installed -> clean Portable: PASS ($expectedHash)."
    $complete = $true
} finally {
    foreach($name in $names) { [Environment]::SetEnvironmentVariable($name, $saved[$name], 'Process') }
    foreach($profile in $profiles) { Complete-IsolatedFbeRuntime -Isolation $profile -Passed $complete }
}
