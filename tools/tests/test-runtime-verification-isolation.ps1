[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
function Require([string]$Path, [string]$Pattern, [string]$Message) {
    $text = Get-Content -LiteralPath (Join-Path $root $Path) -Raw
    if ($text -notmatch $Pattern) { throw $Message }
}

Require 'tools\tests\RuntimeTestIsolation.ps1' 'fr-.*NewGuid' 'Isolated runtime must use a short unique disposable root.'
Require 'tools\tests\RuntimeTestIsolation.ps1' 'DataPath=\$dataName' 'Each isolated runtime must use a unique DataPath.'
Require 'tools\tests\RuntimeTestIsolation.ps1' 'WaitForExit\(\$TimeoutSeconds \* 1000\)' 'Waiting for the launched child must have a deadline.'
Require 'tools\tests\RuntimeTestIsolation.ps1' 'Runtime failure artifacts' 'Failures must retain and report disposable-runtime artifacts.'
Require 'tools\tests\test-fbe-archive-mru-runtime.ps1' 'Assert-MruRestart' 'MRU restart result must be checked field by field.'
Require 'tools\tests\test-fbe-archive-mru-runtime.ps1' 'empty' 'MRU diagnostics must retain the informational empty field.'
Require 'tools\tests\test-fbe-archive-runtime.ps1' 'Set-IsolatedRuntimeStage' 'Recovery scenarios must write a progress marker.'
Require 'tools\tests\test-fbe-archive-runtime.ps1' 'Recovery\.fb2' 'Recovery runtime must assert snapshot creation and cleanup.'
Require 'src\fbe\mainfrm.cpp' 'archive-recovery-verify.*archive-recovery-external-verify.*normal-recovery-verify.*&& U::MessageBox' 'Recovery verification scenarios must bypass the modal recovery prompt.'
Require 'tools\tests\test-fbe-document-tree-window-runtime.ps1' 'tree-window\.log' 'Tree failure report must use a CI-exported diagnostics extension.'
Require 'tools\tests\test-fbe-document-tree-window-runtime.ps1' 'Set-IsolatedRuntimeStage' 'Tree runtime must identify the failed deployment mode.'
$gate = Get-Content -LiteralPath (Join-Path $root 'tools\build\verify-release.ps1') -Raw
if($gate -notmatch 'test-fbe-document-tree-selection-contract\.ps1' -or
   $gate -notmatch '(?s)foreach \(\$treeMode in @\(''portable'', ''installed''\)\) \{[^}]*test-fbe-document-tree-window-runtime\.ps1[^}]*-Mode \$treeMode[^}]*test-fbe-document-tree-opening-runtime\.ps1[^}]*-Modes \$treeMode') {
    throw 'Release verification must run the tree contract and both tree runtime tests in both deployment modes.'
}
Require 'tools\tests\test-fbe-editor-view-lifecycle-runtime.ps1' 'Wait-IsolatedFbeProcess' 'View lifecycle must reap its timed-out process before cleanup.'
Require 'tools\tests\test-fbe-editor-view-lifecycle-runtime.ps1' 'New-IsolatedFbeSettingsSeed' 'View lifecycle must use a fresh settings seed.'
Require 'tools\tests\test-fbe-editor-view-lifecycle-runtime.ps1' 'FBE_NEXT_TEST_STARTUP_BREADCRUMB' 'View lifecycle must retain startup phase diagnostics.'

. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
# Exercise the real process bookkeeping without opening a GUI or modifying FBE.
$waitScratch = New-IsolatedFbeScratchDirectory -Name 'controlled-wait'
$waitRoot = $waitScratch.Root
$pwsh = (Get-Process -Id $PID).Path
$waitIsolation = [pscustomobject]@{Root=$waitRoot;Runtime=$waitRoot;Exe=$pwsh;DataPath=$waitRoot;StagePath=(Join-Path $waitRoot 'stage.txt')}
$waitReport = Join-Path $waitRoot 'report.txt'
$child = $null
try {
    $child = Start-Process $pwsh -ArgumentList '-NoProfile -Command "Start-Sleep -Seconds 30"' -WindowStyle Hidden -PassThru
    $timeoutObserved = $false
    try {
        $null = Wait-IsolatedFbeProcess -Process $child -Isolation $waitIsolation -Scenario 'controlled-wait-timeout' -Report $waitReport -TimeoutSeconds 1
    } catch {
        if ($_.Exception.Message -notlike "FBE runtime scenario 'controlled-wait-timeout' timed out after 1 seconds.*") { throw }
        if ($_.Exception.Message -notlike '*report_exists=False*') { throw 'Timeout omitted report diagnostics.' }
        $timeoutObserved = $true
    }
    $child.Refresh()
    if (!$timeoutObserved -or !$child.HasExited) { throw 'Timeout must fail and reap the child before runtime cleanup.' }
    $child.Dispose()

    $stdout = Join-Path $waitRoot 'redirect.stdout'
    $stderr = Join-Path $waitRoot 'redirect.stderr'
    $child = Start-Process $pwsh -ArgumentList '-NoProfile -Command "Start-Sleep -Seconds 30"' -WindowStyle Hidden -PassThru `
        -RedirectStandardOutput $stdout -RedirectStandardError $stderr
    $redirectedTimeoutObserved = $false
    try {
        $null = Wait-IsolatedFbeProcess -Process $child -Isolation $waitIsolation -Scenario 'redirected-timeout' -Report $stdout -TimeoutSeconds 1
    } catch {
        if ($_.Exception.Message -notlike "FBE runtime scenario 'redirected-timeout' timed out after 1 seconds.*") { throw }
        if ($_.Exception.Message -notlike '*command_line=*') { throw 'Redirected timeout omitted command-line diagnostics.' }
        $redirectedTimeoutObserved = $true
    }
    $child.Refresh()
    if (!$redirectedTimeoutObserved -or !$child.HasExited) { throw 'Redirected timeout must fail and reap the child before cleanup.' }
    $child.Dispose()
    Complete-IsolatedFbeRuntime -Isolation $waitIsolation -Passed $true
    if (Test-Path $waitRoot) { throw 'Reaped child prevented disposable cleanup.' }

    $child = Start-Process $pwsh -ArgumentList '-NoProfile -Command "exit 7"' -WindowStyle Hidden -PassThru
    $code = Wait-IsolatedFbeProcess -Process $child -Isolation $waitIsolation -Scenario 'controlled-nonzero-exit' -Report $waitReport -TimeoutSeconds 10
    if ($code -ne 7) { throw 'Nonzero child exit was hidden.' }
} finally {
    if ($child) {
        try { $null = Stop-IsolatedRuntimeProcess $child } finally { $child.Dispose() }
    }
}
$savedArtifacts = $env:FBE_RUNTIME_FAILURE_ARTIFACTS
$testArtifacts = Join-Path $root ('build\isolation-test-' + [guid]::NewGuid().ToString('N'))
try {
    $fixtureSource = Join-Path $testArtifacts 'source'
    New-Item -ItemType Directory -Path $fixtureSource -Force | Out-Null
    Set-Content -LiteralPath (Join-Path $fixtureSource 'FBE.exe') -Value 'fixture'
    New-Item -ItemType Directory -Path (Join-Path $fixtureSource 'Resources') | Out-Null
    Set-Content -LiteralPath (Join-Path $fixtureSource 'Resources\payload.xml') -Value 'bundled'
    Set-Content -LiteralPath (Join-Path $fixtureSource 'Resources\debug.pdb') -Value 'not needed for runtime'
    $before = @(Get-ChildItem -LiteralPath ([IO.Path]::GetTempPath()) -Directory -Filter 'fr-*' | Select-Object -ExpandProperty FullName)
    $creationFailed = $false
    try { New-IsolatedFbeRuntime -FbeExe (Join-Path $fixtureSource 'FBE.exe') -Name 'invalid|name' | Out-Null } catch { $creationFailed = $true }
    $newRoots = @(Get-ChildItem -LiteralPath ([IO.Path]::GetTempPath()) -Directory -Filter 'fr-*' | Where-Object { $_.FullName -notin $before })
    if (!$creationFailed -or $newRoots.Count) { throw 'A failed runtime creation must remove its partial copy.' }
    $env:FBE_RUNTIME_FAILURE_ARTIFACTS = $testArtifacts
    Set-Content -LiteralPath (Join-Path $fixtureSource 'Resources\changed.xml') -Value 'original'
    $dedup = New-IsolatedFbeRuntime -FbeExe (Join-Path $fixtureSource 'FBE.exe') -Name 'dedup-preserve'
    try {
        Set-Content -LiteralPath (Join-Path $dedup.Root 'Resources\changed.xml') -Value 'modified evidence'
        Set-Content -LiteralPath (Join-Path $dedup.Root 'fixture.fb2') -Value 'unique fixture'
        Complete-IsolatedFbeRuntime -Isolation $dedup -Passed $false -PreserveContents
        $dedupArtifacts = Join-Path $testArtifacts (Split-Path -Leaf $dedup.Root)
        if ((Test-Path -LiteralPath (Join-Path $dedupArtifacts 'Resources\payload.xml')) -or
            !(Test-Path -LiteralPath (Join-Path $dedupArtifacts 'Resources\changed.xml')) -or
            !(Test-Path -LiteralPath (Join-Path $dedupArtifacts 'fixture.fb2')) -or
            ([IO.File]::ReadAllText((Join-Path $dedupArtifacts 'Resources\changed.xml')) -notmatch 'modified evidence')) {
            throw 'PreserveContents must omit unchanged runtime resources and retain modified evidence and fixtures.'
        }
    } finally {
        if (Test-Path -LiteralPath $dedup.Root) { Complete-IsolatedFbeRuntime -Isolation $dedup -Passed $true }
    }
    $savedProcessPath = [Environment]::GetEnvironmentVariable('Path', 'Process')
    try {
        foreach ($restrictedPath in @($false, $true)) {
            # cmd searches PATH for bare command names. The release gate may
            # run with a different PATH, so use the system binary explicitly.
            if ($restrictedPath) {
                [Environment]::SetEnvironmentVariable('Path', (Join-Path $testArtifacts 'no-path'), 'Process')
                function Get-CimInstance { throw 'controlled CIM denial' }
            }
            $owned = New-IsolatedFbeScratchDirectory -Name 'owned-process'
            $ownedExe = Join-Path $owned.Root 'owned-ping.exe'
            Copy-Item -LiteralPath (Join-Path $env:SystemRoot 'System32\ping.exe') -Destination $ownedExe
            $children = [Collections.Generic.List[Diagnostics.Process]]::new()
            try {
                foreach ($number in 1..2) {
                    $children.Add((Start-Process -FilePath $ownedExe -ArgumentList '-n 30 127.0.0.1' -WindowStyle Hidden -PassThru))
                }
                $detected = $false
                for ($i = 0; $i -lt 30 -and -not $detected; $i++) { $detected = @(Get-IsolatedRuntimeProcesses $owned -AllowFallback | Where-Object { $_.ProcessId -in $children.Id }).Count -eq $children.Count; if (-not $detected) { Start-Sleep -Milliseconds 100 } }
                if (-not $detected) { throw "The isolated non-FBE children were not both detected; restricted_path=$restrictedPath." }
                $reported = $false
                try { Complete-IsolatedFbeRuntime -Isolation $owned -Passed $true } catch { $reported = $_.Exception.Message -like 'Disposable runtime leaked process(es):*' }
                if (-not $reported -or (Test-Path -LiteralPath $owned.Root)) { throw 'Forced cleanup must still report a leak and remove the runtime.' }
                $log = Join-Path (Join-Path $testArtifacts (Split-Path -Leaf $owned.Root)) 'process-lifecycle.log'
                $observations = @(Get-Content -LiteralPath $log | ConvertFrom-Json)
                foreach ($ownedChild in $children) {
                    $ownedChild.Refresh()
                    $entry = @($observations | Where-Object { $_.process.ProcessId -eq $ownedChild.Id -and $_.before -eq 'running' -and $_.after -eq 'terminated' })
                    if (-not $ownedChild.HasExited -or $entry.Count -ne 1) { throw 'Each isolated child must be stopped and recorded.' }
                }
            } finally {
                foreach ($ownedChild in $children) {
                    try { $null = Stop-IsolatedRuntimeProcess $ownedChild } finally { $ownedChild.Dispose() }
                }
                if (Test-Path -LiteralPath $owned.Root) { Complete-IsolatedFbeRuntime -Isolation $owned -Passed $true }
                if ($restrictedPath) { Remove-Item Function:Get-CimInstance -Force }
            }
        }
    } finally { [Environment]::SetEnvironmentVariable('Path', $savedProcessPath, 'Process') }
    foreach ($scenario in @('already-exited', 'exit-during-enumeration')) {
        $finished = New-IsolatedFbeScratchDirectory -Name $scenario
        $finishedExe = Join-Path $finished.Root 'finished-ping.exe'
        Copy-Item -LiteralPath (Join-Path $env:SystemRoot 'System32\ping.exe') -Destination $finishedExe
        $finishedChild = Start-Process -FilePath $finishedExe -ArgumentList '-n 3 127.0.0.1' -WindowStyle Hidden -PassThru
        try {
            $finishedSnapshot = [pscustomobject]@{
                ProcessId = $finishedChild.Id; Name = 'finished-ping.exe'; ExecutablePath = $finishedExe
                CreationDate = $finishedChild.StartTime; ParentProcessId = $PID; CommandLine = "$finishedExe -n 3 127.0.0.1"
            }
            if ($scenario -eq 'already-exited' -and -not $finishedChild.WaitForExit(10000)) { throw 'Natural exit timed out.' }
            function Get-CimInstance {
                $finishedSnapshot
                # Return the old snapshot even on the second enumeration. The
                # process exits naturally before cleanup can act on that row.
                if (-not $finishedChild.WaitForExit(10000)) { throw 'Natural exit timed out.' }
            }
            try { Complete-IsolatedFbeRuntime -Isolation $finished -Passed $true -KeepArtifacts }
            finally { Remove-Item Function:Get-CimInstance -Force }
            $log = Join-Path (Join-Path $testArtifacts (Split-Path -Leaf $finished.Root)) 'process-lifecycle.log'
            $observations = @(Get-Content -LiteralPath $log | ConvertFrom-Json)
            if ((Test-Path -LiteralPath $finished.Root) -or $finishedChild.ExitCode -ne 0 -or
                $observations.Count -ne 2 -or @( $observations | Where-Object after -NotIn @('exited', 'gone') ).Count) {
                throw "A stale CIM snapshot must not fail successful cleanup: $scenario."
            }
        } finally {
            try { $null = Stop-IsolatedRuntimeProcess $finishedChild } finally { $finishedChild.Dispose() }
            if (Test-Path -LiteralPath $finished.Root) { Complete-IsolatedFbeRuntime -Isolation $finished -Passed $true }
        }
    }
    $bounded = New-IsolatedFbeScratchDirectory -Name 'bounded'
    New-Item -ItemType Directory -Path (Join-Path $bounded.Root 'nested') | Out-Null
    Set-Content -LiteralPath (Join-Path $bounded.Root 'nested\evidence.txt') -Value 'diagnostic'
    [IO.File]::WriteAllText((Join-Path $bounded.Root 'nested\probe.stderr'), 'stderr evidence')
    [IO.File]::WriteAllText((Join-Path $bounded.Root 'nested\probe.stdout'), 'stdout evidence')
    Set-Content -LiteralPath (Join-Path $bounded.Root 'nested\runtime.dll') -Value 'binary'
    $large = [IO.File]::OpenWrite((Join-Path $bounded.Root 'nested\huge.xml'))
    try { $large.SetLength(6MB) } finally { $large.Dispose() }
    for ($i = 0; $i -lt 5; $i++) { $part = [IO.File]::OpenWrite((Join-Path $bounded.Root "nested\part-$i.xml")); try { $part.SetLength(5MB) } finally { $part.Dispose() } }
    Complete-IsolatedFbeRuntime -Isolation $bounded -Passed $false -PreserveContents
    $boundedArtifacts = Join-Path $testArtifacts (Split-Path -Leaf $bounded.Root)
    if ([IO.File]::ReadAllText((Join-Path $boundedArtifacts 'nested\probe.stderr')) -cne 'stderr evidence' -or
        [IO.File]::ReadAllText((Join-Path $boundedArtifacts 'nested\probe.stdout')) -cne 'stdout evidence') { throw 'Standard output and error evidence must be preserved on failure.' }
    if ((Test-Path $bounded.Root) -or !(Test-Path (Join-Path $boundedArtifacts 'nested\evidence.txt')) -or (Test-Path (Join-Path $boundedArtifacts 'nested\runtime.dll')) -or (Test-Path (Join-Path $boundedArtifacts 'nested\huge.xml'))) { throw 'Failure evidence must retain small diagnostics without binaries or oversized files.' }
    $summary = Get-Content -LiteralPath (Join-Path $boundedArtifacts 'artifact-summary.txt') -Raw
    if ($summary -notmatch '(?m)^skipped=([2-9]|[1-9][0-9]+)\r?$' -or $summary -notmatch '(?m)^bytes=(\d+)\r?$' -or [long]$Matches[1] -gt 20MB) { throw 'The artifact summary must report omitted files and enforce the total size limit.' }
    $dumpProbe = New-IsolatedFbeScratchDirectory -Name 'oversized-dump'
    $dumpPath = Join-Path $dumpProbe.Root 'critical.dmp'
    $dump = [IO.File]::OpenWrite($dumpPath)
    try { $dump.SetLength(21MB) } finally { $dump.Dispose() }
    $rejected = $false
    try {
        Complete-IsolatedFbeRuntime -Isolation $dumpProbe -Passed $false -PreserveContents
    } catch {
        $rejected = $_.Exception.Message -like 'Required fixture or crash dump exceeds the evidence budget*' -and
            $_.Exception.Data['FbeRetainedRuntime'] -eq $dumpProbe.Root -and
            $_.Exception.Data['FbeOversizedArtifact'] -eq $dumpPath
    }
    if (!$rejected -or !(Test-Path -LiteralPath $dumpPath)) { throw 'An oversized crash dump must retain the marked profile for explicit recovery.' }
    Remove-Item -LiteralPath $dumpPath -Force
    Complete-IsolatedFbeRuntime -Isolation $dumpProbe -Passed $true
    Set-Content -LiteralPath (Join-Path $fixtureSource 'main.js') -Value 'unchanged runtime asset'
    $kept = New-IsolatedFbeRuntime -FbeExe (Join-Path $fixtureSource 'FBE.exe') -Name 'kept'
    if (!(Test-Path -LiteralPath (Join-Path $kept.Root 'Resources\payload.xml')) -or
        (Test-Path -LiteralPath (Join-Path $kept.Root 'Resources\debug.pdb'))) { throw 'Runtime copy must include required nested resources and exclude debug symbols.' }
    Set-Content -LiteralPath (Join-Path $kept.Root 'report.txt') -Value 'unique evidence'
    Complete-IsolatedFbeRuntime -Isolation $kept -Passed $true -KeepArtifacts
    $keptArtifacts = Join-Path $testArtifacts (Split-Path -Leaf $kept.Root)
    if ((Test-Path -LiteralPath $kept.Root) -or !(Test-Path -LiteralPath (Join-Path $keptArtifacts 'report.txt')) -or
        (Test-Path -LiteralPath (Join-Path $keptArtifacts 'FBE.exe')) -or (Test-Path -LiteralPath (Join-Path $keptArtifacts 'main.js'))) {
        throw 'KeepArtifacts must save bounded unique evidence and remove the runtime copy.'
    }
    $ready = Join-Path $testArtifacts 'child-ready.txt'
    $helper = (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1').Replace("'", "''")
    $exe = (Join-Path $fixtureSource 'FBE.exe').Replace("'", "''")
    $readyQuoted = $ready.Replace("'", "''")
    $command = ". '$helper'; `$iso = New-IsolatedFbeRuntime -FbeExe '$exe' -Name interrupted; Set-Content -LiteralPath (Join-Path `$iso.Root 'test-stage.txt') -Value 'interrupted'; [IO.File]::WriteAllText('$readyQuoted', `$iso.Root); Start-Sleep -Seconds 60"
    $encoded = [Convert]::ToBase64String([Text.Encoding]::Unicode.GetBytes($command))
    $child = Start-Process $pwsh -ArgumentList "-NoProfile -EncodedCommand $encoded" -WindowStyle Hidden -PassThru
    try {
        for ($i = 0; $i -lt 100 -and !(Test-Path -LiteralPath $ready) -and !$child.HasExited; $i++) { Start-Sleep -Milliseconds 100 }
        if (!(Test-Path -LiteralPath $ready)) { throw 'Child did not create its test runtime.' }
        $orphan = [IO.File]::ReadAllText($ready)
        Remove-AbandonedIsolatedFbeRuntimes
        if (!(Test-Path -LiteralPath $orphan)) { throw 'A live owner must protect its runtime.' }
        Stop-Process -Id $child.Id -Force
        $child.WaitForExit()
        Remove-AbandonedIsolatedFbeRuntimes
        $orphanArtifacts = Join-Path $testArtifacts (Split-Path -Leaf $orphan)
        if ((Test-Path -LiteralPath $orphan) -or !(Test-Path -LiteralPath (Join-Path $orphanArtifacts 'test-stage.txt'))) { throw 'The next cleanup must preserve diagnostics and remove the killed child runtime.' }
    } finally {
        if (!$child.HasExited) { Stop-Process -Id $child.Id -Force -ErrorAction SilentlyContinue; $child.WaitForExit() }
    }
    Remove-Item -LiteralPath $ready -Force
    $command = ". '$helper'; `$iso = New-IsolatedFbeScratchDirectory -Name interrupted-scratch; New-Item -ItemType Directory -Path (Join-Path `$iso.Root 'nested') | Out-Null; Set-Content -LiteralPath (Join-Path `$iso.Root 'nested\evidence.txt') -Value 'evidence'; [IO.File]::WriteAllText('$readyQuoted', `$iso.Root); Start-Sleep -Seconds 60"
    $encoded = [Convert]::ToBase64String([Text.Encoding]::Unicode.GetBytes($command))
    $child = Start-Process $pwsh -ArgumentList "-NoProfile -EncodedCommand $encoded" -WindowStyle Hidden -PassThru
    try {
        for ($i = 0; $i -lt 100 -and !(Test-Path -LiteralPath $ready) -and !$child.HasExited; $i++) { Start-Sleep -Milliseconds 100 }
        if (!(Test-Path -LiteralPath $ready)) { throw 'Child did not create its scratch directory.' }
        $orphan = [IO.File]::ReadAllText($ready)
        Stop-Process -Id $child.Id -Force; $child.WaitForExit()
        Remove-AbandonedIsolatedFbeRuntimes
        $orphanArtifacts = Join-Path $testArtifacts (Split-Path -Leaf $orphan)
        if ((Test-Path -LiteralPath $orphan) -or !(Test-Path -LiteralPath (Join-Path $orphanArtifacts 'nested\evidence.txt'))) { throw 'Interrupted scratch cleanup must preserve nested evidence.' }
    } finally {
        if (!$child.HasExited) { Stop-Process -Id $child.Id -Force -ErrorAction SilentlyContinue; $child.WaitForExit() }
    }
    Remove-Item -LiteralPath $ready -Force
    $command = ". '$helper'; `$iso = New-IsolatedFbeRuntime -FbeExe '$exe' -Name interrupted-runtime; Set-Content -LiteralPath (Join-Path `$iso.Root 'report.txt') -Value 'diagnostic'; [IO.File]::WriteAllText('$readyQuoted', `$iso.Root); Start-Sleep -Seconds 60"
    $encoded = [Convert]::ToBase64String([Text.Encoding]::Unicode.GetBytes($command))
    $child = Start-Process $pwsh -ArgumentList "-NoProfile -EncodedCommand $encoded" -WindowStyle Hidden -PassThru
    try {
        for ($i = 0; $i -lt 100 -and !(Test-Path -LiteralPath $ready) -and !$child.HasExited; $i++) { Start-Sleep -Milliseconds 100 }
        if (!(Test-Path -LiteralPath $ready)) { throw 'Child did not create its runtime payload.' }
        $orphan = [IO.File]::ReadAllText($ready)
        Stop-Process -Id $child.Id -Force; $child.WaitForExit()
        Remove-AbandonedIsolatedFbeRuntimes
        $orphanArtifacts = Join-Path $testArtifacts (Split-Path -Leaf $orphan)
        if ((Test-Path -LiteralPath $orphan) -or !(Test-Path -LiteralPath (Join-Path $orphanArtifacts 'report.txt')) -or (Test-Path -LiteralPath (Join-Path $orphanArtifacts 'Resources\payload.xml'))) { throw 'Interrupted runtime payload must preserve its report without copying bundled resources.' }
    } finally {
        if (!$child.HasExited) { Stop-Process -Id $child.Id -Force -ErrorAction SilentlyContinue; $child.WaitForExit() }
    }
    $waitIsolation = New-IsolatedFbeScratchDirectory -Name 'failure-evidence'
    $waitRoot = $waitIsolation.Root
    $waitIsolation.DataPath = $waitRoot
    Set-Content -LiteralPath (Join-Path $waitRoot 'test-stage.txt') -Value 'failed stage'
    New-Item -ItemType Directory -Path (Join-Path $waitRoot 'Recovery') | Out-Null
    Set-Content -LiteralPath (Join-Path $waitRoot 'Recovery\fixture.fb2') -Value 'recovery'
    New-Item -ItemType Directory -Path (Join-Path $waitRoot 'Diagnostics') | Out-Null
    Set-Content -LiteralPath (Join-Path $waitRoot 'Diagnostics\startup.log') -Value 'startup'
    Complete-IsolatedFbeRuntime -Isolation $waitIsolation -Passed $false
    $saved = Join-Path $testArtifacts (Split-Path -Leaf $waitRoot)
    if ((Test-Path $waitRoot) -or !(Test-Path (Join-Path $saved 'test-stage.txt')) -or !(Test-Path (Join-Path $saved 'Recovery\fixture.fb2')) -or !(Test-Path (Join-Path $saved 'Diagnostics\startup.log'))) { throw 'Failure must save diagnostics and remove the disposable runtime.' }
    $waitIsolation = New-IsolatedFbeScratchDirectory -Name 'invalid-destination'
    $waitRoot = $waitIsolation.Root
    $env:FBE_RUNTIME_FAILURE_ARTIFACTS = Join-Path $waitRoot 'nested'
    $rejected = $false
    try { Complete-IsolatedFbeRuntime -Isolation $waitIsolation -Passed $false } catch { $rejected = $true }
    if (!$rejected -or !(Test-Path $waitRoot)) { throw 'Invalid diagnostics location must leave the runtime intact.' }
    Complete-IsolatedFbeRuntime -Isolation $waitIsolation -Passed $true
    $env:FBE_RUNTIME_FAILURE_ARTIFACTS = $testArtifacts
    $lockedRuntime = New-IsolatedFbeScratchDirectory -Name 'locked-cleanup'
    $lockedPath = Join-Path $lockedRuntime.Root 'locked.txt'
    $lockedMarker = Join-Path $lockedRuntime.Root '.fbe-runtime-owner.json'
    $lock = [IO.File]::Open($lockedPath, [IO.FileMode]::CreateNew, [IO.FileAccess]::Write, [IO.FileShare]::None)
    try {
        $rejected = $false
        try { Complete-IsolatedFbeRuntime -Isolation $lockedRuntime -Passed $true } catch { $rejected = $true }
        if (!$rejected -or !(Test-Path -LiteralPath $lockedMarker -PathType Leaf)) {
            throw 'A partial cleanup must preserve the marker of an owned, locked runtime.'
        }
    } finally {
        $lock.Dispose()
        if (Test-Path -LiteralPath $lockedMarker -PathType Leaf) {
            Complete-IsolatedFbeRuntime -Isolation $lockedRuntime -Passed $true
        }
    }
    if (Test-Path -LiteralPath $lockedRuntime.Root) { throw 'Cleanup did not succeed after unlocking the payload.' }
    $unownedRoot = Join-Path ([IO.Path]::GetTempPath()) ('fr-' + [guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory -Path $unownedRoot | Out-Null
    try {
        $unowned = [pscustomobject]@{ Root=$unownedRoot; DataPath=$unownedRoot; Exe=$pwsh }
        $rejected = $false
        try { Complete-IsolatedFbeRuntime -Isolation $unowned -Passed $true } catch { $rejected = $_.Exception.Message -like '*unowned runtime*' }
        if (!$rejected -or !(Test-Path -LiteralPath $unownedRoot)) { throw 'An unowned fr directory must never be removed.' }
    } finally { Remove-Item -LiteralPath $unownedRoot -Recurse -Force }
    $rejected = $false
    try { Assert-IsolatedFbeFreeSpace -RequiredBytes ([long]::MaxValue) } catch { $rejected = $_.Exception.Message -like 'Insufficient temporary disk space:*' }
    if (!$rejected) { throw 'The free-space guard did not reject an impossible allocation.' }
    Assert-IsolatedFbeFreeSpace -Path $testArtifacts -RequiredBytes 0
    $rejected = $false
    try { Assert-IsolatedFbeFreeSpace -Path $testArtifacts -RequiredBytes ([long]::MaxValue) } catch { $rejected = $_.Exception.Message.Contains([IO.Path]::GetFullPath($testArtifacts)) }
    if (!$rejected) { throw 'The free-space guard did not reject an impossible allocation on the evidence volume.' }
    Assert-IsolatedFbeEvidenceBudget -ExistingBytes 0
    $rejected = $false
    try { Assert-IsolatedFbeEvidenceBudget -ExistingBytes 2GB } catch { $rejected = $_.Exception.Message -eq 'Evidence budget is full.' }
    if (!$rejected) { throw 'The evidence budget did not reject an overfull artifact directory.' }
    $linked = New-IsolatedFbeScratchDirectory -Name 'linked-runtime'
    $linkTarget = Join-Path $testArtifacts 'junction-target'
    New-Item -ItemType Directory -Path $linkTarget | Out-Null
    Set-Content -LiteralPath (Join-Path $linkTarget 'user.txt') -Value 'must remain'
    $junction = Join-Path $linked.Root 'junction'
    New-Item -ItemType Junction -Path $junction -Target $linkTarget -ErrorAction Stop | Out-Null
    try {
        $rejected = $false
        try { Complete-IsolatedFbeRuntime -Isolation $linked -Passed $true } catch { $rejected = $_.Exception.Message -like '*reparse point*' }
        if (!$rejected -or !(Test-Path -LiteralPath (Join-Path $linkTarget 'user.txt'))) { throw 'A linked runtime must remain untouched.' }
    } finally {
        [IO.Directory]::Delete($junction)
        Complete-IsolatedFbeRuntime -Isolation $linked -Passed $true
    }
    $externalProcess = New-IsolatedFbeScratchDirectory -Name 'external-helper'
    $externalExe = Join-Path $testArtifacts 'FBE.exe'
    Copy-Item -LiteralPath (Join-Path $env:SystemRoot 'System32\ping.exe') -Destination $externalExe
    $externalChild = Start-Process -FilePath $externalExe -ArgumentList '-n 30 127.0.0.1' -WindowStyle Hidden -PassThru
    try {
        $externalHash = (Get-FileHash -LiteralPath $externalExe).Hash
        foreach ($scenario in @('no-cim', 'reused-pid', 'external-descendant')) {
            switch ($scenario) {
                'no-cim' { function Get-CimInstance { throw 'controlled CIM denial' } }
                'reused-pid' {
                    $oldCreation = $externalChild.StartTime.AddSeconds(-1)
                    function Get-CimInstance {
                        [pscustomobject]@{ ProcessId = $externalChild.Id; Name = 'FBE.exe'; ExecutablePath = $externalProcess.Exe
                            CreationDate = $oldCreation; ParentProcessId = $PID; CommandLine = $externalProcess.Exe }
                    }
                }
                'external-descendant' {
                    $childStart = $externalChild.StartTime
                    $parent = [pscustomobject]@{ ProcessId = $PID; StartTicks = $childStart.AddSeconds(-1).ToUniversalTime().Ticks; ExitTicks = $childStart.AddSeconds(1).ToUniversalTime().Ticks }
                    $externalProcess | Add-Member -NotePropertyName LaunchedProcesses -NotePropertyValue @($parent)
                    function Get-CimInstance {
                        [pscustomobject]@{ ProcessId = $externalChild.Id; Name = 'outside.exe'; ExecutablePath = $externalExe
                            CreationDate = $childStart; ParentProcessId = $PID; CommandLine = $null }
                    }
                }
            }
            try {
                $rejected = $false
                try { Complete-IsolatedFbeRuntime -Isolation $externalProcess -Passed $true } catch { $rejected = $_.Exception.Message -like '*Cannot verify isolated process*' }
                if (!$rejected -or $externalChild.WaitForExit(0) -or !(Test-Path -LiteralPath $externalProcess.Root)) { throw "An unverified process must survive cleanup: $scenario." }
                $evidence = Join-Path (Join-Path $testArtifacts (Split-Path -Leaf $externalProcess.Root)) 'process-lifecycle.log'
                if (-not (Test-Path -LiteralPath $evidence)) { throw 'Unverified process diagnostics must be preserved.' }
            } finally { Remove-Item Function:Get-CimInstance -Force }
            # Each case uses its own evidence directory, as a real test run does.
            $externalProcess.PSObject.Properties.Remove('LaunchedProcesses')
            Complete-IsolatedFbeRuntime -Isolation $externalProcess -Passed $true
            if ($scenario -ne 'external-descendant') { $externalProcess = New-IsolatedFbeScratchDirectory -Name 'external-helper' }
        }
        if ($externalHash -cne (Get-FileHash -LiteralPath $externalExe).Hash) { throw 'Cleanup changed a file outside the disposable runtime.' }
    } finally {
        try { $null = Stop-IsolatedRuntimeProcess $externalChild } finally { $externalChild.Dispose() }
        if (Test-Path -LiteralPath $externalProcess.Root) { Complete-IsolatedFbeRuntime -Isolation $externalProcess -Passed $true }
    }
    $unknownProcesses = New-IsolatedFbeScratchDirectory -Name 'unavailable-process-list'
    function Get-CimInstance { throw 'controlled process enumeration failure' }
    function Get-Process {
        param([int]$Id)
        if ($PSBoundParameters.ContainsKey('Id')) { Microsoft.PowerShell.Management\Get-Process -Id $Id }
        else { throw 'controlled fallback enumeration failure' }
    }
    try {
        $rejected = $false
        try { Complete-IsolatedFbeRuntime -Isolation $unknownProcesses -Passed $true } catch { $rejected = $_.Exception.Message -like '*controlled fallback enumeration failure*' }
        if (!$rejected -or !(Test-Path -LiteralPath $unknownProcesses.Root)) { throw 'An unavailable process list must retain the runtime.' }
    } finally {
        Remove-Item Function:Get-Process -Force
        Remove-Item Function:Get-CimInstance -Force
        Complete-IsolatedFbeRuntime -Isolation $unknownProcesses -Passed $true
    }
} finally {
    $env:FBE_RUNTIME_FAILURE_ARTIFACTS = $savedArtifacts
    if (Test-Path $waitRoot) { Remove-Item -LiteralPath $waitRoot -Recurse -Force }
    if (Test-Path $testArtifacts) { Remove-Item -LiteralPath $testArtifacts -Recurse -Force }
}
Write-Host 'Runtime verification isolation contract and controlled timeout/nonzero-exit regressions passed.'
