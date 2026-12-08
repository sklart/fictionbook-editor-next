[CmdletBinding()]
param(
    [string]$FbeExe = (Join-Path $PSScriptRoot '../../out/Release/FBE.exe'),
    [switch]$Baseline
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
if (-not ('FbeHiddenWindowsDesktop' -as [type])) {
    Add-Type -Path (Join-Path $PSScriptRoot 'HiddenWindowsDesktop.cs')
}
foreach ($mode in 'portable', 'installed') {
    $fixture = New-IsolatedFbeRuntime -FbeExe $FbeExe -Name "profile-preview-$mode"
    $desktop = $null
    $passed = $false
    try {
        $settings = Join-Path $fixture.DataPath 'Settings'
        $scripts = if ($mode -eq 'portable') { Join-Path $fixture.DataPath 'Scripts' } else { Join-Path $settings 'Scripts' }
        $null = New-IsolatedFbeSettingsSeed -Isolation $fixture -StartupScriptsDirectory $scripts
        Copy-Item -Path (Join-Path $fixture.Root 'Scripts/*') -Destination $scripts -Recurse -Force
        Copy-Item -LiteralPath (Join-Path $fixture.Root 'ScriptCards') -Destination $settings -Recurse -Force
        $reference = '<Toolbars version="2"><Toolbar id="scripts-main" kind="scripts" name="Benchmark">'
        $paths = [Collections.Generic.List[string]]::new()
        $i = 0
        Get-ChildItem -LiteralPath $scripts -Filter '*.js' -File -Recurse | ForEach-Object {
            $name = $_.FullName.Substring($scripts.Length + 1).Replace('\', '/').ToLowerInvariant()
            $path = [Security.SecurityElement]::Escape($name)
            $reference += "<Script uid=""benchmark-$i"" path=""$path"" name=""Script $i"" />"
            $paths.Add("<Script uid=""benchmark-$i"" path=""$path"" fingerprint="""" name=""Script $i"" />")
            $i++
        }
        $reference += '</Toolbar></Toolbars>'
        Set-Content -LiteralPath (Join-Path $settings 'Toolbars.xml') -Value $reference -Encoding Unicode
        Set-Content -LiteralPath (Join-Path $settings 'ScriptRegistry.xml') -Value ('<Scripts version="1">' + ($paths -join [Environment]::NewLine) + '</Scripts>') -Encoding Unicode
        $report = Join-Path $fixture.Root 'profile-preview-performance.txt'
        $options = @{
            FBE_NEXT_TEST_MODE = '1'
            FBE_NEXT_TEST_SCENARIO = 'profile-preview-performance'
            FBE_NEXT_TEST_SETTINGS_DIRECTORY = $settings
        }
        $desktop = [FbeHiddenWindowsDesktop]::new()
        $child = $desktop.Start($fixture.Exe, $fixture.Root, [string[]]@("--$mode", '-b', $report), $options)
        $exit = Wait-IsolatedFbeProcess -Process $child -Isolation $fixture -Scenario "profile-preview-$mode" -Report $report -TimeoutSeconds 90
        $text = [string](Get-Content -LiteralPath $report -Raw)
        $times = [regex]::Matches($text, '(?m)^event_ms=(\d+)') | ForEach-Object { [int]$_.Groups[1].Value }
        if ($exit -or $text -notmatch 'result=PASS' -or $times.Count -lt 24) { throw "Preview probe failed ($mode). $text" }
        $max = ($times | Measure-Object -Maximum).Maximum
        $sorted = @($times | Sort-Object)
        $p95 = $sorted[[math]::Ceiling(0.95 * $sorted.Count) - 1]
        $counts = ([regex]::Matches($text, '(?m)^(scripts|cards)=(\d+)').Value -join ' ')
        $checks = (([regex]::Matches($text, '(?m)^(close_ms|latest_and_refresh|closed_active)=\d+') | ForEach-Object Value) -join ' ')
        Write-Output "$mode $counts events=$($times.Count) p95_ms=$p95 max_ms=$max $checks"
        if (!$Baseline -and $max -gt 100) { throw "Profile controls took $max ms ($mode)." }
        $passed = $true
    } finally {
        if ($desktop) { $desktop.Dispose() }
        Complete-IsolatedFbeRuntime -Isolation $fixture -Passed $passed
    }
}
