# Native fault safety regression, each case has a fresh disposable profile/desktop.
[CmdletBinding()]
param([Parameter(Mandatory)][string]$FbeExe,[ValidateSet('before','after','normal')][string[]]$Case=@('before','after','normal'))
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
if (-not ('FbeHiddenWindowsDesktop' -as [type])) { Add-Type -Path (Join-Path $PSScriptRoot 'HiddenWindowsDesktop.cs') }
foreach($mode in $Case) {
    $iso=New-IsolatedFbeRuntime -FbeExe $FbeExe -Name "tree-delete-$mode";$desktop=$null;$passed=$false
    $names=@('FBE_NEXT_TEST_MODE','FBE_NEXT_TEST_SCENARIO','FBE_NEXT_TREE_DELETE_CASE','FBE_NEXT_UNDO_FAILURE');$old=@{};foreach($name in $names){$old[$name]=[Environment]::GetEnvironmentVariable($name)}
    try {
        New-IsolatedFbeSettingsSeed -Isolation $iso | Out-Null
        $fixture=Join-Path $iso.Root 'probe.fb2';$report=Join-Path $iso.Root 'result.txt'
        $xml='<?xml version="1.0" encoding="utf-8"?><FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0"><description><title-info><genre>prose</genre><author><nickname>Test</nickname></author><book-title>Tree Undo</book-title><lang>en</lang></title-info><document-info><author><nickname>Test</nickname></author><date value="2026-01-01">2026</date><id>tree-undo</id><version>1.0</version></document-info></description><body><section id="keep"><title><p>Keep this node</p></title><p id="keep-paragraph">Keep contents.</p></section><section id="delete-a"><title><p>Delete first</p></title><p>First contents.</p></section><section id="delete-b"><title><p>Delete second</p></title><p>Second contents.</p></section></body></FictionBook>'
        [IO.File]::WriteAllText($fixture,$xml,[Text.UTF8Encoding]::new($false));$hash=(Get-FileHash $fixture).Hash
        $env:FBE_NEXT_TEST_MODE='1';$env:FBE_NEXT_TEST_SCENARIO='tree-delete-undo-runtime';$env:FBE_NEXT_TREE_DELETE_CASE=$mode;Remove-Item Env:FBE_NEXT_UNDO_FAILURE -ErrorAction SilentlyContinue
        $desktop=[FbeHiddenWindowsDesktop]::new();$p=$desktop.Start($iso.Exe,$iso.Runtime,@('--portable','-b',$report,$fixture),$null)
        $code=Wait-IsolatedFbeProcess -Process $p -Isolation $iso -Scenario "tree-delete-$mode" -Report $report -TimeoutSeconds 90
        $expected=@('case=1','initial=1','structure-mode=1','tree-nodes=1','selection-order=1','timer=1','confirmed=1','fault-consumed=1','closed=1','content=1')
        if($mode -ne 'before'){$expected+=@('undo=1','redo=1','undo-again=1')}
        $expected+=@('next-group=1','next-undo=1','result=PASS')
        $actual=@(Get-Content -LiteralPath $report)
        if($code -ne 0 -or ($actual -join "`n") -cne ($expected -join "`n") -or (Get-FileHash $fixture).Hash -cne $hash){throw "Tree delete $mode failed exit=$code report=$actual"}
        Write-Host "Tree delete $mode PASS; original hash=$hash";$passed=$true
    } finally {if($desktop){$desktop.Dispose()};foreach($name in $names){[Environment]::SetEnvironmentVariable($name,$old[$name])};Complete-IsolatedFbeRuntime -Isolation $iso -Passed $passed -KeepArtifacts}
}
