[CmdletBinding()]
param([string]$FbeExe=(Join-Path $PSScriptRoot '../../out/Release/FBE.exe'),[switch]$CleanupContext)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
if (-not ('FbeHiddenWindowsDesktop' -as [type])) {
    Add-Type -Path (Join-Path $PSScriptRoot 'HiddenWindowsDesktop.cs')
}
$iso=New-IsolatedFbeRuntime -FbeExe $FbeExe -Name 'new-document-safety'
$desktop=$null
$passed=$false
$names=@('FBE_NEXT_TEST_MODE','FBE_NEXT_TEST_SCENARIO','FBE_NEXT_TRACE','FBE_NEXT_FAULT_INJECT','FBE_NEXT_TEST_NEW_EPUB','FBE_NEXT_TEST_SETTINGS_DIRECTORY','FBE_NEXT_TEST_IMPORT_EPUB_PATH','FBE_NEXT_TEST_CLEANUP_CONTEXT','FBE_NEXT_TEST_CLEANUP_SCRIPT')
$old=@{};foreach($name in $names){$old[$name]=[Environment]::GetEnvironmentVariable($name)}
try {
    $seed=New-IsolatedFbeSettingsSeed $iso
    $env:FBE_NEXT_TEST_CLEANUP_CONTEXT=$null;$env:FBE_NEXT_TEST_CLEANUP_SCRIPT=$null
    if($CleanupContext) {
        $env:FBE_NEXT_TEST_CLEANUP_CONTEXT='1'
        $env:FBE_NEXT_TEST_CLEANUP_SCRIPT=Join-Path $iso.Root 'cleanup-probe.js'
        [IO.File]::WriteAllText($env:FBE_NEXT_TEST_CLEANUP_SCRIPT,'function GetClassName(){return "cleanup_context_probe";} function GetTitle(){return "Cleanup probe";}',[Text.UTF8Encoding]::new($false))
    }
    . (Join-Path $PSScriptRoot '../build/PeBinaryMetrics.ps1')
    $platform = switch ((Get-FbePeMetrics -Path $iso.Exe).machine) {
        '0x014c' { 'Win32' }
        '0x8664' { 'x64' }
        default { throw 'Unsupported editor architecture for the EPUB fixture.' }
    }
    $epub=Join-Path $iso.Root 'new-document.epub'
    $exporter=Join-Path $iso.Root 'Plugins/ExportEPUB.dll'
    & (Join-Path $PSScriptRoot 'test-export-epub-cyrillic.ps1') -Platform $platform -DllPath $exporter -OutputPath $epub
    if($LASTEXITCODE -ne 0 -or !(Test-Path -LiteralPath $epub -PathType Leaf)){throw 'EPUB fixture generation failed'}
    $epubHash=(Get-FileHash $epub -Algorithm SHA256).Hash
    $first=Join-Path $iso.Root 'original.fb2';$report=Join-Path $iso.Root 'new-document.txt'
    $xml='<?xml version="1.0" encoding="utf-8"?><FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0"><description><title-info><genre>prose</genre><author><first-name>T</first-name><last-name>T</last-name></author><book-title>NEW_OLD_UNIQUE</book-title><lang>en</lang></title-info><document-info><id>new-safety</id><version>1</version></document-info></description><body><section><title><p>NEW_OLD_UNIQUE</p></title><p>NEW_OLD_UNIQUE</p></section></body></FictionBook>'
    [IO.File]::WriteAllText($first,$xml,[Text.UTF8Encoding]::new($false))
    $env:FBE_NEXT_TEST_MODE='1';$env:FBE_NEXT_TEST_SCENARIO='new-document-safety-runtime';$env:FBE_NEXT_TRACE='1'
    $env:FBE_NEXT_FAULT_INJECT=$null;$env:FBE_NEXT_TEST_NEW_EPUB=$epub
    $env:FBE_NEXT_TEST_SETTINGS_DIRECTORY=Join-Path $iso.DataPath 'Settings'
    $desktop=[FbeHiddenWindowsDesktop]::new()
    $process=$desktop.Start($iso.Exe,$iso.Root,[string[]]@('--portable','-b',$report,$first),@{})
    $code=Wait-IsolatedFbeProcess -Process $process -Isolation $iso -Scenario 'new-document-safety' -Report $report -TimeoutSeconds 90
    $text=if(Test-Path $report){Get-Content $report -Raw}else{'missing report'}
    if($code -ne 0 -or $text -notmatch 'result=PASS'){throw "New Document failed (exit=$code): $text"}
    if((Get-FileHash $epub -Algorithm SHA256).Hash -ne $epubHash){throw 'Source EPUB changed'}
    if((Get-Content $first -Raw) -notmatch 'NEW_SOURCE_SAVED'){throw 'Save before New did not persist the original Source changes'}
    Write-Host $text;$passed=$true;Write-Host 'New Document safety runtime PASS'
} finally {
    if ($desktop) { $desktop.Dispose() }
    foreach($name in $names){[Environment]::SetEnvironmentVariable($name,$old[$name])}
    Complete-IsolatedFbeRuntime -Isolation $iso -Passed $passed
}
