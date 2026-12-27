[CmdletBinding()]
param([string]$FbeExe, [Parameter(Mandatory)][ValidateSet('Snapshot','Transaction')][string]$LockKind,
    [Parameter(Mandatory)][ValidateSet('Timer','Forced')][string]$WriteMode)
$ErrorActionPreference='Stop'
$repo=(Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
if (-not $FbeExe) { $FbeExe=Join-Path $repo 'out\Release\FBE.exe' }
. (Join-Path $repo 'tools\tests\RuntimeTestIsolation.ps1')
$iso=New-IsolatedFbeRuntime -FbeExe $FbeExe -Name "recovery-cleanup-$LockKind-$WriteMode"
$passed=$false
function Assert-BookMarker([string]$Path,[string]$Marker) {
    $doc=[Xml.XmlDocument]::new(); $doc.XmlResolver=$null; $doc.Load($Path)
    $ns=[Xml.XmlNamespaceManager]::new($doc.NameTable); $ns.AddNamespace('f','http://www.gribuser.ru/xml/fictionbook/2.0')
    $paragraph=$doc.SelectSingleNode('/f:FictionBook/f:body/f:section/f:p',$ns)
    if (!$paragraph -or $paragraph.InnerText -cne $Marker) { throw "Expected exact paragraph marker $Marker" }
}
try {
    New-IsolatedFbeSettingsSeed -Isolation $iso | Out-Null
    $fixture=Join-Path $iso.Root 'original.fb2'
    $xml='<?xml version="1.0" encoding="utf-8"?><FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0"><description><title-info><genre>prose</genre><author><nickname>Test</nickname></author><book-title>Recovery</book-title><lang>en</lang></title-info><document-info><author><nickname>Test</nickname></author><date value="2026-01-01">2026</date><id>recovery-cleanup</id><version>1.0</version></document-info></description><body><section><p>RECOVERY_CLEANUP_BASE</p></section></body></FictionBook>'
    [IO.File]::WriteAllText($fixture,$xml,[Text.UTF8Encoding]::new($false))
    $env:FBE_NEXT_TRACE='1'; $env:FBE_NEXT_TEST_MODE='1'; $env:FBE_NEXT_TEST_SCENARIO='recovery-cleanup-create'
    $env:FBE_NEXT_TEST_RECOVERY_CLEANUP_LOCK=$LockKind; $env:FBE_NEXT_TEST_RECOVERY_CLEANUP_WRITE=$WriteMode
    $report=Join-Path $iso.Root 'create.txt'
    $p=Start-Process $iso.Exe -WorkingDirectory $iso.Runtime -WindowStyle Hidden -ArgumentList @('--portable','-b',('"'+$report+'"'),('"'+$fixture+'"')) -PassThru
    $childPid=$p.Id
    $code=Wait-IsolatedFbeProcess -Process $p -Isolation $iso -Scenario $env:FBE_NEXT_TEST_SCENARIO -Report $report -TimeoutSeconds 240
    $actual=@(Get-Content -LiteralPath $report)
    $expected=@('fresh-profile=1','edit-a=1','owned-a=1','configuration=1','lock-acquired=1','save-a-committed=1','locked-a-retained=1','a-stamp-retained=1','edit-b-new-generation=1','b-written-current-generation=1','b-replaced-a-stamp=1','original-still-a=1','b-remains-dirty=1')
    if ($code -ne 0 -or ($actual -join "`n") -cne ($expected -join "`n")) { throw "Creation failed (exit=$code): $actual" }
    $log=@(Get-ChildItem -LiteralPath $iso.DataPath -Recurse -File -Filter "fbe-trace-*-pid$childPid.log")
    if ($log.Count -ne 1) { throw 'Expected exactly one trace from the creation process.' }
    # StartupTrace intentionally redacts free-form native messages. Use the
    # structured category, code, severity, PID, session and sequence instead.
    # The exact fault configuration and retained/written generations are
    # independently asserted by the native report above.
    $cleanupEvents=@(foreach($line in Get-Content -LiteralPath $log[0].FullName) {
        if($line -cmatch '^\d{4}-\d{2}-\d{2} [^;]+; seq=(?<seq>\d+); elapsed=\d+; delta=\d+; PID=(?<pid>\d+); TID=\d+; session_id=(?<session>[0-9A-Fa-f-]+); level=(?<level>warning|info); category=recovery; code=R137; message=') {
            [pscustomobject]@{ sequence=[long]$Matches.seq; pid=[int]$Matches.pid; session=$Matches.session; level=$Matches.level }
        }
    })
    $postponed=@($cleanupEvents | Where-Object level -ceq 'warning')
    $retried=@($cleanupEvents | Where-Object level -ceq 'info')
    if ($postponed.Count -lt 1 -or $retried.Count -ne 1 -or
        @($cleanupEvents | Where-Object { $_.pid -ne $childPid -or $_.session -cne $retried[0].session }).Count -ne 0 -or
        @($postponed | Where-Object { $_.sequence -ge $retried[0].sequence }).Count -ne 0) {
        throw 'Missing ordered cleanup postponement and completion evidence.'
    }
    $snapshot=Join-Path $iso.DataPath 'Recovery\Recovery.fb2'
    Assert-BookMarker $fixture 'RECOVERY_CLEANUP_A'; Assert-BookMarker $snapshot 'RECOVERY_CLEANUP_B'
    $originalHash=(Get-FileHash -LiteralPath $fixture).Hash; $snapshotHash=(Get-FileHash -LiteralPath $snapshot).Hash
    $env:FBE_NEXT_TEST_SCENARIO='recovery-cleanup-verify'
    $restart=Join-Path $iso.Root 'restart.txt'
    $p=Start-Process $iso.Exe -WorkingDirectory $iso.Runtime -WindowStyle Hidden -ArgumentList @('--portable','-b',('"'+$restart+'"')) -PassThru
    $code=Wait-IsolatedFbeProcess -Process $p -Isolation $iso -Scenario $env:FBE_NEXT_TEST_SCENARIO -Report $restart -TimeoutSeconds 90
    $verify=(Get-Content -LiteralPath $restart -Raw).Trim()
    if ($code -ne 0 -or $verify -cne 'latest=1 identity=1 save_as=1 dirty=1 retained=1' -or
        (Get-FileHash -LiteralPath $fixture).Hash -cne $originalHash -or (Get-FileHash -LiteralPath $snapshot).Hash -cne $snapshotHash) { throw "Restart failed (exit=$code): $verify" }
    Assert-BookMarker $fixture 'RECOVERY_CLEANUP_A'; Assert-BookMarker $snapshot 'RECOVERY_CLEANUP_B'
    Write-Output "PASS $LockKind/$WriteMode original=$originalHash snapshot=$snapshotHash $verify"
    $passed=$true
} finally {
    Remove-Item Env:FBE_NEXT_TRACE,Env:FBE_NEXT_TEST_MODE,Env:FBE_NEXT_TEST_SCENARIO,Env:FBE_NEXT_TEST_RECOVERY_CLEANUP_LOCK,Env:FBE_NEXT_TEST_RECOVERY_CLEANUP_WRITE -ErrorAction SilentlyContinue
    Complete-IsolatedFbeRuntime -Isolation $iso -Passed $passed -KeepArtifacts
}
