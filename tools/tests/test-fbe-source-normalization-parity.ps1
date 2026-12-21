<# Proves canonical Source normalization parity and the legacy fallback. #>
[CmdletBinding()]
param([Parameter(Mandatory)][string]$FbeExe)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
$run = New-IsolatedFbeRuntime -FbeExe (Resolve-Path -LiteralPath $FbeExe).Path -Name 'source-normalization-parity'
$passed = $false
$variables = @('FBE_NEXT_TEST_MODE', 'FBE_NEXT_TEST_SCENARIO', 'FBE_NEXT_TRACE',
    'FBE_NEXT_TEST_SOURCE_NORMALIZATION', 'FBE_NEXT_TEST_RECOVERY_NORMALIZATION', 'FBE_NEXT_UNDO_FAILURE',
    'FBE_NEXT_FAULT_INJECT', 'FBE_NEXT_TEST_NORMALIZATION_SCOPES')
$previous = @{}
foreach ($name in $variables) { $previous[$name] = [Environment]::GetEnvironmentVariable($name) }
try {
    $fixture = Join-Path $run.Root 'normalization-parity.fb2'
    $report = Join-Path $run.Root 'normalization-parity.txt'
    @'
<?xml version="1.0" encoding="utf-8"?>
<FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0" xmlns:l="http://www.w3.org/1999/xlink">
  <description>
    <title-info><genre>prose</genre><author><nickname>Runtime</nickname></author><book-title>Source parity</book-title><annotation><p>Annotation</p></annotation><lang>en</lang></title-info>
    <document-info><author><nickname>Runtime</nickname></author><date>1</date><id>source-parity</id><version>1.0</version><history><p>History</p></history></document-info>
  </description>
  <body><section><title><p>Heading</p></title><p id="probe-paragraph">Before <strong>bold <emphasis>nested</emphasis></strong><!-- retained --> after <a l:href="#note" type="note">1</a>.</p><empty-line/><p>Image <image l:href="#image"/></p><table><tr><th>Heading</th><td>Cell <strong>bold</strong></td></tr></table></section></body>
  <body name="notes"><section id="note"><p id="probe-undo">Note before</p></section></body>
  <binary id="image" content-type="image/png">iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mP8/x8AAwMCAO+aL5sAAAAASUVORK5CYII=</binary>
</FictionBook>
'@ | Set-Content -LiteralPath $fixture -Encoding utf8
    foreach ($name in $variables) { Remove-Item -LiteralPath ('Env:' + $name) -ErrorAction SilentlyContinue }
    $env:FBE_NEXT_TEST_MODE = '1'
    $env:FBE_NEXT_TEST_SCENARIO = 'source-normalization-parity'
    $env:FBE_NEXT_TRACE = '1'
    $null = New-IsolatedFbeSettingsSeed -Isolation $run -StartupScriptsDirectory (Join-Path $run.Root 'empty-scripts')
    $arguments = @('--portable', '-b', ('"{0}"' -f $report), ('"{0}"' -f $fixture))
    $process = Start-Process $run.Exe -ArgumentList $arguments -WorkingDirectory $run.Runtime -WindowStyle Hidden -PassThru
    $exit = Wait-IsolatedFbeProcess -Process $process -Isolation $run -Scenario 'source-normalization-parity' -Report $report -TimeoutSeconds 90
    $result = if (Test-Path -LiteralPath $report) { (Get-Content -LiteralPath $report -Raw).Trim() } else { '' }
    $trace = @(Get-ChildItem -LiteralPath (Join-Path $run.DataPath 'Diagnostics') -Filter 'fbe-trace-*.log' -File | ForEach-Object { Get-Content -LiteralPath $_.FullName })
    $probeStarted = $false
    $paths = @(foreach ($line in $trace) {
        if ($line -match 'code=N154;') { $probeStarted = $true; continue }
        if ($probeStarted -and $line -match 'code=(N150|N110);') { $Matches[1] }
    })
    $details = @($trace | Select-String 'code=(T33[1-8]|N15[2-4]);' | ForEach-Object { [regex]::Match($_.Line, 'code=(T33[1-8]|N15[2-4]);').Groups[1].Value })
    $checks = $result | ConvertFrom-StringData
    # The canonical probe must actually take the optimized branch. Forced
    # legacy, B conversion, adjacent STRONG merge and injected failure all
    # take the established orphan-normalization route.
    if ($exit -ne 0 -or !$probeStarted -or @('parity','history','fallback','merge','fault').Where({$checks[$_] -ne '1'}).Count -ne 0 -or
        ($paths -join ',') -ne 'N150,N110,N110,N110,N110,N110') {
        throw "Source normalization parity failed with exit code $exit. $result; paths=$($paths -join ','); proof=$($details -join ',')"
    }
    Write-Host 'Source normalization proof/legacy parity, Undo/Redo and failure fallback passed.'
    $passed = $true
} finally {
    foreach ($name in $variables) {
        if ($null -eq $previous[$name]) { Remove-Item -LiteralPath ('Env:' + $name) -ErrorAction SilentlyContinue }
        else { [Environment]::SetEnvironmentVariable($name, $previous[$name]) }
    }
    Complete-IsolatedFbeRuntime -Isolation $run -Passed $passed
}
