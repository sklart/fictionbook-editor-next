<# Empty scripts must not disturb the real edit, Undo/Redo or clean state. #>
[CmdletBinding()]
param([Parameter(Mandatory)][string]$FbeExe, [int]$TimeoutSeconds = 90, [switch]$SkipIntermediateNoop, [switch]$PreserveTitle, [switch]$PreserveEncoding)
$ErrorActionPreference = 'Stop'
if ($PreserveTitle -and $PreserveEncoding) { throw 'Use one independent change per probe.' }
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
$iso = New-IsolatedFbeRuntime -FbeExe $FbeExe -Name 'script-noop-undo'
$passed = $false
$names = @('FBE_NEXT_TEST_MODE','FBE_NEXT_TEST_SCENARIO','FBE_NEXT_SCRIPT_API_ROOT','FBE_NEXT_TEST_SETTINGS_DIRECTORY')
$old = @{}; foreach ($name in $names) { $old[$name] = [Environment]::GetEnvironmentVariable($name, 'Process') }
try {
    $null = New-IsolatedFbeSettingsSeed $iso -StartupScriptsDirectory (Join-Path $iso.Root 'ProbeScripts')
    $xml = '<?xml version="1.0" encoding="utf-8"?><FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0"><description><title-info><genre>prose</genre><author><nickname>Tester</nickname></author><book-title>Before</book-title><lang>en</lang></title-info><document-info><author><nickname>Tester</nickname></author><date value="2026-01-01">2026-01-01</date><id>noop-undo</id><version>1.0</version></document-info></description><body><section><p>Original body</p></section></body></FictionBook>'
    [IO.File]::WriteAllText((Join-Path $iso.Root 'fixture.fb2'), $xml, [Text.UTF8Encoding]::new($false))
    $edit = @'
var editResult="NOT RUN";
function testParagraph(){var ps=document.getElementById("fbw_body").getElementsByTagName("P");for(var i=0;i<ps.length;i++)if(String(ps[i].innerText).indexOf("body")>=0)return ps[i];return null;}
function Run(){try{var p=testParagraph(),e=window.external,setupDirty=e.IsDocumentModified();if(!p||setupDirty){editResult="FAIL setup paragraph="+Boolean(p)+" dirty="+setupDirty;return;}e.BeginUndoUnit(document,"Edit body");var range=document.body.createTextRange();range.moveToElementText(p);range.moveStart("character",1);range.collapse(true);range.text="X";e.EndUndoUnit(document);var dirty=e.IsDocumentModified(),fresh=testParagraph(),current=fresh?fresh.innerText:"<missing>";window.expectedEditedText=current;editResult=dirty&&current!=="Original body"&&current.indexOf("X")>=0?"PASS":"FAIL edit dirty="+dirty+" text="+current;}catch(error){editResult="FAIL "+String(error.message||error);}}
function CompatResult(){return editResult;}
'@
    $noop='function Run(){} function CompatResult(){return "PASS";}'
    $undo='function Run(){} function CompatResult(){var p=testParagraph(),text=p?p.innerText:"<missing>",dirty=window.external.IsDocumentModified(),title=document.getElementById("tiTitle").value,ok=window.expectIndependentTitle?(title==="Independent title" && dirty):!dirty;return text==="Original body" && ok?"PASS":"FAIL undo text="+text+" dirty="+dirty+" title="+title;}'
    $redo='function Run(){} function CompatResult(){var p=testParagraph();return p && p.innerText===window.expectedEditedText && window.external.IsDocumentModified()?"PASS":"FAIL redo or dirty state";}'
    $title='function Run(){window.expectIndependentTitle=true;document.getElementById("tiTitle").value="Independent title";} function CompatResult(){return document.getElementById("tiTitle").value==="Independent title"?"PASS":"FAIL title";}'
    if ($PreserveEncoding) {
        $encoding = @'
var changedEncoding = false;
function Run() {
    var api = window.external;
    var previous = String(api.GetDocumentEncoding()).toLowerCase();
    changedEncoding = previous !== "windows-1251" && !!api.SetDocumentEncoding("windows-1251");
}
function CompatResult() {
    var api = window.external;
    return changedEncoding && String(api.GetDocumentEncoding()).toLowerCase() === "windows-1251" && api.IsDocumentModified()
        ? "PASS" : "FAIL independent encoding change";
}
'@
        $undo = @'
function Run() {}
function CompatResult() {
    var api = window.external, p = testParagraph();
    return p && p.innerText === "Original body" && api.IsDocumentModified() &&
        String(api.GetDocumentEncoding()).toLowerCase() === "windows-1251"
        ? "PASS" : "FAIL undo did not preserve the independent encoding change";
}
'@
        [IO.File]::WriteAllText((Join-Path $iso.Root 'encoding.js'), $encoding, [Text.UTF8Encoding]::new($false))
    }
    foreach($item in @(@('edit.js',$edit),@('noop.js',$noop),@('undo.js',$undo),@('redo.js',$redo),@('title.js',$title))){[IO.File]::WriteAllText((Join-Path $iso.Root $item[0]),$item[1],[Text.UTF8Encoding]::new($false))}
    $suite='<suite><step name="edit" script="edit.js"/><step name="noop-dirty" script="noop.js" rawDirty="unchanged"/><step name="undo" command="undo"/><step name="check-undo" script="undo.js"/><step name="noop-clean" script="noop.js" rawDirty="unchanged"/><step name="redo" command="redo"/><step name="check-redo" script="redo.js"/></suite>'
    if ($SkipIntermediateNoop) { $suite=$suite.Replace('<step name="noop-dirty" script="noop.js" rawDirty="unchanged"/>','') }
    if ($PreserveTitle) { $suite=$suite.Replace('<step name="undo" command="undo"/>','<step name="independent-title" script="title.js"/><step name="undo" command="undo"/>') }
    if ($PreserveEncoding) {
        $suite = $suite.Replace('<step name="undo" command="undo"/>',
            '<step name="independent-encoding" script="encoding.js"/><step name="undo" command="undo"/>')
    }
    [IO.File]::WriteAllText((Join-Path $iso.Root 'suite.xml'),$suite,[Text.UTF8Encoding]::new($false))
    $env:FBE_NEXT_TEST_MODE='1'; $env:FBE_NEXT_TEST_SCENARIO='binary-scripting-compatibility'; $env:FBE_NEXT_SCRIPT_API_ROOT=$iso.Root
    $env:FBE_NEXT_TEST_SETTINGS_DIRECTORY=Join-Path $iso.DataPath 'Settings'; $report=Join-Path $iso.Root 'report.txt'
    $process=Start-Process $iso.Exe -WorkingDirectory $iso.Root -ArgumentList @('--portable','-b',$report,(Join-Path $iso.Root 'fixture.fb2')) -WindowStyle Hidden -PassThru
    $code=Wait-IsolatedFbeProcess -Process $process -Isolation $iso -Scenario 'script-noop-undo' -Report $report -TimeoutSeconds $TimeoutSeconds
    $text=if(Test-Path -LiteralPath $report){Get-Content -Raw -LiteralPath $report}else{'missing report'}
    if($code -ne 0 -or $text -notmatch 'result=PASS'){throw "No-op script Undo/Redo failed: $text"}
    $passed=$true; Write-Host 'No-op scripts preserve edit, Undo/Redo and dirty state.'
} finally {
    foreach ($name in $names) { [Environment]::SetEnvironmentVariable($name,$old[$name],'Process') }
    Complete-IsolatedFbeRuntime -Isolation $iso -Passed $passed
}
