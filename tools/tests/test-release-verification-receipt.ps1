<# Pure infrastructure test: the child and packager are synthetic scripts. #>
[CmdletBinding()]
param([string]$OutputDirectory = (Join-Path $PSScriptRoot '../../out/tests/release-verification-receipt'))
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '../build/ReleaseVerificationReceipt.ps1')
$directory = Join-Path $OutputDirectory ([guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Force -Path $directory | Out-Null
$identity = [ordered]@{
    sourceRevision=('a'*40); platform='x64'; configuration='Release'; releaseVersion='3.0.12'
    executableSha256=('b'*64); machine='0x8664'; commonCoreSha256=('c'*64); runtimeSha256=('d'*64)
    runId='123'; runAttempt='1'
}
$id = 'fresh-test-x64'
$receipt = [ordered]@{
    schemaVersion=1; status='PASS'; reachedEnd=$true; verificationId=$id; contour='FULL'; completedUtc=[DateTime]::UtcNow.ToString('o'); skips=@()
    hostedOleReceiptSha256=('f'*64)
    p0=@{contour='FULL';summarySha256=('e'*64);ids=@(
        'issue72-full','issue72-history','issue72-normal-save-valid','issue72-normal-save-nested',
        'issue72-normal-save-as-nested','issue72-save-valid','issue72-normal-save-as-valid','issue72-save-nested',
        'issue72-save-as-valid','issue72-save-as-nested','issue72-after-source','issue72-after-validate',
        'save-timer-save-body','save-timer-save-description','save-timer-save-as-body','save-timer-save-as-description',
        'save-hook-body','save-hook-description','recovery-history','recovery-binary','recovery-write-error',
        'recovery-source-invalid','binary-dirty','reentrant-close','description-script-save')}
}
foreach ($key in $identity.Keys) { $receipt[$key] = $identity[$key] }
$valid = Join-Path $directory 'valid.json'
$path = Join-Path $directory 'receipt.json'
Write-FbeVerificationReceipt -Path $valid -Receipt $receipt
Assert-FbeVerificationReceipt -Path $valid -Identity $identity -VerificationId $id -FullValidation
$child = Join-Path $directory 'child.ps1'
@'
param([string]$VerificationReport,[string]$VerificationId,[string]$Mode,[string]$Fixture)
$ErrorActionPreference='Stop'
switch ($Mode) {
    'exit17' { exit 17 }
    'compiler' {
        & (Join-Path $PSHOME 'pwsh.exe') -NoProfile -Command 'exit 19'
        if ($LASTEXITCODE) { exit $LASTEXITCODE }
    }
    'missing' { exit 0 }
    'malformed' { '{ truncated' | Set-Content -LiteralPath $VerificationReport; exit 0 }
    'success' { Copy-Item -LiteralPath $Fixture -Destination $VerificationReport -Force }
}
'@ | Set-Content -LiteralPath $child -Encoding utf8
$sentinel=Join-Path $directory 'package-called'
function Invoke-Probe([string]$Mode, [string]$Fixture=$valid, [switch]$Success) {
    # Leave an older PASS and a package from an unrelated run in the output.
    # The current package sentinel must remain absent for every rejected run.
    Copy-Item -LiteralPath $valid -Destination $path -Force
    'previous zip' | Set-Content -LiteralPath (Join-Path $directory 'stale.zip')
    if (Test-Path -LiteralPath $sentinel) { Remove-Item -LiteralPath $sentinel }
    $failure=$null
    try {
        Invoke-FbeVerifiedChild -Script $child -Arguments @{Mode=$Mode;Fixture=$Fixture} -ReceiptPath $path -Identity $identity -VerificationId $id -FullValidation
        # This is the exact validator used by create-release before staging.
        Assert-FbeVerificationReceipt -Path $path -Identity $identity -VerificationId $id -FullValidation
        'new package' | Set-Content -LiteralPath $sentinel
    } catch { $failure=$_.Exception.Message }
    if ($Success) {
        if ($failure -or !(Test-Path -LiteralPath $sentinel)) { throw "Positive producer was rejected: $failure" }
    } else {
        if (!$failure -or (Test-Path -LiteralPath $sentinel)) { throw "Invalid producer called packaging: $Mode $Fixture" }
        Write-Host "Rejected ${Mode}: $failure"
        $result=Get-Content -LiteralPath $path -Raw | ConvertFrom-Json
        if ($result.status -ne 'FAIL') { throw 'Failed producer must retain a failure receipt.' }
        if ($Mode -eq 'exit17' -and $result.exitCode -ne 17) { throw 'Child exit 17 was lost.' }
        if ($Mode -eq 'compiler' -and $result.exitCode -ne 19) { throw 'Nested compiler exit 19 was lost.' }
    }
}
foreach ($mode in 'exit17','compiler','missing','malformed') { Invoke-Probe $mode }
foreach ($change in @(
    @{field='sourceRevision';value=('f'*40)}, @{field='platform';value='Win32'},
    @{field='configuration';value='Debug'}, @{field='contour';value='FAST'},
    @{field='releaseVersion';value='3.1.0-rc'}, @{field='executableSha256';value=('f'*64)},
    @{field='machine';value='0x014c'}, @{field='commonCoreSha256';value=('f'*64)},
    @{field='runtimeSha256';value=('f'*64)}, @{field='runId';value='122'},
    @{field='runAttempt';value='0'}, @{field='verificationId';value='older-test'},
    @{field='skips';value=@('user COM registration smoke')}, @{field='reachedEnd';value=$false},
    @{field='hostedOleReceiptSha256';value='missing'}
)) {
    $candidate=@{}; foreach ($key in $receipt.Keys) { $candidate[$key]=$receipt[$key] }
    $candidate[$change.field]=$change.value
    $fixture=Join-Path $directory "$($change.field).json"
    Write-FbeVerificationReceipt -Path $fixture -Receipt $candidate
    Invoke-Probe 'success' $fixture
}
$candidate=@{}; foreach ($key in $receipt.Keys) { $candidate[$key]=$receipt[$key] }
$candidate['p0']=@{contour='FULL';summarySha256=('e'*64);ids=@($receipt.p0.ids[0..23]) + 'arbitrary-id'}
$wrongP0=Join-Path $directory 'wrong-p0.json'
Write-FbeVerificationReceipt -Path $wrongP0 -Receipt $candidate
Invoke-Probe 'success' $wrongP0
Invoke-Probe 'success' $valid -Success
. (Join-Path $PSScriptRoot 'RuntimeReportChecks.ps1')
$p0Root = Join-Path $directory 'p0'
$runDirectory = Join-Path $p0Root 'current'
$nestedDirectory = Join-Path $runDirectory 'binary-dirty'
$null = New-Item -ItemType Directory -Force $nestedDirectory
$nested = [ordered]@{runId='current'; platform='x64'; executableSha256=$identity.executableSha256; contour='FULL'; status='PASS'; results=@()}
foreach ($case in Get-FbeExpectedRuntimeIds 'binaryDirty') {
    $log = Join-Path $nestedDirectory "$case.txt"
    $state = if ($case -in 'read','validate','recovery-clean') {
        'clean-before=1 changed=0 saved=0 save-failed=0 clean-after=1'
    } elseif ($case -eq 'save-error') { 'clean-before=1 changed=1 saved=0 save-failed=1 clean-after=0' }
    elseif ($case -eq 'reentrant-save') { 'clean-before=1 changed=1 saved=1 save-failed=0 clean-after=0' }
    else { 'clean-before=1 changed=1 saved=1 save-failed=0 clean-after=1' }
    Set-Content -LiteralPath $log -Value $state
    $nested.results += @{id=$case; status='PASS'; exitCode=0; logBytes=(Get-Item $log).Length; logSha256=(Get-FileHash $log).Hash}
}
$nestedPath = Join-Path $nestedDirectory 'summary.json'
Write-FbeVerificationReceipt -Path $nestedPath -Receipt $nested
$p0 = [ordered]@{runId='current'; sha=$identity.sourceRevision; platform='x64'; executableSha256=$identity.executableSha256; contour='FULL'; status='PASS'; results=@()}
foreach ($case in Get-FbeExpectedRuntimeIds 'prereleaseP0Full') {
    $log = Join-Path $runDirectory "$case.log"
    Set-Content -LiteralPath $log -Value 'PASS'
    $row = @{id=$case; status='PASS'; exitCode=0; logBytes=(Get-Item $log).Length; logSha256=(Get-FileHash $log).Hash}
    if ($case -eq 'binary-dirty') { $row.nestedSummarySha256=(Get-FileHash $nestedPath).Hash }
    $p0.results += $row
}
Write-FbeVerificationReceipt -Path (Join-Path $runDirectory 'summary.json') -Receipt $p0
$null = Get-FbeVerificationP0 -Directory $p0Root -Identity $identity -Full
Set-Content -LiteralPath (Join-Path $nestedDirectory 'save-error.txt') -Value 'unexpected content'
$rejected = $false
try { $null = Get-FbeVerificationP0 -Directory $p0Root -Identity $identity -Full }
catch { $rejected = $true }
if (!$rejected) { throw 'Altered nested binary-dirty evidence was accepted.' }
Write-Host "Release verification receipt infrastructure: PASS. Evidence: $directory"
