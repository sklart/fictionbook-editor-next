[CmdletBinding()]
param()
$ErrorActionPreference = 'Stop'
$validator=Join-Path $PSScriptRoot 'Assert-CiOleRuntimeEvidence.ps1'
$producer=@{status='PASS';cleanup='PASS';head=('a'*40);platform='x64';machine='0x8664';runId='123';runAttempt='1'
    executableSha256=('c'*64);producerId=('a'*32);stage3c='PASS';nativeCopyPaste='PASS';themeCodeClipboard='PASS';fullMatrix=$true
    nativeCases=@('char','word','paragraph','within','between','section','formatted','repeat','cross-document')
    nativeReports=@('char','word','paragraph','within','between','section','formatted','repeat','cross-source','cross-target')
    htmlCases=@('queue-reentrant','queue-reentrant-post-failure','queue-description-focus','queue-description-reentrant')
}
$receipt=@{schemaVersion=2;result='PASS';suite='clipboard-ole';head=('a'*40);commandSha256=('b'*64);repository='sklart/fictionbook-editor-next'
    runId='123';runAttempt='1';executableSha256=('c'*64);platform='x64';machine='0x8664';mode='FULL';job='native-x64'
    commonCoreSha256=('d'*64);producerSha256=('e'*64);producer=$producer}
$run=@{id=123;run_attempt=1;head_sha=('a'*40);status='completed';conclusion='success';path='.github/workflows/build.yml'}
$identity=@{Head=('a'*40);CommandSha256=('b'*64);Platform='x64';ExecutableSha256=('c'*64);CommonCoreSha256=('d'*64);ProducerSha256=('e'*64);Full=$true}
# Synthetic SHY matrix with independently declared IDs and hashed evidence.
. (Join-Path $PSScriptRoot 'RuntimeReportChecks.ps1')
. (Join-Path $PSScriptRoot 'CiShyUndoMatrix.ps1')
$ids=@(Get-FbeExpectedRuntimeIds 'shyUndoMatrix')
if ($ids.Count -ne 32) {throw 'SHY fixture must have 32 independent IDs.'}
$shy=@{schemaVersion=1;status='PASS';runToken=('a'*32);platform='x64';machine='0x8664';executableSha256=('c'*64);head=('a'*40);runId='123';runAttempt='1';fixtureSha256=(Get-FileHash -LiteralPath (Join-Path $PSScriptRoot 'fixtures/soft-hyphens.fb2')).Hash
    cases=@(foreach($id in $ids){@{id=$id;status='PASS';editorSha256=('c'*64);exitCodes=@(0,0,0,0,0,0);files=@(foreach($name in (Get-FbeShyUndoEvidenceNames)){@{name=$name;sha256=('d'*64);bytes=128}})}})}
$receipt.shyUndoSummarySha256=('f'*64);$receipt.shyUndoCases=$ids
$evidence=Join-Path ([IO.Path]::GetTempPath()) ('fbe-shy-evidence-'+[guid]::NewGuid().ToString('N'))
try {
    foreach($row in $shy.cases){
        $directory=Join-Path $evidence $row.id;New-Item -ItemType Directory -Force $directory | Out-Null
        foreach($file in $row.files){$path=Join-Path $directory $file.name;[IO.File]::WriteAllText($path,'synthetic');$file.bytes=(Get-Item $path).Length;$file.sha256=(Get-FileHash $path).Hash}
    }
    $identity.ShyUndoSummary=$shy;$identity.ShyUndoSummarySha256=('f'*64);$identity.ShyUndoEvidenceDirectory=$evidence
& $validator -Receipt $receipt -Run $run @identity
foreach($case in @(
    @{Target='Receipt';Key='head';Value=('d'*40)},
    @{Target='Receipt';Key='commandSha256';Value=('d'*64)},
    @{Target='Receipt';Key='result';Value='NOT RUN'},
    @{Target='Receipt';Key='executableSha256';Value='missing'},
    @{Target='Receipt';Key='repository';Value='another/repo'},
    @{Target='Receipt';Key='schemaVersion';Value=1},
    @{Target='Receipt';Key='platform';Value='Win32'},
    @{Target='Receipt';Key='machine';Value='0x014c'},
    @{Target='Receipt';Key='mode';Value='STANDARD'},
    @{Target='Receipt';Key='runAttempt';Value='2'},
    @{Target='Receipt';Key='job';Value='build'},
    @{Target='Receipt';Key='commonCoreSha256';Value=('f'*64)},
    @{Target='Receipt';Key='producerSha256';Value=('f'*64)},
    @{Target='Receipt';Key='shyUndoSummarySha256';Value=('b'*64)},
    @{Target='Receipt';Key='shyUndoCases';Value=$ids[0..30]},
    @{Target='Producer';Key='cleanup';Value='FAIL'},
    @{Target='Producer';Key='themeCodeClipboard';Value='SKIP'},
    @{Target='Producer';Key='stage3c';Value='FAIL'},
    @{Target='Producer';Key='fullMatrix';Value=$false},
    @{Target='Producer';Key='nativeReports';Value=@('char','word','paragraph','within','between','section','formatted','repeat','cross-source','cross-source')},
    @{Target='Producer';Key='nativeCases';Value=@('word','formatted')},
    @{Target='Producer';Key='htmlCases';Value=@('queue-reentrant','queue-reentrant-post-failure','queue-description-focus')},
    @{Target='Run';Key='id';Value=124},
    @{Target='Run';Key='head_sha';Value=('d'*40)},
    @{Target='Run';Key='status';Value='in_progress'},
    @{Target='Run';Key='conclusion';Value='failure'},
    @{Target='Run';Key='conclusion';Value='skipped'},
    @{Target='Run';Key='path';Value='.github/workflows/other.yml'}
)) {
    $candidateReceipt=$receipt.Clone();$candidateRun=$run.Clone()
    $candidateReceipt.producer=$producer.Clone()
    if($case.Target -eq 'Receipt'){$candidateReceipt[$case.Key]=$case.Value}
    elseif($case.Target -eq 'Producer'){$candidateReceipt.producer[$case.Key]=$case.Value}
    else{$candidateRun[$case.Key]=$case.Value}
    $rejected=$false
    try { & $validator -Receipt $candidateReceipt -Run $candidateRun @identity } catch {$rejected=$true}
    if(!$rejected){throw "Invalid external evidence accepted: $($case.Target)/$($case.Key)"}
}
Write-Host 'CI OLE evidence validation: PASS (valid FULL fixture and provenance/matrix rejection cases; no runtime PASS implied).'
$standard=$receipt.Clone()
$standard.mode='STANDARD'
$standard.producer=$producer.Clone()
$standard.producer.fullMatrix=$false
$standard.producer.nativeCases=@('word','formatted')
$standard.producer.nativeReports=@('word','formatted')
$standard.producer.htmlCases=@()
$standard.producer.themeCodeClipboard='SKIP'
$standardIdentity=$identity.Clone()
$standardIdentity.Full=$false
& $validator -Receipt $standard -Run $run @standardIdentity
$rejected=$false
try { & $validator -Receipt $standard -Run $run @identity } catch { $rejected=$true }
if (!$rejected) { throw 'STANDARD evidence was accepted as FULL.' }

$shyIdentity=@{platform='x64';machine='0x8664';executableSha256=('c'*64);head=('a'*40);runId='123';runAttempt='1';fixtureSha256=$shy.fixtureSha256}
Assert-FbeShyUndoSummary -Summary $shy -Identity $shyIdentity
foreach($fault in 'duplicate','missing','unexpected','nonzero','noninteger-exit','missing-exit','wrong-machine','wrong-editor','missing-file','duplicate-file','bad-hash','failed-status') {
    $candidate=$shy | ConvertTo-Json -Depth 10 | ConvertFrom-Json
    switch($fault) {
        'duplicate' {$candidate.cases[31].id=$candidate.cases[0].id}
        'missing' {$candidate.cases=@($candidate.cases[0..30])}
        'unexpected' {$candidate.cases[31].id='other'}
        'nonzero' {$candidate.cases[0].exitCodes[5]=1}
        'noninteger-exit' {$candidate.cases[0].exitCodes[5]=[double]0}
        'missing-exit' {$candidate.cases[0].exitCodes=@(0,0,0,0,0)}
        'wrong-machine' {$candidate.machine='0x014c'}
        'wrong-editor' {$candidate.cases[0].editorSha256=('e'*64)}
        'missing-file' {$candidate.cases[0].files=@($candidate.cases[0].files[0..16])}
        'duplicate-file' {$candidate.cases[0].files[17].name=$candidate.cases[0].files[0].name}
        'bad-hash' {$candidate.cases[0].files[0].sha256='missing'}
        'failed-status' {$candidate.cases[0].status='FAIL'}
    }
    $rejected=$false
    try { Assert-FbeShyUndoSummary -Summary $candidate -Identity $shyIdentity } catch {$rejected=$true}
    if(!$rejected){throw "Synthetic SHY fault accepted: $fault"}
}
    Assert-FbeShyUndoSummary -Summary $shy -Identity $shyIdentity -EvidenceDirectory $evidence
    [IO.File]::WriteAllText((Join-Path (Join-Path $evidence $ids[0]) 'native.txt'),'tampered!')
    $rejected=$false
    try {Assert-FbeShyUndoSummary -Summary $shy -Identity $shyIdentity -EvidenceDirectory $evidence} catch {$rejected=$true}
    if(!$rejected){throw 'Tampered SHY raw report accepted.'}
} finally {if(Test-Path -LiteralPath $evidence){Remove-Item -LiteralPath $evidence -Recurse -Force}}
Write-Host 'SHY Undo matrix evidence: PASS (synthetic exact 32 IDs, 6 child exits, closed required files and tamper rejection).'
