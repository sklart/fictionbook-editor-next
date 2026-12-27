#Requires -Version 7.0
[CmdletBinding()]
param([Parameter(Mandatory)][string]$FbeExe,[Parameter(Mandatory)][string]$ArtifactDirectory,
      [Parameter(Mandatory)][switch]$DisposableInteractiveSession,
      [Parameter(Mandatory)][ValidateSet('Win32','x64')][string]$Platform,[switch]$RequireGitHubHosted)
$ErrorActionPreference='Stop'
if (!$DisposableInteractiveSession -or ![Environment]::UserInteractive -or [Diagnostics.Process]::GetCurrentProcess().SessionId -eq 0) {throw 'Use an exclusive interactive disposable VM or CI runner.'}
if ($RequireGitHubHosted -and ($env:GITHUB_ACTIONS -ne 'true' -or $env:RUNNER_ENVIRONMENT -ne 'github-hosted')) { throw 'Hosted SHY matrix requires a disposable GitHub runner.' }
if ([Threading.Thread]::CurrentThread.GetApartmentState() -ne 'STA') { throw 'SHY matrix requires PowerShell -STA.' }
. (Join-Path $PSScriptRoot '../build/PeBinaryMetrics.ps1')
. (Join-Path $PSScriptRoot 'CiShyUndoMatrix.ps1')
$FbeExe=(Resolve-Path -LiteralPath $FbeExe).Path
$exeSha=(Get-FileHash -LiteralPath $FbeExe).Hash
$machine=(Get-FbePeMetrics -Path $FbeExe).machine
if ($machine -ne $(if($Platform -eq 'Win32'){'0x014c'}else{'0x8664'})) { throw 'SHY matrix platform disagrees with executable.' }
if ($RequireGitHubHosted -and ($env:GITHUB_SHA -notmatch '^[a-f0-9]{40}$' -or $env:GITHUB_RUN_ID -notmatch '^\d+$' -or $env:GITHUB_RUN_ATTEMPT -notmatch '^\d+$')) { throw 'Hosted SHY matrix requires current CI identity.' }
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
. (Join-Path $PSScriptRoot 'RuntimeClipboardSnapshot.ps1')
$fixture=Join-Path $PSScriptRoot 'fixtures/soft-hyphens.fb2'
$root=$ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($ArtifactDirectory)
if(Test-Path $root){throw 'Use a fresh evidence directory.'};New-Item -ItemType Directory -Path $root | Out-Null
$expectedStages=@('before','pasted','undo1','redo','undo2')
$identity=[ordered]@{platform=$Platform;machine=$machine;executableSha256=$exeSha;head=[string]$env:GITHUB_SHA;runId=[string]$env:GITHUB_RUN_ID;runAttempt=[string]$env:GITHUB_RUN_ATTEMPT}
$runToken=[guid]::NewGuid().ToString('N'); $fixtureSha=(Get-FileHash -LiteralPath $fixture).Hash
$summary=[Collections.Generic.List[object]]::new()
function Write-MatrixSummary([string]$Status) {
    $record=[ordered]@{schemaVersion=1;status=$Status;runToken=$runToken;fixtureSha256=$fixtureSha;cases=@($summary.ToArray())}
    foreach($field in $identity.Keys){$record[$field]=$identity[$field]}
    $path=Join-Path $root 'summary.json';$temporary="$path.$runToken.tmp"
    $record | ConvertTo-Json -Depth 9 | Set-Content -LiteralPath $temporary -Encoding utf8
    [IO.File]::Move($temporary,$path,$true)
}
Write-MatrixSummary 'RUNNING'
$names=@('SHOW','DIRTY','CROSS','KEYBOARD','SHY','ARTIFACTS','TARGET','REOPEN') | ForEach-Object {'FBE_NEXT_SHY_MATRIX_'+$_}
$names+=@('FBE_NEXT_TEST_MODE','FBE_NEXT_TEST_SCENARIO','FBE_NEXT_TEST_SETTINGS_DIRECTORY','FBE_NEXT_TRACE')
$old=@{};foreach($n in $names){$old[$n]=[Environment]::GetEnvironmentVariable($n)}
function Run-Probe($Iso,[string]$Report,[string]$Book,[int]$Timeout=180) {
    $p=Start-Process -FilePath $Iso.Exe -WorkingDirectory $Iso.Runtime -ArgumentList @('--portable','-b',('"'+$Report+'"'),('"'+$Book+'"')) -PassThru
    $code=Wait-IsolatedFbeProcess -Process $p -Isolation $Iso -Scenario $env:FBE_NEXT_TEST_SCENARIO -Report $Report -TimeoutSeconds $Timeout
    $exitCodes.Add([int]$code)
    if($code -ne 0 -or !(Test-Path $Report)){throw "Native scenario failed: $code"}
    $lines=@(Get-Content -LiteralPath $Report)
    if(@($lines|Where-Object {$_ -ceq 'result=PASS'}).Count -ne 1 -or @($lines|Where-Object {$_ -ceq 'result=FAIL' -or $_ -cmatch '^[-a-z0-9]+=0$'}).Count){throw "Native oracle failed: $Report"}
    return $lines
}
function Save-Fixture([string]$Path,[bool]$Dirty,[bool]$Paste,[bool]$Shy) {
    $doc=[Xml.XmlDocument]::new();$doc.PreserveWhitespace=$true;$doc.XmlResolver=$null;$doc.Load($fixture)
    $word=$doc.SelectSingleNode('//*[@id="word"]');$plain=$doc.CreateElement('p',$word.NamespaceURI);$plain.SetAttribute('id','word-plain');$plain.InnerText='пониманию';$null=$word.ParentNode.InsertAfter($plain,$word)
    $prior=$doc.CreateElement('p',$word.NamespaceURI);$prior.SetAttribute('id','dirty-target');$prior.InnerText=if($Dirty){'Prior EDIT'}else{'Prior'};$null=$word.ParentNode.AppendChild($prior)
    if($Paste){$copied=if($Shy){'пони'+[char]0xAD+'манию'}else{'пониманию'};$doc.SelectSingleNode('//*[@id="paste-target"]').InnerText='Нач'+$copied+'ало:'}
    $doc.Save($Path)
}
try {
 foreach($show in 0,1){foreach($dirty in 0,1){foreach($cross in 0,1){foreach($key in 0,1){foreach($shy in 0,1){
    $id="show$show-dirty$dirty-cross$cross-key$key-shy$shy";$case=Join-Path $root $id;New-Item -ItemType Directory -Path $case|Out-Null
    $iso=New-IsolatedFbeRuntime -FbeExe $FbeExe -Name 'shy-undo-matrix';$passed=$false;$clip=$null;$failure=$null;$exitCodes=[Collections.Generic.List[int]]::new();$files=@()
    try {
        $seed=New-IsolatedFbeSettingsSeed -Isolation $iso -StartupScriptsDirectory (Join-Path $iso.Root 'empty-scripts')
        $env:FBE_NEXT_TEST_SETTINGS_DIRECTORY=Split-Path -Parent $seed;$env:FBE_NEXT_TEST_MODE='1';$env:FBE_NEXT_TRACE='1'
        $env:FBE_NEXT_SHY_MATRIX_SHOW=[string]$show;$env:FBE_NEXT_SHY_MATRIX_DIRTY=[string]$dirty;$env:FBE_NEXT_SHY_MATRIX_CROSS=[string]$cross;$env:FBE_NEXT_SHY_MATRIX_KEYBOARD=[string]$key;$env:FBE_NEXT_SHY_MATRIX_SHY=[string]$shy
        $source=Join-Path $iso.Root 'source.fb2';$target=Join-Path $iso.Root 'target.fb2';Save-Fixture $source $false $false ([bool]$shy);Copy-Item $source $target
        $sourceHash=(Get-FileHash $source).Hash;$targetHash=(Get-FileHash $target).Hash
        $stages=Join-Path $iso.Root 'stages';New-Item -ItemType Directory $stages | Out-Null
        $env:FBE_NEXT_SHY_MATRIX_ARTIFACTS=$stages;$env:FBE_NEXT_SHY_MATRIX_TARGET=$target
        $env:FBE_NEXT_TEST_SCENARIO='shy-undo-matrix';$report=Join-Path $iso.Root 'native.txt'
        $clip=Save-FbeRuntimeClipboard
        try {$lines=Run-Probe $iso $report $source} finally {Restore-FbeRuntimeClipboard $clip;$clip=$null;if(Test-Path $report){Copy-Item $report $case};Copy-Item (Join-Path $stages '*') $case -ErrorAction SilentlyContinue}
        $expected=@('paths','interactive','visibility-mode','real-clipboard','clipboard-origin','starting-clean','prior-dirty','prior-history','paste-exact','first-undo-exact','redo-exact','second-undo-exact')
        if($cross){$expected+=@('other-document','clipboard-after-switch')}
        foreach($check in $expected){if(@($lines|Where-Object {$_ -ceq ($check+'=1')}).Count -ne 1){throw "Missing exact assertion $check"}}
        $multiplicity=@{'route-focus'=5;'stage-state'=5; 'key-injected'=$(if($key){5}else{0})}
        foreach($check in $multiplicity.Keys){if(@($lines|Where-Object {$_ -ceq ($check+'=1')}).Count -ne $multiplicity[$check]){throw "Wrong multiplicity $check"}}
        $seen=@($lines|Where-Object {$_ -cmatch '^stage=([^ ]+) '}|ForEach-Object {($_ -split ' ')[0].Substring(6)})
        if(($seen -join ',') -cne ($expectedStages -join ',')){throw 'Missing/reordered/duplicate stage reports'}
        $base=Join-Path $case 'expected-base.fb2';$pasted=Join-Path $case 'expected-paste.fb2';Save-Fixture $base ([bool]$dirty) $false ([bool]$shy);Save-Fixture $pasted ([bool]$dirty) $true ([bool]$shy)
        foreach($stage in $expectedStages){
            $actual=Join-Path $case ($stage+'.fb2');$expectedFile=if($stage -in @('pasted','redo')){$pasted}else{$base}
            & (Join-Path $PSScriptRoot 'Compare-Fb2Semantic.ps1') -Expected $expectedFile -Actual $actual
            # Independent editor process opens the stage's persisted XML and serializes it again.
            $env:FBE_NEXT_TEST_SCENARIO='shy-undo-reopen';$reopened=Join-Path $iso.Root ($stage+'-reopen.fb2');$env:FBE_NEXT_SHY_MATRIX_REOPEN=$reopened;Copy-Item -LiteralPath $actual -Destination $reopened
            $reopenReport=Join-Path $case ($stage+'-reopen.txt');$null=Run-Probe $iso $reopenReport $reopened
            Copy-Item $reopened $case
            & (Join-Path $PSScriptRoot 'Compare-Fb2Semantic.ps1') -Expected $actual -Actual (Join-Path $case ($stage+'-reopen.fb2'))
        }
        if((Get-FileHash $source).Hash -cne $sourceHash -or (Get-FileHash $target).Hash -cne $targetHash){throw 'Original fixture was modified'}
        $files=@(foreach($name in (Get-FbeShyUndoEvidenceNames)){$file=Join-Path $case $name;@{name=$name;bytes=(Get-Item -LiteralPath $file).Length;sha256=(Get-FileHash -LiteralPath $file).Hash}})
        $passed=$true
    }catch{$failure=$_.Exception.Message}finally{if($clip){Restore-FbeRuntimeClipboard $clip};Complete-IsolatedFbeRuntime -Isolation $iso -Passed $passed}
    $summary.Add([pscustomobject]@{id=$id;status=$(if($passed){'PASS'}else{'FAIL'});error=$failure;editorSha256=(Get-FileHash $FbeExe).Hash;exitCodes=@($exitCodes.ToArray());files=$files})
    Write-MatrixSummary 'RUNNING'
 }}}}}
 if($summary.Count -ne 32 -or @($summary|Where-Object status -ne 'PASS').Count){throw 'Incomplete or failed 32-case SHY Undo matrix.'}
 Write-MatrixSummary 'PASS'
 Assert-FbeShyUndoSummary -Summary (Get-Content -LiteralPath (Join-Path $root 'summary.json') -Raw | ConvertFrom-Json) -Identity $identity -EvidenceDirectory $root
}catch{Write-MatrixSummary 'FAIL';throw}finally{foreach($n in $names){[Environment]::SetEnvironmentVariable($n,$old[$n])}}
