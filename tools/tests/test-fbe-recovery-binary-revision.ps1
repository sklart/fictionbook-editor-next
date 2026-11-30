<# Recovery must capture a direct legacy binary edit without writing on a no-op. #>
[CmdletBinding()]
param([Parameter(Mandatory)][string]$FbeExe, [int]$TimeoutSeconds = 90, [switch]$KeepArtifacts, [switch]$Reverted, [switch]$InitiallyClean, [switch]$SaveLifecycle, [switch]$Large, [switch]$Redo, [switch]$PasteSavepoint, [switch]$Metadata, [switch]$ScriptMetadata, [switch]$ReentrantRecovery, [switch]$MissingBaseline, [switch]$ReentrantSave, [switch]$ScriptingSave, [switch]$ArchiveSave, [switch]$ReentrantTextSave, [switch]$ReentrantDescriptionSave, [switch]$ReentrantLinkSave)
$ErrorActionPreference = 'Stop'
if ($SaveLifecycle -and ($InitiallyClean -or $Reverted)) { throw 'SaveLifecycle is a separate scenario.' }
if ($Large -and ($SaveLifecycle -or $InitiallyClean -or $Reverted)) { throw 'Large is a separate scenario.' }
if ($Redo -and ($SaveLifecycle -or $InitiallyClean -or $Reverted -or $Large)) { throw 'Redo is a separate scenario.' }
if ($PasteSavepoint -and ($Redo -or $SaveLifecycle -or $InitiallyClean -or $Reverted -or $Large)) { throw 'PasteSavepoint is a separate scenario.' }
if ($Metadata -and ($PasteSavepoint -or $Redo -or $SaveLifecycle -or $InitiallyClean -or $Reverted -or $Large)) { throw 'Metadata is a separate scenario.' }
if ($ScriptMetadata -and ($Metadata -or $PasteSavepoint -or $Redo -or $SaveLifecycle -or $InitiallyClean -or $Reverted -or $Large)) { throw 'ScriptMetadata is a separate scenario.' }
if ($ReentrantRecovery -and ($ScriptMetadata -or $Metadata -or $PasteSavepoint -or $Redo -or $SaveLifecycle -or $InitiallyClean -or $Reverted -or $Large)) { throw 'ReentrantRecovery is a separate scenario.' }
if ($MissingBaseline -and ($ReentrantRecovery -or $ScriptMetadata -or $Metadata -or $PasteSavepoint -or $Redo -or $SaveLifecycle -or $InitiallyClean -or $Reverted -or $Large)) { throw 'MissingBaseline is a separate scenario.' }
if ($ReentrantSave -and ($MissingBaseline -or $ReentrantRecovery -or $ScriptMetadata -or $Metadata -or $PasteSavepoint -or $Redo -or $SaveLifecycle -or $InitiallyClean -or $Reverted -or $Large)) { throw 'ReentrantSave is a separate scenario.' }
if ($ScriptingSave -and ($ReentrantSave -or $MissingBaseline -or $ReentrantRecovery -or $ScriptMetadata -or $Metadata -or $PasteSavepoint -or $Redo -or $SaveLifecycle -or $InitiallyClean -or $Reverted -or $Large)) { throw 'ScriptingSave is a separate scenario.' }
if ($ArchiveSave -and ($ScriptingSave -or $ReentrantSave -or $MissingBaseline -or $ReentrantRecovery -or $ScriptMetadata -or $Metadata -or $PasteSavepoint -or $Redo -or $SaveLifecycle -or $InitiallyClean -or $Reverted -or $Large)) { throw 'ArchiveSave is a separate scenario.' }
if ($ReentrantTextSave -and ($ArchiveSave -or $ScriptingSave -or $ReentrantSave -or $MissingBaseline -or $ReentrantRecovery -or $ScriptMetadata -or $Metadata -or $PasteSavepoint -or $Redo -or $SaveLifecycle -or $InitiallyClean -or $Reverted -or $Large)) { throw 'ReentrantTextSave is a separate scenario.' }
if ($ReentrantDescriptionSave -and ($ReentrantTextSave -or $ArchiveSave -or $ScriptingSave -or $ReentrantSave -or $MissingBaseline -or $ReentrantRecovery -or $ScriptMetadata -or $Metadata -or $PasteSavepoint -or $Redo -or $SaveLifecycle -or $InitiallyClean -or $Reverted -or $Large)) { throw 'ReentrantDescriptionSave is a separate scenario.' }
if ($ReentrantLinkSave -and ($ReentrantDescriptionSave -or $ReentrantTextSave -or $ArchiveSave -or $ScriptingSave -or $ReentrantSave -or $MissingBaseline -or $ReentrantRecovery -or $ScriptMetadata -or $Metadata -or $PasteSavepoint -or $Redo -or $SaveLifecycle -or $InitiallyClean -or $Reverted -or $Large)) { throw 'ReentrantLinkSave is a separate scenario.' }
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
$iso = New-IsolatedFbeRuntime -FbeExe $FbeExe -Name 'recovery-binary-revision'
$names = @('FBE_NEXT_TEST_MODE','FBE_NEXT_TEST_SCENARIO','FBE_NEXT_SCRIPT_API_ROOT')
$old = @{}; foreach ($name in $names) { $old[$name] = [Environment]::GetEnvironmentVariable($name) }
$passed = $false
try {
    $null = New-IsolatedFbeSettingsSeed -Isolation $iso -StartupScriptsDirectory (Join-Path $iso.Root 'ProbeScripts')
    $fixture = Join-Path $iso.Root 'input.fb2'; $report = Join-Path $iso.Root 'report.txt'
    $xml = '<?xml version="1.0" encoding="utf-8"?><FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0"><description><title-info><genre>prose</genre><author><first-name>T</first-name><last-name>T</last-name></author><book-title>Before</book-title><lang>en</lang></title-info><document-info><author><nickname>FBE</nickname></author><program-used>test</program-used><date value="2026-01-01">1</date><id>recovery-binary-test</id><version>1.0</version></document-info></description><body><section><p>Before</p></section></body><binary id="probe.bin" content-type="application/octet-stream">AQIDBA==</binary></FictionBook>'
    if ($Large) { $xml = $xml.Replace('AQIDBA==', [Convert]::ToBase64String([byte[]]::new(20 * 1024 * 1024))) }
    if ($ReentrantLinkSave) {
        $xml = $xml.Replace('<FictionBook xmlns=', '<FictionBook xmlns:l="http://www.w3.org/1999/xlink" xmlns=')
        $xml = $xml.Replace('<section><p>Before</p></section>', '<section id="target"><p><a l:href="#target">Before</a></p></section><section id="target2"><p>Other</p></section>')
    }
    [IO.File]::WriteAllText($fixture, $xml, [Text.UTF8Encoding]::new($false))
    $inputPath = $fixture
    if ($ArchiveSave) {
        Add-Type -AssemblyName System.IO.Compression.FileSystem
        $inputPath = Join-Path $iso.Root 'input.zip'
        $archive = [IO.Compression.ZipFile]::Open($inputPath, [IO.Compression.ZipArchiveMode]::Create)
        try { $null = [IO.Compression.ZipFileExtensions]::CreateEntryFromFile($archive, $fixture, 'book.fb2') } finally { $archive.Dispose() }
    }
    [IO.File]::WriteAllText((Join-Path $iso.Root 'first.js'), 'function Run(){document.getElementById("fbw_body").getElementsByTagName("P")[0].innerText="Edited";}', [Text.UTF8Encoding]::new($false))
    $binary = @'
function Run(){var n=new ActiveXObject("Msxml2.DOMDocument.6.0");n.loadXML("<data/>");n.documentElement.dataType="bin.base64";n.documentElement.text="CQgHBg==";var all=document.all.binobj.getElementsByTagName("DIV");for(var i=0;i<all.length;i++){if(all[i].all.id.value=="probe.bin"){all[i].base64data=n.documentElement.nodeTypedValue;return;}}throw new Error("binary missing");}
function CompatResult(){var all=document.all.binobj.getElementsByTagName("DIV");for(var i=0;i<all.length;i++){if(all[i].all.id.value=="probe.bin"){var n=new ActiveXObject("Msxml2.DOMDocument.6.0");n.loadXML("<data/>");n.documentElement.dataType="bin.base64";n.documentElement.nodeTypedValue=all[i].base64data;return String(n.documentElement.text).replace(/\s/g,"")==="CQgHBg=="?"PASS":"FAIL";}}return "FAIL";}
'@
    [IO.File]::WriteAllText((Join-Path $iso.Root 'binary.js'), $binary, [Text.UTF8Encoding]::new($false))
    [IO.File]::WriteAllText((Join-Path $iso.Root 'revert.js'), $binary.Replace('CQgHBg==','AQIDBA=='), [Text.UTF8Encoding]::new($false))
    [IO.File]::WriteAllText((Join-Path $iso.Root 'noop.js'), 'function Run(){}', [Text.UTF8Encoding]::new($false))
    $metadataScript = @'
var metadataResult="not run";
function metadataTrace(s){try{var e=window.external,p=@@TRACE@@,old=e.FileExists(p)?e.ReadTextFile(p):"";e.WriteTextFile(p,old+s+"\n");}catch(ignore){}}
metadataTrace("loaded");
function Run(){try{var e=window.external;metadataTrace("run");if(!e.SaveCurrentDocument())throw new Error("save");metadataTrace("saved");if(e.IsDocumentModified())throw new Error("not clean after save");var all=document.all.binobj.getElementsByTagName("DIV");for(var i=0;i<all.length;i++){if(all[i].all.id.value=="probe.bin"){all[i].all.id.value="changed.bin";metadataResult=e.IsDocumentModified()?"PASS":"not dirty inside script";metadataTrace(metadataResult);return;}}throw new Error("binary missing");}catch(error){metadataResult=String(error.message||error);metadataTrace("error="+metadataResult);}}
function MetadataResult(){return metadataResult;}
'@
    $metadataScript = $metadataScript.Replace('@@TRACE@@', ((Join-Path $iso.Root 'metadata-trace.txt') | ConvertTo-Json -Compress))
    [IO.File]::WriteAllText((Join-Path $iso.Root 'metadata.js'), $metadataScript, [Text.UTF8Encoding]::new($false))
    $reentrantScript = @'
var originalRecoveryBinaries=GetBinaries, recoveryHookRan=false;
function Run(){window.GetBinaries=function(doc){var result=originalRecoveryBinaries(doc);if(!recoveryHookRan){var n=new ActiveXObject("Msxml2.DOMDocument.6.0");n.loadXML("<data/>");n.documentElement.dataType="bin.base64";n.documentElement.text="CQgHBg==";var all=document.all.binobj.getElementsByTagName("DIV");for(var i=0;i<all.length;i++){if(all[i].all.id.value=="probe.bin"){all[i].base64data=n.documentElement.nodeTypedValue;recoveryHookRan=true;break;}}}return result;};}
function RecoveryHookResult(){return recoveryHookRan?"PASS":"FAIL";}
function SaveWithRecoveryHook(){try{return window.external.SaveCurrentDocument()?"PASS":"FAIL";}catch(error){return String(error.message||error);}}
'@
    [IO.File]::WriteAllText((Join-Path $iso.Root 'reentrant-recovery.js'), $reentrantScript, [Text.UTF8Encoding]::new($false))
    $reentrantText = @'
var originalTextBinaries=GetBinaries, recoveryTextHookRan=false;
function Run(){window.GetBinaries=function(doc){var result=originalTextBinaries(doc);if(!recoveryTextHookRan){document.getElementById("fbw_body").getElementsByTagName("P")[0].innerText="AFTER_SAVE_TEXT";recoveryTextHookRan=true;}return result;};}
function RecoveryHookResult(){return recoveryTextHookRan?"PASS":"FAIL";}
'@
    [IO.File]::WriteAllText((Join-Path $iso.Root 'reentrant-text-save.js'), $reentrantText, [Text.UTF8Encoding]::new($false))
    $reentrantDescription = @'
var originalDescriptionBinaries=GetBinaries, recoveryDescriptionHookRan=false;
function Run(){window.GetBinaries=function(doc){var result=originalDescriptionBinaries(doc);if(!recoveryDescriptionHookRan){document.getElementById("tiTitle").value="AFTER_SAVE_TITLE";recoveryDescriptionHookRan=true;}return result;};}
function RecoveryHookResult(){return recoveryDescriptionHookRan?"PASS":"FAIL";}
'@
    [IO.File]::WriteAllText((Join-Path $iso.Root 'reentrant-description-save.js'), $reentrantDescription, [Text.UTF8Encoding]::new($false))
    $reentrantLink = @'
var originalLinkBinaries=GetBinaries, recoveryLinkHookRan=false;
function Run(){window.GetBinaries=function(doc){var result=originalLinkBinaries(doc);if(!recoveryLinkHookRan){document.getElementById("fbw_body").getElementsByTagName("A")[0].href="#target2";recoveryLinkHookRan=true;}return result;};}
function RecoveryHookResult(){return recoveryLinkHookRan?"PASS":"FAIL";}
'@
    [IO.File]::WriteAllText((Join-Path $iso.Root 'reentrant-link-save.js'), $reentrantLink, [Text.UTF8Encoding]::new($false))
    [IO.File]::WriteAllBytes((Join-Path $iso.Root 'replacement.bin'), [byte[]]@(5,6,7,8))
    $env:FBE_NEXT_TEST_MODE = '1'; $env:FBE_NEXT_TEST_SCENARIO = if ($ReentrantLinkSave) { 'recovery-reentrant-link-save' } elseif ($ReentrantDescriptionSave) { 'recovery-reentrant-description-save' } elseif ($ReentrantTextSave) { 'recovery-reentrant-text-save' } elseif ($ArchiveSave) { 'recovery-binary-reentrant-archive-save' } elseif ($ScriptingSave) { 'recovery-binary-reentrant-script-save' } elseif ($ReentrantSave) { 'recovery-binary-reentrant-save' } elseif ($MissingBaseline) { 'recovery-binary-missing-baseline' } elseif ($ReentrantRecovery) { 'recovery-binary-reentrant-write' } elseif ($ScriptMetadata) { 'recovery-binary-script-metadata' } elseif ($Metadata) { 'recovery-binary-metadata' } elseif ($PasteSavepoint) { 'recovery-binary-paste-savepoint' } elseif ($Redo) { 'recovery-binary-redo' } elseif ($Large) { 'recovery-binary-large' } elseif ($SaveLifecycle) { 'recovery-binary-save-lifecycle' } elseif ($InitiallyClean -and $Reverted) { 'recovery-binary-clean-reverted' } elseif ($InitiallyClean) { 'recovery-binary-initially-clean' } elseif ($Reverted) { 'recovery-binary-reverted' } else { 'recovery-binary-revision' }; $env:FBE_NEXT_SCRIPT_API_ROOT = $iso.Root
    $process = Start-Process -FilePath $iso.Exe -WorkingDirectory $iso.Runtime -ArgumentList @('--portable','-b',$report,$inputPath) -WindowStyle Hidden -PassThru
    $exitCode = Wait-IsolatedFbeProcess -Process $process -Isolation $iso -Scenario 'recovery-binary-revision' -Report $report -TimeoutSeconds $TimeoutSeconds
    $state = if (Test-Path -LiteralPath $report) { Get-Content -LiteralPath $report -Raw } else { '<missing>' }
    if ($ReentrantLinkSave) {
        if ($exitCode -ne 0 -or $state -notmatch 'saved=1 hook-ran=1 dirty-after=1 dirty-after-reconcile=1 recovery-written=1') { throw "Reentrant link save regression: exit=$exitCode; $state" }
        $saved = New-Object -ComObject Msxml2.DOMDocument.6.0; $saved.async = $false; $saved.resolveExternals = $false
        if (-not $saved.load($fixture)) { throw 'Saved link fixture is not XML.' }
        $link = $saved.selectSingleNode('//*[local-name()="body"]//*[local-name()="a"]')
        if (-not $link -or $link.getAttribute('l:href') -ne '#target') { throw 'First saved file changed the original link.' }
        $folder = Join-Path $iso.DataPath 'Recovery'; $files = @(if (Test-Path -LiteralPath $folder) { Get-ChildItem -LiteralPath $folder -File -Recurse })
        if ($files.Count -ne 1 -or -not $saved.load($files[0].FullName)) { throw 'Recovery after link edit is missing or invalid.' }
        $link = $saved.selectSingleNode('//*[local-name()="body"]//*[local-name()="a"]')
        if (-not $link -or $link.getAttribute('l:href') -ne '#target2') { throw 'Recovery lost the changed link.' }
        $passed = $true; Write-Host 'Reentrant link edit remains dirty and reaches recovery.'; return
    }
    if ($ReentrantDescriptionSave) {
        if ($exitCode -ne 0 -or $state -notmatch 'saved=1 hook-ran=1 title-changed=1 dirty-after=1 dirty-after-reconcile=1 recovery-written=1 copies-made=1 clean-after-revert=1 dirty-after-second-edit=1 clean-after-second-save=1') { throw "Reentrant Description save regression: exit=$exitCode; $state" }
        $saved = New-Object -ComObject Msxml2.DOMDocument.6.0; $saved.async = $false; $saved.resolveExternals = $false
        if (-not $saved.load((Join-Path $iso.Root 'first-save.fb2')) -or $saved.xml -match 'AFTER_SAVE_TITLE') { throw 'First save does not contain the pre-callback title.' }
        if (-not $saved.load((Join-Path $iso.Root 'after-save-recovery.fb2')) -or $saved.xml -notmatch 'AFTER_SAVE_TITLE') { throw 'Recovery lost the later title.' }
        if (-not $saved.load($fixture) -or $saved.xml -notmatch 'AFTER_SAVE_TITLE') { throw 'Second save lost the later title.' }
        $passed = $true; Write-Host 'Reentrant Description edit remains dirty and reaches recovery.'; return
    }
    if ($ReentrantTextSave) {
        if ($exitCode -ne 0 -or $state -notmatch 'saved=1 hook-ran=1 text-changed=1 dirty-after=1 dirty-after-reconcile=1 recovery-written=1 copies-made=1 clean-after-revert=1 dirty-after-second-edit=1 clean-after-second-save=1') { throw "Reentrant text save regression: exit=$exitCode; $state" }
        $saved = New-Object -ComObject Msxml2.DOMDocument.6.0; $saved.async = $false; $saved.resolveExternals = $false
        if (-not $saved.load((Join-Path $iso.Root 'first-save.fb2')) -or $saved.xml -match 'AFTER_SAVE_TEXT') { throw 'First saved file does not contain the pre-callback text.' }
        if (-not $saved.load((Join-Path $iso.Root 'after-save-recovery.fb2')) -or $saved.xml -notmatch 'AFTER_SAVE_TEXT') { throw 'Recovery lost the later text.' }
        if (-not $saved.load($fixture) -or $saved.xml -notmatch 'AFTER_SAVE_TEXT') { throw 'Second saved file lost the later text.' }
        $passed = $true; Write-Host 'Reentrant text edit remains dirty and reaches recovery.'; return
    }
    if ($ReentrantSave -or $ScriptingSave -or $ArchiveSave) {
        if ($exitCode -ne 0 -or $state -notmatch 'saved=1 hook-ran=1 bytes-changed=1 dirty-after=1 dirty-after-reconcile=1 recovery-written=1 no-extra=1 copies-made=1 clean-after-revert=1 dirty-after-second-edit=1 clean-after-second-save=1') { throw "Reentrant save regression: exit=$exitCode; $state" }
        $saved = New-Object -ComObject Msxml2.DOMDocument.6.0; $saved.async = $false; $saved.resolveExternals = $false
        if ($ArchiveSave) {
            $first = [IO.Compression.ZipFile]::OpenRead((Join-Path $iso.Root 'first-save.zip'))
            try { $entry = $first.GetEntry('book.fb2'); if (-not $entry) { throw 'First ZIP lost book.fb2.' }; $reader = [IO.StreamReader]::new($entry.Open()); try { $firstXml = $reader.ReadToEnd() } finally { $reader.Dispose() } } finally { $first.Dispose() }
            if (-not $saved.loadXML($firstXml)) { throw 'First ZIP entry is not XML.' }
        } elseif (-not $saved.load((Join-Path $iso.Root 'first-save.fb2'))) { throw 'First saved file is not XML.' }
        $node = $saved.selectSingleNode('//*[local-name()="binary" and @id="probe.bin"]')
        if (-not $node -or ($node.text -replace '\s','') -ne 'AQIDBA==') { throw 'Saved file does not contain the bytes serialized before the callback.' }
        if (-not $saved.load((Join-Path $iso.Root 'after-save-recovery.fb2'))) { throw 'Recovery after reentrant save is missing or invalid.' }
        $node = $saved.selectSingleNode('//*[local-name()="binary" and @id="probe.bin"]')
        if (-not $node -or ($node.text -replace '\s','') -ne 'CQgHBg==') { throw 'Recovery after reentrant save lost the newer bytes.' }
        if ($ArchiveSave) {
            $last = [IO.Compression.ZipFile]::OpenRead($inputPath)
            try { $entry = $last.GetEntry('book.fb2'); if (-not $entry) { throw 'Second ZIP lost book.fb2.' }; $reader = [IO.StreamReader]::new($entry.Open()); try { $lastXml = $reader.ReadToEnd() } finally { $reader.Dispose() } } finally { $last.Dispose() }
            if (-not $saved.loadXML($lastXml)) { throw 'Second ZIP entry is not XML.' }
        } elseif (-not $saved.load($fixture)) { throw 'Second saved file is not XML.' }
        $node = $saved.selectSingleNode('//*[local-name()="binary" and @id="probe.bin"]')
        if (-not $node -or ($node.text -replace '\s','') -ne 'CQgHBg==') { throw 'Second saved file lost the newer bytes.' }
        $passed = $true; Write-Host "Reentrant binary edit remains dirty after Save (archive=$ArchiveSave, scripting=$ScriptingSave)."; return
    }
    if ($MissingBaseline) {
        $folder = Join-Path $iso.DataPath 'Recovery'; $files = @(if (Test-Path -LiteralPath $folder) { Get-ChildItem -LiteralPath $folder -File -Recurse })
        if ($exitCode -ne 0 -or $state -notmatch 'clean-before=1 first-written=1 no-extra=1' -or $files.Count -ne 1) { throw "Missing recovery baseline regression: exit=$exitCode; files=$($files.Count); $state" }
        $saved = New-Object -ComObject Msxml2.DOMDocument.6.0; $saved.async = $false; $saved.resolveExternals = $false
        if (-not $saved.load($files[0].FullName)) { throw 'Recovery snapshot is not XML.' }
        $node = $saved.selectSingleNode('//*[local-name()="binary" and @id="probe.bin"]')
        if (-not $node -or ($node.text -replace '\s','') -ne 'AQIDBA==') { throw 'Conservative recovery lost the binary bytes.' }
        $passed = $true; Write-Host 'Missing baseline triggered one conservative recovery.'; return
    }
    if ($ReentrantRecovery) {
        $folder = Join-Path $iso.DataPath 'Recovery'; $files = @(if (Test-Path -LiteralPath $folder) { Get-ChildItem -LiteralPath $folder -File -Recurse })
        if ($exitCode -ne 0 -or $state -notmatch 'first-written=1 hook-ran=1 first-copied=1 second-written=1 no-extra=1' -or $files.Count -ne 1) { throw "Reentrant recovery regression: exit=$exitCode; files=$($files.Count); $state" }
        $saved = New-Object -ComObject Msxml2.DOMDocument.6.0; $saved.async = $false; $saved.resolveExternals = $false
        if (-not $saved.load((Join-Path $iso.Root 'first-recovery.fb2'))) { throw 'First recovery snapshot is not XML.' }
        $firstNode = $saved.selectSingleNode('//*[local-name()="binary" and @id="probe.bin"]')
        if (-not $firstNode -or ($firstNode.text -replace '\s','') -ne 'AQIDBA==') { throw 'The first snapshot did not retain the pre-callback bytes.' }
        if (-not $saved.load($files[0].FullName)) { throw 'Recovery snapshot is not XML.' }
        $node = $saved.selectSingleNode('//*[local-name()="binary" and @id="probe.bin"]')
        if (-not $node -or ($node.text -replace '\s','') -ne 'CQgHBg==') { throw 'Reentrant recovery lost the changed bytes.' }
        $passed = $true; Write-Host 'Reentrant binary edit reached the next recovery snapshot.'; return
    }
    if ($ScriptMetadata) {
        if ($exitCode -ne 0 -or $state -notmatch 'script-pass=1 dirty-after=1 recovery-written=1') { throw "Script metadata regression: exit=$exitCode; $state" }
        $folder = Join-Path $iso.DataPath 'Recovery'; $files = @(if (Test-Path -LiteralPath $folder) { Get-ChildItem -LiteralPath $folder -File -Recurse })
        if ($files.Count -ne 1) { throw "Expected one script recovery snapshot; found $($files.Count)" }
        $saved = New-Object -ComObject Msxml2.DOMDocument.6.0; $saved.async = $false; $saved.resolveExternals = $false
        if (-not $saved.load($files[0].FullName)) { throw 'Recovery snapshot is not XML.' }
        $node = $saved.selectSingleNode('//*[local-name()="binary" and @id="changed.bin"]')
        if (-not $node -or ($node.text -replace '\s','') -ne 'AQIDBA==') { throw 'Script recovery lost the changed ID or bytes.' }
        $passed = $true; Write-Host 'Legacy script save/metadata/dirty/recovery passed.'; return
    }
    if ($Metadata) {
        if ($exitCode -ne 0 -or $state -notmatch 'clean-before=1 dirty-after=1 saved=1 clean-after-revert=1 mime-dirty=1 mime-saved=1 mime-reverted=1') { throw "Binary metadata regression: exit=$exitCode; $state" }
        $folder = Join-Path $iso.DataPath 'Recovery'
        $files = @(if (Test-Path -LiteralPath $folder) { Get-ChildItem -LiteralPath $folder -File -Recurse })
        if ($files.Count -ne 1) { throw "Expected one metadata recovery snapshot; found $($files.Count)" }
        $saved = New-Object -ComObject Msxml2.DOMDocument.6.0; $saved.async = $false; $saved.resolveExternals = $false
        if (-not $saved.load($files[0].FullName)) { throw 'Recovery snapshot is not XML.' }
        $node = $saved.selectSingleNode('//*[local-name()="binary" and @id="probe.bin" and @content-type="application/x-fbe-test"]')
        if (-not $node -or ($node.text -replace '\s','') -ne 'AQIDBA==') { throw 'Recovery lost the changed binary MIME type or bytes.' }
        $passed = $true; Write-Host 'Binary metadata dirty/recovery/revert passed.'; return
    }
    if ($PasteSavepoint) {
        if ($exitCode -ne 0 -or $state -notmatch 'clean-before=1 dirty-after=1 dirty-after-restore=1 dirty-after-body-match=1 clean-after-revert=1') { throw "Binary paste savepoint regression: exit=$exitCode; $state" }
        $passed = $true; Write-Host 'Binary edit survived paste savepoint reconciliation.'; return
    }
    if ($SaveLifecycle) {
        if ($exitCode -ne 0 -or $state -notmatch 'clean-before=1 dirty-after=1 saved=1 clean-after-save=1 dirty-again=1 clean-again=1') { throw "Binary save lifecycle failed: exit=$exitCode; $state" }
        $saved = New-Object -ComObject Msxml2.DOMDocument.6.0; $saved.async = $false; $saved.resolveExternals = $false
        if (-not $saved.load($fixture)) { throw 'Saved fixture is not XML.' }
        $node = $saved.selectSingleNode('//*[local-name()="binary" and @id="probe.bin"]')
        if (-not $node -or ($node.text -replace '\s','') -ne 'CQgHBg==') { throw 'Normal Save did not persist the changed binary.' }
        $passed = $true
        Write-Host 'Binary dirty/save/change/revert lifecycle passed.'
        return
    }
    $folder = Join-Path $iso.DataPath 'Recovery'
    $files = @(if (Test-Path -LiteralPath $folder) { Get-ChildItem -LiteralPath $folder -File -Recurse })
    if ($InitiallyClean -and $Reverted) {
        if ($exitCode -ne 0 -or $files.Count -ne 0 -or $state -notmatch 'clean-before=1 dirty-after=1 saved=0 no-extra=1 clean-after-revert=1') { throw "Clean/reverted binary regression: exit=$exitCode; files=$($files.Count); $state" }
        $passed = $true
        Write-Host 'Reverted binary restored the clean state without recovery writes.'
        return
    }
    if ($files.Count -ne 1) { throw "Expected one recovery snapshot; found $($files.Count). exit=$exitCode; $state" }
    $saved = New-Object -ComObject Msxml2.DOMDocument.6.0; $saved.async = $false; $saved.resolveExternals = $false
    if (-not $saved.load($files[0].FullName)) { throw 'Recovery snapshot is not XML.' }
    $node = $saved.selectSingleNode('//*[local-name()="binary" and @id="probe.bin"]')
    if ($Redo) {
        if ($exitCode -ne 0 -or $state -notmatch 'initial-recovery=1 second-recovery=1 redo-preserved=1 redo-command=1 redo-bytes=1' -or -not $node -or ($node.text -replace '\s','') -ne 'CQgHBg==') { throw "Binary recovery/Redo regression: exit=$exitCode; $state" }
        $passed = $true
        Write-Host 'Binary recovery preserved and executed Redo.'
        return
    }
    if ($Large) {
        if ($exitCode -ne 0 -or $state -notmatch 'clean-before=1 dirty-after=1 saved=1 no-extra=1' -or $state -notmatch 'memory-ok=1' -or -not $node) { throw "Large recovery failed: exit=$exitCode; $state" }
        $decoded = [Convert]::FromBase64String($node.text)
        $sha = [Security.Cryptography.SHA256]::Create()
        try { $hash = [Convert]::ToHexString($sha.ComputeHash($decoded)) } finally { $sha.Dispose() }
        if ($decoded.Length -ne 20 * 1024 * 1024 -or $hash -ne '9FCC1863EDB5630CABD8E22A7A7BF98A57E46D09B2D037731EEADFB3A61D1AFC') { throw 'Large recovery bytes differ.' }
        $passed = $true
        Write-Host "Large binary recovery passed: $state"
        return
    }
    $actual = if ($node) { $node.text -replace '\s','' } else { '<missing>' }
    $expectedSecond = if ($Reverted) { 0 } else { 1 }
    $expectedBytes = if ($Reverted) { 'AQIDBA==' } else { 'CQgHBg==' }
    $stateOk = if ($InitiallyClean) { $state -match 'clean-before=1 dirty-after=1' -and $state -match 'saved=1 no-extra=1' } else {
        $state -match 'first-written=1' -and $state -match "binary-changed=1 second-written=$expectedSecond" -and
            $state -match 'binary-reverted=1' -and $state -match 'noop-no-extra-write=1'
    }
    if ($exitCode -ne 0 -or -not $stateOk -or $actual -ne $expectedBytes) {
        throw "Recovery generation or bytes test failed: exit=$exitCode; binary=$actual; $state"
    }
    $passed = $true
    Write-Host "Recovery binary test passed (reverted=$Reverted)."
} finally {
    foreach ($name in $names) { [Environment]::SetEnvironmentVariable($name, $old[$name]) }
    Complete-IsolatedFbeRuntime -Isolation $iso -Passed $passed -KeepArtifacts:$KeepArtifacts
}
