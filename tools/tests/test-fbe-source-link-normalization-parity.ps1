<# Compares the actual edited Source-to-Body link normalization paths. #>
[CmdletBinding()]
param([Parameter(Mandatory)][string]$FbeExe)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
$exe = (Resolve-Path -LiteralPath $FbeExe).Path
$variables = @('FBE_NEXT_TEST_MODE', 'FBE_NEXT_TRACE', 'FBE_NEXT_TEST_SCENARIO', 'FBE_NEXT_TEST_SOURCE_LINK_CASE',
    'FBE_NEXT_TEST_SOURCE_LINK_NORMALIZATION', 'FBE_NEXT_TEST_SOURCE_NORMALIZATION', 'FBE_NEXT_TEST_NORMALIZATION_SCOPES',
    'FBE_NEXT_TEST_RECOVERY_NORMALIZATION', 'FBE_NEXT_UNDO_FAILURE', 'FBE_NEXT_FAULT_INJECT')
$previous = @{}
foreach ($name in $variables) { $previous[$name] = [Environment]::GetEnvironmentVariable($name) }
$reference = @{}
try {
    foreach ($case in 'legacy','optimized','fault','link-fault') {
        $run = New-IsolatedFbeRuntime -FbeExe $exe -Name "source-link-normalization-$case"
        $passed=$false
        try {
            $fixture = Join-Path $run.Root 'source-link-normalization.fb2'
            $report = Join-Path $run.Root 'source-link-normalization.txt'
            @'
<?xml version="1.0" encoding="utf-8"?>
<FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0" xmlns:l="http://www.w3.org/1999/xlink">
  <description>
    <title-info><genre>prose</genre><author><nickname>Runtime</nickname></author><book-title>Source links</book-title><annotation><p>Annotation</p></annotation><lang>en</lang></title-info>
    <document-info><author><nickname>Runtime</nickname></author><date>2026-01-01</date><id>source-link-parity</id><version>1.0</version><history><p>History</p></history></document-info>
  </description>
  <body><section><title><p>Heading</p></title><p id="link-probe">SOURCE_LINK_BEFORE <a l:href="#note" type="note">internal</a> <a l:href="https://example.test/a#external">external</a></p><empty-line/><p><!-- retained --> Text <strong>bold</strong></p><table><tr><th>Heading</th><td>Cell</td></tr></table></section></body>
  <body name="notes"><section id="note"><p>Note</p></section></body>
</FictionBook>
'@ | Set-Content -LiteralPath $fixture -Encoding utf8
            foreach ($name in $variables) { Remove-Item -LiteralPath ('Env:' + $name) -ErrorAction SilentlyContinue }
            $env:FBE_NEXT_TEST_MODE = '1'
            $env:FBE_NEXT_TRACE = '1'
            $env:FBE_NEXT_TEST_SCENARIO = 'source-link-normalization-parity'
            $env:FBE_NEXT_TEST_SOURCE_LINK_CASE = $case
            $null = New-IsolatedFbeSettingsSeed -Isolation $run -StartupScriptsDirectory (Join-Path $run.Root 'empty-scripts')
            $arguments = @('--portable', '-b', ('"{0}"' -f $report), ('"{0}"' -f $fixture))
            $process = Start-Process $run.Exe -ArgumentList $arguments -WorkingDirectory $run.Runtime -WindowStyle Hidden -PassThru
            $exit = Wait-IsolatedFbeProcess -Process $process -Isolation $run -Scenario 'source-link-normalization-parity' -Report $report -TimeoutSeconds 90
            $result = if (Test-Path -LiteralPath $report) { (Get-Content -LiteralPath $report -Raw).Trim() } else { '' }
            $trace = @(Get-ChildItem -LiteralPath (Join-Path $run.DataPath 'Diagnostics') -Filter 'fbe-trace-*.log' -File | ForEach-Object { Get-Content -LiteralPath $_.FullName })
            $inProbe = $false
            $paths = @(foreach ($line in $trace) {
                if ($line -match 'code=N157;') { $inProbe = $true; continue }
                if ($line -match 'code=N158;') { $inProbe = $false; continue }
                if ($inProbe -and $line -match 'code=(N110|N114|N115|N116|N117|N118|N119|N138|N156);') { $Matches[1] }
            })
            $checks = $result | ConvertFrom-StringData
            $proof = @($trace | Select-String 'code=T3(4[1-9]|[56][0-9]|7[0-2]);' | ForEach-Object { [regex]::Match($_.Line, 'code=(T3(?:4[1-9]|[56][0-9]|7[0-2]));').Groups[1].Value })
            $expected = switch ($case) {
                'optimized' { 'N156,N118,N117,N138' }
                'fault' { 'N110,N118,N114,N115,N116,N117,N138,N119' }
                'link-fault' { 'N156,N118,N117,N138,N119' }
                default { 'N110,N118,N114,N115,N116,N117,N138' }
            }
            $faultCase = $case -in 'fault','link-fault'
            if ($exit -ne 0 -or ($paths -join ',') -ne $expected -or
                ($faultCase -and $checks.fault -ne '1') -or
                (!$faultCase -and @('applied','undo','redo').Where({$checks[$_] -ne '1'}).Count -ne 0)) {
                throw "Source link normalization $case failed, exit=$exit; $result; paths=$($paths -join ','); proof=$($proof -join ',')"
            }
            if ($case -eq 'legacy') {
                foreach ($suffix in '.xml','.html') { $reference[$suffix] = Get-Content -LiteralPath ($report+$suffix) -Raw }
            } elseif ($case -eq 'optimized') {
                foreach ($suffix in '.xml','.html') {
                    if ((Get-Content -LiteralPath ($report+$suffix) -Raw) -cne $reference[$suffix]) {
                        $reference[$suffix] | Set-Content -LiteralPath ($report+'.legacy'+$suffix) -NoNewline
                        throw "Source link normalization parity differs in emitted $suffix"
                    }
                }
            }
            Write-Host "Source link normalization $case passed."
            $passed = $true
        } finally { Complete-IsolatedFbeRuntime -Isolation $run -Passed $passed }
    }
} finally {
    foreach ($name in $variables) {
        if ($null -eq $previous[$name]) { Remove-Item -LiteralPath ('Env:' + $name) -ErrorAction SilentlyContinue }
        else { [Environment]::SetEnvironmentVariable($name, $previous[$name]) }
    }
}
