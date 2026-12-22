[CmdletBinding()]
param(
    [string]$FbeExe = (Join-Path $PSScriptRoot '../../out/Release/FBE.exe'),
    [string]$Report = (Join-Path $PSScriptRoot '../../build/xml-search-engine-2.0/native.txt'),
    [ValidateSet('portable','installed')][string]$Mode = 'portable',
    [ValidateSet('light','dark','custom')][string]$Theme = 'light',
    [ValidateRange(1,600)][int]$TimeoutSeconds = 90,
    [switch]$Capture
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
. (Join-Path $PSScriptRoot 'RuntimeReportChecks.ps1')
. (Join-Path $PSScriptRoot '../build/PeBinaryMetrics.ps1')
if (-not ('FbeHiddenWindowsDesktop' -as [type])) {
    Add-Type -Path (Join-Path $PSScriptRoot 'HiddenWindowsDesktop.cs')
}
$path = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Report)
$null = New-Item -ItemType Directory -Force (Split-Path -Parent $path)
$fixture = (Resolve-Path (Join-Path $PSScriptRoot 'fixtures/search-typographic-spaces.fb2')).Path
$iso = New-IsolatedFbeRuntime -FbeExe $FbeExe -Name xml-search-engine-2
$passed = $false
$desktop = $null
$identity = [ordered]@{runId=[guid]::NewGuid().ToString('N'); sourceSha=$env:GITHUB_SHA; machine=$null; executableSha256=$null; fixtureSha256=$null; mode=$Mode; theme=$Theme; startedUtc=[DateTime]::UtcNow.ToString('o'); exitCode=$null; status='RUNNING'; ids=@()}
try {
    $identity.machine=(Get-FbePeMetrics -Path $iso.Exe).machine
    $identity.executableSha256=(Get-FileHash -LiteralPath $iso.Exe).Hash
    $identity.fixtureSha256=(Get-FileHash -LiteralPath $fixture).Hash
    if ($identity.executableSha256 -ine (Get-FileHash -LiteralPath $FbeExe).Hash) { throw 'Isolated XML Search binary mismatch.' }
    $seed = New-IsolatedFbeSettingsSeed -Isolation $iso -StartupScriptsDirectory (Join-Path $iso.Root 'empty-scripts')
    $settings = Split-Path -Parent $seed
    $profile = [IO.File]::ReadAllText($seed)
    $themeId = if ($Theme -eq 'dark') { 2 } else { 1 }
    $profile = $profile.Replace('<InterfaceTheme>0</InterfaceTheme>', "<InterfaceTheme>$themeId</InterfaceTheme>")
    if ($Theme -eq 'custom') {
        $themes = Join-Path $settings 'InterfaceThemes'
        $null = New-Item -ItemType Directory -Force $themes
        $palette = '{"schemaVersion":1,"id":"xml-search-test","name":"XML search test","base":"sepia"}'
        [IO.File]::WriteAllText((Join-Path $themes 'xml-search-test.json'), $palette, [Text.UTF8Encoding]::new($false))
        $profile = $profile.Replace('</Settings>', '<InterfacePalette>custom:xml-search-test</InterfacePalette></Settings>')
    }
    [IO.File]::WriteAllText($seed, $profile, [Text.UTF8Encoding]::new($false))
    $desktop = [FbeHiddenWindowsDesktop]::new()
    $inputDesktop = [FbeHiddenWindowsDesktop]::InputDesktopName()
    $scenario = 'xml-search-engine-2'
    $reportPath = Join-Path $iso.Root 'native-checks.txt'
    $envMap = @{ FBE_NEXT_TEST_MODE = '1'; FBE_NEXT_TEST_SCENARIO = $scenario }
    if ($Capture) { $envMap.FBE_NEXT_FOLLOWUP_CAPTURE_DIR = Split-Path -Parent $path }
    if ($Mode -eq 'installed') { $envMap.FBE_NEXT_TEST_SETTINGS_DIRECTORY = $settings }
    $process = $desktop.Start($iso.Exe, $iso.Runtime, [string[]]@("--$Mode", '-b', $reportPath, $fixture), $envMap)
    $exitCode = Wait-IsolatedFbeProcess -Process $process -Isolation $iso -Scenario $scenario -Report $reportPath -TimeoutSeconds $TimeoutSeconds
    $identity.exitCode=$exitCode
    if ([FbeHiddenWindowsDesktop]::InputDesktopName() -ne $inputDesktop) { throw 'Input desktop changed.' }
    if (!(Test-Path -LiteralPath $reportPath)) { throw "Missing scenario report (exit $exitCode)." }
    Copy-Item -LiteralPath $reportPath -Destination $path -Force
    $checks = @(Get-Content -LiteralPath $reportPath)
    $identity.reportSha256=(Get-FileHash -LiteralPath $reportPath).Hash
    $identity.ids=@($checks | ForEach-Object { ($_ -split '=',2)[0] })
    Assert-FbeRuntimeCheckLines -Suite xmlSearchNative -Lines $checks -PassingValue '1' -ExitCode $exitCode
    if ((Get-FileHash -LiteralPath $fixture).Hash -ine $identity.fixtureSha256) { throw 'XML Search fixture changed.' }
    $passed = $true
    Write-Host "XML Search runtime: $($checks.Count) checks passed ($Mode, $Theme)."
} finally {
    $identity.status=if($passed){'PASS'}else{'FAIL'}; $identity.finishedUtc=[DateTime]::UtcNow.ToString('o')
    $identity | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath "$path.json" -Encoding utf8
    if ($desktop) { $desktop.Dispose() }
    Complete-IsolatedFbeRuntime -Isolation $iso -Passed $passed
}
