[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$FbeExe,
    [int]$TimeoutSeconds = 75
)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
$repo = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
foreach($name in 'Merge', 'Split') {
    $path = Join-Path $repo "src\fbe\res\Fb2$name.ico"
    $data = [IO.File]::ReadAllBytes($path)
    if([BitConverter]::ToUInt16($data, 2) -ne 1) { throw "Invalid icon resource: $path" }
    $sizeCount = [BitConverter]::ToUInt16($data, 4)
    $sizes = @(for($i = 0; $i -lt $sizeCount; ++$i) {
        $entry = 6 + $i * 16
        if($data[$entry] -ne $data[$entry + 1] -or [BitConverter]::ToUInt16($data, $entry + 6) -ne 32) {
            throw "Expected a square, 32-bit frame in $path"
        }
        if($data[$entry] -eq 0) { 256 } else { $data[$entry] }
    })
    foreach($size in 16, 20, 24, 32, 40, 48, 64, 256) {
        if($size -notin $sizes) { throw "Missing ${size}px frame in $path" }
    }
}

$isolation = New-IsolatedFbeRuntime -FbeExe $FbeExe -Name 'fb2-file-icons'
$passed = $false
$previousMode = $env:FBE_NEXT_TEST_MODE
$previousScenario = $env:FBE_NEXT_TEST_SCENARIO
try {
    $null = New-IsolatedFbeSettingsSeed -Isolation $isolation
    $fixture = Join-Path $isolation.Root 'icons.fb2'
    $xml = '<FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0"><description><title-info><genre>prose</genre><author><nickname>Test</nickname></author><book-title>Icons</book-title><lang>en</lang></title-info><document-info><author><nickname>Test</nickname></author><date>2026-11-28</date><id>icons-test</id><version>1.0</version></document-info></description><body><section><p>Icons</p></section></body></FictionBook>'
    [IO.File]::WriteAllText($fixture, $xml, [Text.UTF8Encoding]::new($false))
    $env:FBE_NEXT_TEST_MODE = '1'
    foreach($scenario in 'fb2-file-icons-runtime', 'fb2-file-icons-restored') {
        $env:FBE_NEXT_TEST_SCENARIO = $scenario
        $report = Join-Path $isolation.Root "$scenario.txt"
        $process = Start-Process -FilePath $isolation.Exe -WorkingDirectory $isolation.Root -ArgumentList @('--portable', '-b', $report, $fixture) -WindowStyle Hidden -PassThru
        $code = Wait-IsolatedFbeProcess -Process $process -Isolation $isolation -Scenario $scenario -Report $report -TimeoutSeconds $TimeoutSeconds
        $text = Get-Content -LiteralPath $report -Raw
        if($code -ne 0 -or $text -notmatch '(?m)^result=PASS\r?$') { throw "$scenario failed: $text" }
        Write-Output $text
    }
    $passed = $true
} finally {
    $env:FBE_NEXT_TEST_MODE = $previousMode
    $env:FBE_NEXT_TEST_SCENARIO = $previousScenario
    Complete-IsolatedFbeRuntime -Isolation $isolation -Passed $passed
}
