<# Measure total time of a disposable process executing repeated no-op scripts. #>
[CmdletBinding()]
param([Parameter(Mandatory)][string]$FbeExe, [ValidateRange(0,50)][int]$BinaryMiB=20, [ValidateRange(1,50)][int]$Runs=12, [ValidateRange(1,10)][int]$Samples=3, [ValidateRange(30,600)][int]$TimeoutSeconds=180, [Parameter(Mandatory)][string]$OutputPath)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
$names=@('FBE_NEXT_TEST_MODE','FBE_NEXT_TEST_SCENARIO','FBE_NEXT_SCRIPT_API_ROOT','FBE_NEXT_TEST_SETTINGS_DIRECTORY')
$old=@{};foreach($name in $names){$old[$name]=[Environment]::GetEnvironmentVariable($name,'Process')}
$results=[Collections.Generic.List[object]]::new()
try {
    $payload=[Convert]::ToBase64String([byte[]]::new($BinaryMiB * 1024 * 1024))
    $xml='<?xml version="1.0" encoding="utf-8"?><FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0"><description><title-info><genre>prose</genre><author><nickname>Tester</nickname></author><book-title>Performance</book-title><lang>en</lang></title-info><document-info><author><nickname>Tester</nickname></author><date value="2026-01-01">2026-01-01</date><id>script-perf</id><version>1.0</version></document-info></description><body><section><p>Body</p></section></body><binary id="payload" content-type="application/octet-stream">'+$payload+'</binary></FictionBook>'
    for($sample=1;$sample -le $Samples;$sample++) {
        $iso=New-IsolatedFbeRuntime -FbeExe $FbeExe -Name 'script-noop-performance'; $passed=$false
        try {
            $null=New-IsolatedFbeSettingsSeed $iso -StartupScriptsDirectory (Join-Path $iso.Root 'ProbeScripts')
            $fixture=Join-Path $iso.Root 'fixture.fb2'; [IO.File]::WriteAllText($fixture,$xml,[Text.UTF8Encoding]::new($false))
            [IO.File]::WriteAllText((Join-Path $iso.Root 'noop.js'),'function Run(){} function CompatResult(){return "PASS";}',[Text.UTF8Encoding]::new($false))
            $suite='<suite>'+('<step name="noop" script="noop.js"/>'*$Runs)+'</suite>'
            [IO.File]::WriteAllText((Join-Path $iso.Root 'suite.xml'),$suite,[Text.UTF8Encoding]::new($false))
            $env:FBE_NEXT_TEST_MODE='1';$env:FBE_NEXT_TEST_SCENARIO='binary-scripting-compatibility';$env:FBE_NEXT_SCRIPT_API_ROOT=$iso.Root;$env:FBE_NEXT_TEST_SETTINGS_DIRECTORY=Join-Path $iso.DataPath 'Settings'
            $report=Join-Path $iso.Root 'report.txt';$watch=[Diagnostics.Stopwatch]::StartNew()
            $process=Start-Process $iso.Exe -WorkingDirectory $iso.Root -ArgumentList @('--portable','-b',$report,$fixture) -WindowStyle Hidden -PassThru
            $code=Wait-IsolatedFbeProcess -Process $process -Isolation $iso -Scenario 'script-noop-performance' -Report $report -TimeoutSeconds $TimeoutSeconds
            $watch.Stop();$text=if(Test-Path -LiteralPath $report){Get-Content -LiteralPath $report -Raw}else{'missing report'}
            if($code -ne 0 -or $text -notmatch 'result=PASS' -or $text -notmatch ("completed="+$Runs+'\b')){throw "Performance scenario failed: $text"}
            $results.Add([pscustomobject]@{sample=$sample;elapsedMs=$watch.ElapsedMilliseconds;fixtureSha256=(Get-FileHash -LiteralPath $fixture -Algorithm SHA256).Hash;exeSha256=(Get-FileHash -LiteralPath $iso.Exe -Algorithm SHA256).Hash;mainJsSha256=(Get-FileHash -LiteralPath (Join-Path $iso.Root 'main.js') -Algorithm SHA256).Hash})
            $passed=$true;Write-Host "sample=$sample elapsed-ms=$($watch.ElapsedMilliseconds)"
        } finally {Complete-IsolatedFbeRuntime -Isolation $iso -Passed $passed}
    }
    [pscustomobject]@{binaryMiB=$BinaryMiB;scriptRuns=$Runs;scope='total process elapsed, including startup and document load';samples=$results} | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath $OutputPath -Encoding utf8
} finally {foreach($name in $names){[Environment]::SetEnvironmentVariable($name,$old[$name],'Process')}}
