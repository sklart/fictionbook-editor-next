[CmdletBinding()]
param(
    [string]$FbeExe = (Join-Path $PSScriptRoot '..\..\out\Release\FBE.exe'),
    [ValidateSet('drop-normalization-runtime','source-regex-diagnostics-runtime','drop-files-runtime','drop-native-manual','undo-atomic-failures')]
    [string[]]$Scenarios = @('drop-normalization-runtime','source-regex-diagnostics-runtime','drop-files-runtime'),
    [int]$TimeoutSeconds = 60,
    [switch]$KeepArtifacts
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
$isolation = New-IsolatedFbeRuntime -FbeExe $FbeExe -Name 'legacy-todo'
$passed = $false
$desktop = $null
try {
    if (@($Scenarios | Where-Object { $_ -ne 'drop-native-manual' }).Count) {
        if (-not ('FbeHiddenWindowsDesktop' -as [type])) {
            Add-Type -Path (Join-Path $PSScriptRoot 'HiddenWindowsDesktop.cs')
        }
        $desktop = [FbeHiddenWindowsDesktop]::new()
    }
    $startupScripts = if ($Scenarios.Count -eq 1 -and $Scenarios[0] -eq 'source-regex-diagnostics-runtime') {
        Join-Path $isolation.Root 'empty-scripts'
    }
    $null = New-IsolatedFbeSettingsSeed -Isolation $isolation -StartupScriptsDirectory $startupScripts
    foreach ($scenario in $Scenarios) {
        $fixture = Join-Path $isolation.Root ('книга-' + $scenario + '.fb2')
        $report = Join-Path $isolation.Root ($scenario + '.tsv')
        $xml = '<?xml version="1.0" encoding="utf-8"?><FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0" xmlns:l="http://www.w3.org/1999/xlink"><description><title-info><genre>prose</genre><author><first-name>T</first-name><last-name>T</last-name></author><book-title>Legacy TODO</book-title><lang>en</lang></title-info><document-info><id>legacy-todo-test</id><version>1.0</version></document-info></description><body><section><p>Anchor text</p></section></body></FictionBook>'
        [IO.File]::WriteAllText($fixture, $xml, [Text.UTF8Encoding]::new($false))
        Copy-Item -LiteralPath $fixture -Destination ($fixture + '.other.fb2')
        $png = [Convert]::FromBase64String('iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVQIHWP4z8DwHwAF/gL+MZ7M0QAAAABJRU5ErkJggg==')
        foreach ($suffix in '.first.png','.second.png','.third.png','.single.png','.failed.png') { [IO.File]::WriteAllBytes($fixture + $suffix, $png) }
        [IO.File]::WriteAllText($fixture + '.bad.png', 'invalid image')
        [IO.File]::WriteAllText($fixture + '.unsupported.txt', 'unsupported')
        $oldMode, $oldScenario = $env:FBE_NEXT_TEST_MODE, $env:FBE_NEXT_TEST_SCENARIO
        try {
            $env:FBE_NEXT_TEST_MODE = '1'; $env:FBE_NEXT_TEST_SCENARIO = $scenario
            if ($scenario -eq 'drop-native-manual') {
                $process = Start-Process -FilePath $isolation.Exe -WorkingDirectory $isolation.Runtime -ArgumentList @('--portable','-b',$report,$fixture) -WindowStyle Normal -PassThru
            } else {
                $process = $desktop.Start($isolation.Exe, $isolation.Runtime,
                    [string[]]@('--portable', '-b', $report, $fixture), @{})
            }
            $exitCode = Wait-IsolatedFbeProcess -Process $process -Isolation $isolation -Scenario $scenario -Report $report -TimeoutSeconds $TimeoutSeconds
        } finally { $env:FBE_NEXT_TEST_MODE, $env:FBE_NEXT_TEST_SCENARIO = $oldMode, $oldScenario }
        $text = if(Test-Path -LiteralPath $report) { Get-Content -Raw -LiteralPath $report } else { '<missing report>' }
        if($exitCode -ne 0 -or $text -match '(?im)(?:=fail\b|\tfail\b)' -or $text -notmatch '(?im)(?:=pass\b|\tpass\b)') { throw "$scenario failed: exit=$exitCode`n$text" }
        if ($scenario -eq 'drop-normalization-runtime') {
            $expected = @('ole-parent-contract','local','cross-section','external','cancel','unchanged',
                'detached-source','normalization-two-owner-failure','normalization-atl-after-open','normalization-atl-after-source')
            $rows = @([regex]::Matches($text, '(?m)^([a-z][a-z-]+)\t(pass|fail)\r?$'))
            $ids = @($rows | ForEach-Object { $_.Groups[1].Value })
            if ($ids.Count -ne $expected.Count -or @(Compare-Object $expected $ids -CaseSensitive).Count -or
                @($rows | Where-Object { $_.Groups[2].Value -cne 'pass' }).Count) {
                throw "Incomplete or unsuccessful controlled drop matrix: $text"
            }
        }
        Write-Host "PASS $scenario`n$text"
    }
    $passed = $true
} finally {
    try { Complete-IsolatedFbeRuntime -Isolation $isolation -Passed $passed -KeepArtifacts:$KeepArtifacts }
    finally { if ($desktop) { $desktop.Dispose() } }
}
