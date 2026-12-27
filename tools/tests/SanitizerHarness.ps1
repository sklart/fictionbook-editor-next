# Shared finding classification used by the runner and its deliberately failing self-test.
Set-StrictMode -Version Latest
function Import-SanitizerProcessMonitor {
    if ('SanitizerProcessMonitor' -as [type]) { return }
    Add-Type -Path (Join-Path $PSScriptRoot 'SanitizerProcessMonitor.cs')
}
function Complete-SanitizerStack {
    param([string[]]$Logs, [string]$Executable, [switch]$Force)
    $symbolizer=Join-Path (Split-Path -Parent $Executable) 'llvm-symbolizer.exe'
    if(-not (Test-Path -LiteralPath $symbolizer)) { return }
    $root=(Resolve-Path (Join-Path $PSScriptRoot '../..')).Path.TrimEnd('\')+'\'
    foreach($log in $Logs) {
        $raw=Get-Content -Raw -LiteralPath $log
        # The MSVC in-process symbolizer connection can close after the first
        # stack. Resolve retained module offsets directly, keeping the raw log.
        if(-not $Force -and $raw -notmatch "Can't (read from|write to) symbolizer") { continue }
        $frames=@([regex]::Matches($raw,'\((?<module>[^\r\n]+)\+0x(?<offset>[0-9a-fA-F]+)\)') |
            Where-Object { $_.Groups['module'].Value.StartsWith($root,[StringComparison]::OrdinalIgnoreCase) -and $_.Groups['module'].Value -notmatch 'clang_rt\.asan' } |
            ForEach-Object { [pscustomobject]@{module=$_.Groups['module'].Value;offset=('0x'+$_.Groups['offset'].Value)} })
        $resolved=@(foreach($group in ($frames | Group-Object module)) {
            if(-not (Test-Path -LiteralPath $group.Name)) { continue }
            $addresses=@($group.Group.offset | Select-Object -Unique)
            "Module: $($group.Name)"
            $lines=@(& $symbolizer --no-inlines --addresses ("--obj="+$group.Name) @addresses 2>&1)
            if($LASTEXITCODE -ne 0) {
                $lines | Set-Content -LiteralPath ($log+'.symbolizer-failure.log') -Encoding utf8
                throw "Offline ASan symbolization failed: $($group.Name)"
            }
            $lines
        })
        if($resolved.Count) {
            $path=$log+'.symbolized.log'
            $resolved | Set-Content -LiteralPath $path -Encoding utf8
            $path
        }
    }
}
function Get-FbeObservedEpubRefusal {
    param([string]$CaseName, [int]$WorkerExit, [object[]]$Children)
    # The first two cases launch a CLI which relays its isolated worker's exit.
    $expected = switch -Regex ($CaseName) {
        '^release\.epub-diagnostic-copies\.1$'       { 4; break }
        '^release\.prerelease-epub-import\.1$'     { 26; break }
        '^release\.fbe-batch-conversion-runtime\.1$' { 1; break }
        default { 0 }
    }
    $refusals = @($Children | Where-Object {
        $_.ExitCode -eq 5 -and $_.Name -ieq 'FBEConvertCLI.exe' -and $_.Instrumented
    })
    $confirmed = $expected -gt 0 -and $WorkerExit -eq 0 -and $refusals.Count -eq $expected
    [pscustomobject]@{
        expected = $expected
        confirmed = $confirmed
        processes = if ($confirmed) { @($refusals | ForEach-Object Id) } else { @() }
    }
}

function Get-FbeObservedRecoveryExits {
    param([string]$CaseName, [int]$WorkerExit, [object[]]$Children, [string]$Stdout)
    $expected = [ordered]@{}
    if ($CaseName -match '^release\.fbe-recovery-runtime\.[1-5]$') {
        $expected['recovery-create-killed'] = [uint32]::MaxValue
        if ($CaseName.EndsWith('.5')) { $expected['recovery-missing-snapshot'] = 1 }
    }
    $processes = @(if ($WorkerExit -eq 0) {
        foreach ($receipt in $expected.GetEnumerator()) {
            $markers = @(Select-String -LiteralPath $Stdout -Pattern ('^' + $receipt.Key + '-pid=([1-9][0-9]{0,9})$'))
            if ($markers.Count -ne 1) { continue }
            $childId = [uint32]0
            if (![uint32]::TryParse($markers[0].Matches[0].Groups[1].Value, [ref]$childId)) { continue }
            $matched = @($Children | Where-Object {
                $_.Id -eq $childId -and $_.Name -ieq 'FBE.exe' -and $_.Instrumented -and $_.ExitCode -eq $receipt.Value
            })
            if ($matched.Count -eq 1) { $childId }
        }
    })
    $confirmed = $expected.Count -gt 0 -and $processes.Count -eq $expected.Count -and
        @($processes | Select-Object -Unique).Count -eq $expected.Count
    [pscustomobject]@{
        expected = $expected.Count
        confirmed = $confirmed
        processes = if ($confirmed) { $processes } else { @() }
    }
}

function Invoke-SanitizerCase {
    param([Parameter(Mandatory)][string]$Name, [Parameter(Mandatory)][string]$Worker,
        [string[]]$WorkerArguments=@(), [Parameter(Mandatory)][string]$Directory,
        [string]$Executable, [int]$TimeoutSeconds=600, [int[]]$ExpectedChildExitCodes=@(0), [string[]]$NativeNames=@('FBE.exe','FBEConvertCLI.exe','FBV.exe','powershell.exe'), [switch]$OfflineSymbolization, [ValidateSet('Address','Undefined')][string]$Sanitizer='Address',
        [string]$ObservedExecutable)
    Import-SanitizerProcessMonitor
    if($Sanitizer -eq 'Address' -and 3 -in $ExpectedChildExitCodes) { throw 'Exit 3 is reserved for ASan abort and cannot be an expected application exit.' }
    New-Item -ItemType Directory -Force $Directory | Out-Null
    $directoryPath=(Resolve-Path -LiteralPath $Directory).Path
    $repositoryRoot=(Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
    $dumpPrefix=Join-Path $repositoryRoot ('build/asandump-'+[guid]::NewGuid().ToString('N').Substring(0,12))
    $saved=@{}
    foreach($key in @('ASAN_OPTIONS','ASAN_SAVE_DUMPS','UBSAN_OPTIONS','FBE_ASAN_PROCESS_OBSERVER')) { $saved[$key]=[Environment]::GetEnvironmentVariable($key) }
    if(!$ObservedExecutable -and $Sanitizer -eq 'Address' -and $Name -eq 'release.import-epub-fidelity.1') {
        $ObservedExecutable=Join-Path (Split-Path -Parent $Executable) 'FBEConvertCLI.exe'
    }
    $observationToken=if($ObservedExecutable) {
        $ObservedExecutable=[IO.Path]::GetFullPath($ObservedExecutable)
        [Guid]::NewGuid().ToString('N')
    }
    if($Sanitizer -eq 'Address') {
        # MSVC ASan truncates long dump paths; workers may also change their
        # current directory, so use a short absolute path and collect it below.
        if($dumpPrefix.Length -gt 100) { throw 'Repository path is too long for ASan dump output.' }
        New-Item -ItemType Directory -Force (Split-Path -Parent $dumpPrefix) | Out-Null
        $env:ASAN_SAVE_DUMPS=$dumpPrefix+'.dmp'
        $logPrefix=(Join-Path $directoryPath 'asan').Replace('\','/')
        $symbolize=if($OfflineSymbolization) {0} else {1}
        $env:ASAN_OPTIONS="halt_on_error=1:abort_on_error=1:windows_hook_rtl_allocators=1:alloc_dealloc_mismatch=1:symbolize=${symbolize}:symbolize_inline_frames=0:log_path='$logPrefix'"
        $env:UBSAN_OPTIONS=$null
    } else {
        $env:ASAN_OPTIONS=$null; $env:ASAN_SAVE_DUMPS=$null
        $logPrefix=(Join-Path $directoryPath 'ubsan').Replace('\','/')
        $env:UBSAN_OPTIONS="print_stacktrace=1:halt_on_error=1:symbolize=1:log_path='$logPrefix'"
    }
    $monitor=$null; $process=$null; $timedOut=$false
    try {
        # A nested native test can select a different host/target compiler.
        # Permit only telemetry in the selected VC installation and only when
        # its matching compiler/linker was observed in this same job.
        [string[]]$telemetryPaths = @(if ($env:VCToolsInstallDir) {
            foreach ($hostArch in 'HostX64','HostX86') {
                foreach ($targetArch in 'x64','x86') {
                    Join-Path $env:VCToolsInstallDir "bin/$hostArch/$targetArch/VCTIP.EXE"
                }
            }
        })
        $env:FBE_ASAN_PROCESS_OBSERVER=$observationToken
        $monitor=[SanitizerProcessMonitor]::new($telemetryPaths,$Sanitizer,$observationToken,$ObservedExecutable)
        $stdout=Join-Path $directoryPath 'stdout.log'; $stderr=Join-Path $directoryPath 'stderr.log'
        # The suspended worker receives one command line; reject embedded quotes in paths.
        if ($Worker.Contains('"') -or @($WorkerArguments | Where-Object { $_.Contains('"') }).Count) { throw 'Unsupported quote in worker argument.' }
        $arguments=@('-NoProfile','-File',('"'+$Worker+'"'))+@($WorkerArguments | ForEach-Object {'"'+$_+'"'})
        $pwsh=Join-Path $PSHOME 'pwsh.exe'
        $workerId=$monitor.Launch($pwsh, ('"'+$pwsh+'" '+($arguments -join ' ')), $directoryPath, $stdout, $stderr)
        $process=[Diagnostics.Process]::GetProcessById($workerId)
        $deadline=[DateTime]::UtcNow.AddSeconds($TimeoutSeconds)
        while(-not $process.WaitForExit(500)) {
            if([DateTime]::UtcNow -gt $deadline) {
                $timedOut=$true
                & taskkill.exe /PID $process.Id /T /F | Out-Null
                break
            }
        }
        $process.WaitForExit(); $process.Refresh()
        # ASan dump/symbolizer children may outlive the worker. Wait for the
        # entire job and its observed exit statuses within the case budget.
        $remaining=[Math]::Max(0, [int]($deadline-[DateTime]::UtcNow).TotalMilliseconds)
        if(-not $monitor.WaitForCompletion($remaining)) { $timedOut=$true }
        $trace=@($monitor.Snapshot())
        $workerExit=@($trace | Where-Object Id -eq $workerId)[0].ExitCode
        $children=@($trace | Where-Object { $_.Id -ne $workerId -and ($_.Instrumented -or $_.Name -in $NativeNames) })
        # Exit 3 remains an ASan abort unless the batch CLI check proved that
        # exactly this instrumented child completed its cancellation protocol.
        $cancelledBatchId=0
        if($Name -eq 'release.fbe-fb2-operations-runtime.1' -and $workerExit -eq 0) {
            $receipts=@(Select-String -LiteralPath $stdout -Pattern '^fb2-cli-cancelled-pid=([1-9][0-9]*)$')
            if($receipts.Count -eq 1) {
                $cancelledBatchId=[uint32]$receipts[0].Matches[0].Groups[1].Value
            }
        }
        # The worker must also verify the output and diagnostics for each refusal.
        $epubRefusal = Get-FbeObservedEpubRefusal -CaseName $Name -WorkerExit $workerExit -Children $children
        # A Recovery case proves both its intentional termination and any expected
        # refusal by PID, while still treating sanitizer findings as failures.
        $recoveryExits = Get-FbeObservedRecoveryExits -CaseName $Name -WorkerExit $workerExit -Children $children -Stdout $stdout
        $exemptedIds = @($epubRefusal.processes) + @($recoveryExits.processes)
        if ($cancelledBatchId) { $exemptedIds += $cancelledBatchId }
        $ambiguousExemptions = @($trace | Where-Object { $_.Id -in $exemptedIds } |
            Group-Object Id | Where-Object Count -gt 1 | ForEach-Object { [uint32]$_.Name })
        $childFailures=@($children | Where-Object {
            $_.ExitCode -notin $ExpectedChildExitCodes -and
                $_.Id -notin $epubRefusal.processes -and
                $_.Id -notin $recoveryExits.processes -and
                -not ($_.Id -eq $cancelledBatchId -and $_.ExitCode -eq 3 -and $_.Name -eq 'FBE.exe' -and $_.Instrumented)
        })
        $uninstrumented=@($children | Where-Object { $_.Name -in @('FBE.exe','FBEConvertCLI.exe','FBV.exe') -and -not $_.Instrumented })
        $logs=@(Get-ChildItem -LiteralPath $directoryPath -File | Where-Object { $_.Name -like 'asan.*' -or $_.Name -like 'ubsan.*' -or $_.Extension -eq '.log' })
        $pattern=if($Sanitizer -eq 'Address') {'ERROR:\s*(AddressSanitizer|LeakSanitizer)|AddressSanitizer:|AddressSanitizer failed|ASan runtime|Sanitizer CHECK failed|Shadow memory range interleaves'} else {'runtime error:|UndefinedBehaviorSanitizer|(?m)^\s*ubsan\b|Sanitizer CHECK failed'}
        $diagnostics=@($logs | Where-Object { Select-String -LiteralPath $_.FullName -Pattern $pattern -Quiet })
        $completedStacks=if($Sanitizer -eq 'Address') {@(Complete-SanitizerStack -Logs @($diagnostics | ForEach-Object FullName) -Executable $Executable -Force:$OfflineSymbolization)} else {@()}
        if($Sanitizer -eq 'Address' -and (Test-Path -LiteralPath (Split-Path -Parent $dumpPrefix))) {
            foreach($file in @(Get-ChildItem -LiteralPath (Split-Path -Parent $dumpPrefix) -File -Filter ((Split-Path -Leaf $dumpPrefix)+'*.dmp'))) {
                Move-Item -LiteralPath $file.FullName -Destination $directoryPath
            }
        }
        $dumps=@(Get-ChildItem -LiteralPath $directoryPath -File -Filter '*.dmp')
        $missingRefusal = $epubRefusal.expected -gt 0 -and !$epubRefusal.confirmed
        $missingRecoveryExit = $recoveryExits.expected -gt 0 -and !$recoveryExits.confirmed
        $observationError=$monitor.ObservationError
        if($ObservedExecutable) {
            $expectedAcknowledgements=@($trace | Where-Object { $_.Executable -ieq $ObservedExecutable }).Count
            if(!$expectedAcknowledgements -or $monitor.AcknowledgedProcesses -ne $expectedAcknowledgements) {
                if(!$observationError) { $observationError='The ASan process acknowledgement count differs from the observed executable count.' }
            }
        }
        $failure=($null -ne $observationError) -or $timedOut -or $workerExit -ne 0 -or $childFailures.Count -gt 0 -or $diagnostics.Count -gt 0 -or $dumps.Count -gt 0 -or $uninstrumented.Count -gt 0 -or $missingRefusal -or $missingRecoveryExit -or $ambiguousExemptions.Count -gt 0
        $result=[ordered]@{name=$Name;executable=$Executable;commit=(& git -C (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path rev-parse HEAD).Trim();sanitizer=$Sanitizer;status=$(if($failure){'FAIL'}else{'PASS'});exitCode=$workerExit;workerId=$workerId;allProcesses=$trace;timedOut=$timedOut;stdout=$stdout;stderr=$stderr;observationError=$observationError;stackTraceFiles=@($diagnostics | ForEach-Object FullName);dumpPaths=@($dumps | ForEach-Object FullName);childFailures=$childFailures;processes=$children}
        if($ObservedExecutable) { $result['acknowledgedProcesses']=$monitor.AcknowledgedProcesses }
        $result['expectedChildExitCodes']=$ExpectedChildExitCodes
        if ($epubRefusal.expected) { $result['epubRefusal'] = $epubRefusal }
        if ($recoveryExits.expected) { $result['recoveryExits'] = $recoveryExits }
        $result['infrastructureCleanup']=$monitor.InfrastructureCleanup
        $result['releasedChildHandles']=$monitor.ReleasedChildHandles
        $result['jobTotalProcesses']=$monitor.JobTotalProcesses
        $result['jobActiveProcesses']=$monitor.JobActiveProcesses
        $result['reusedProcessIds']=$monitor.ReusedProcessIds
        if ($ambiguousExemptions.Count) { $result['ambiguousProcessExemptions']=$ambiguousExemptions }
        $result.stackTraceFiles+=@($completedStacks)
        $result['uninstrumentedProductProcesses']=$uninstrumented
        $result['executables']=@($children | ForEach-Object Executable | Select-Object -Unique)
        if($childFailures.Count) { $result.executable=$childFailures[0].Executable }
        elseif($uninstrumented.Count) { $result.executable=$uninstrumented[0].Executable }
        $result | ConvertTo-Json -Depth 7 | Set-Content (Join-Path $directoryPath 'result.json') -Encoding utf8
        return [pscustomobject]$result
    } finally {
        if($monitor) { $monitor.Dispose() }
        try {
            # Preserve a completed dump even if result collection itself failed.
            $dumpDirectory=Split-Path -Parent $dumpPrefix
            if(Test-Path -LiteralPath $dumpDirectory) {
                foreach($file in @(Get-ChildItem -LiteralPath $dumpDirectory -File -Filter ((Split-Path -Leaf $dumpPrefix)+'*.dmp'))) {
                    Move-Item -LiteralPath $file.FullName -Destination $directoryPath
                }
            }
        } finally {
            foreach($key in $saved.Keys) { [Environment]::SetEnvironmentVariable($key,$saved[$key]) }
            if($process) { $process.Dispose() }
        }
    }
}
