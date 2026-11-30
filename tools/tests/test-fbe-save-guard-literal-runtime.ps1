[CmdletBinding()]
param([Parameter(Mandatory)][string]$FbeExe, [int]$TimeoutSeconds = 90)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
$iso = New-IsolatedFbeRuntime -FbeExe $FbeExe -Name 'save-guard-literal'
$names = @('FBE_NEXT_TEST_MODE','FBE_NEXT_TEST_SCENARIO','FBE_NEXT_SCRIPT_API_ROOT')
$old = @{}; foreach ($name in $names) { $old[$name] = [Environment]::GetEnvironmentVariable($name) }
$passed = $false
try {
    $null = New-IsolatedFbeSettingsSeed -Isolation $iso -StartupScriptsDirectory (Join-Path $iso.Root 'ProbeScripts')
    $fixture = Join-Path $iso.Root 'input.fb2'; $report = Join-Path $iso.Root 'report.txt'
    $xml = '<?xml version="1.0" encoding="utf-8"?><FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0"><description><title-info><genre>prose</genre><author><nickname>Tester</nickname></author><book-title>Before</book-title><lang>en</lang></title-info><document-info><author><nickname>Tester</nickname></author><date value="2026-01-01">2026-01-01</date><id>guard-test</id><version>1.0</version></document-info></description><body><section><p>Before</p></section></body><binary id="probe.bin" content-type="application/octet-stream">AQIDBA==</binary></FictionBook>'
    [IO.File]::WriteAllText($fixture, $xml, [Text.UTF8Encoding]::new($false))
    $script = @'
var originalLinkBinaries=GetBinaries, recoveryLinkHookRan=false;
function Run(){var ps=document.getElementById("fbw_body").getElementsByTagName("P"),p=null;for(var i=0;i<ps.length;i++){if(ps[i].innerText==="Before"){p=ps[i];break;}}if(!p)throw new Error("body paragraph missing");var url=String(document.URL).replace(/\\/g,"/").replace(/^file:\/\/([^/])/i,"file:///$1");p.innerText='href="'+url+'#target"';window.GetBinaries=function(doc){var result=originalLinkBinaries(doc);if(!recoveryLinkHookRan && String(doc.xml).indexOf('href="file:')>=0){p.innerText='href="#target"';recoveryLinkHookRan=true;}return result;};}
function RecoveryHookResult(){return recoveryLinkHookRan?"PASS":"FAIL";}
'@
    [IO.File]::WriteAllText((Join-Path $iso.Root 'reentrant-link-save.js'), $script, [Text.UTF8Encoding]::new($false))
    $env:FBE_NEXT_TEST_MODE='1'; $env:FBE_NEXT_TEST_SCENARIO='recovery-reentrant-link-save'; $env:FBE_NEXT_SCRIPT_API_ROOT=$iso.Root
    $process=Start-Process -FilePath $iso.Exe -WorkingDirectory $iso.Runtime -ArgumentList @('--portable','-b',$report,$fixture) -WindowStyle Hidden -PassThru
    $code=Wait-IsolatedFbeProcess -Process $process -Isolation $iso -Scenario 'save-guard-literal' -Report $report -TimeoutSeconds $TimeoutSeconds
    $state=if(Test-Path -LiteralPath $report){Get-Content -LiteralPath $report -Raw}else{'<missing>'}; Write-Host $state
    if ($code -ne 0 -or $state -notmatch 'saved=1 hook-ran=1 dirty-after=1 dirty-after-reconcile=1 recovery-written=1') { throw "Literal text edit was hidden: exit=$code; $state" }
    $saved=New-Object -ComObject Msxml2.DOMDocument.6.0; $saved.async=$false; $saved.resolveExternals=$false
    if (-not $saved.load($fixture)) { throw 'Saved file is invalid.' }
    $p=$saved.selectSingleNode('//*[local-name()="body"]//*[local-name()="p"]'); if (-not $p -or $p.text -notmatch '^href="file:.+#target"$') { throw "Saved text mismatch: $($p.text)" }
    $folder=Join-Path $iso.DataPath 'Recovery'; $files=@(if(Test-Path -LiteralPath $folder){Get-ChildItem -LiteralPath $folder -File -Recurse})
    if ($files.Count -ne 1 -or -not $saved.load($files[0].FullName)) { throw 'Recovery missing or invalid.' }
    $p=$saved.selectSingleNode('//*[local-name()="body"]//*[local-name()="p"]'); if (-not $p -or $p.text -ne 'href="#target"') { throw 'Recovery lost the literal text edit.' }
    $passed=$true; Write-Host 'Literal text edit remains dirty and reaches recovery.'
} finally {
    foreach($name in $names){[Environment]::SetEnvironmentVariable($name,$old[$name])}
    Complete-IsolatedFbeRuntime -Isolation $iso -Passed $passed
}
