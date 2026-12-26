[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$FbeExe,
    [Parameter(Mandatory)][string]$Fixture,
    [Parameter(Mandatory)][string]$OutputDirectory,
    [Alias('StatisticsMode')][ValidateSet('Natural','Injected')][string[]]$Mode=@('Natural','Injected'),
    [ValidateSet('Timer','Forced')][string[]]$WriteMode=@('Timer','Forced'),
    [ValidateRange(1,1800)][int]$TimeoutSeconds=1800
)
$ErrorActionPreference='Stop'
$repo=(Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
. (Join-Path $repo 'tools/tests/RuntimeTestIsolation.ps1')
. (Join-Path $repo 'tools/build/PeBinaryMetrics.ps1')
if (-not ('FbeHiddenWindowsDesktop' -as [type])) { Add-Type -Path (Join-Path $repo 'tools/tests/HiddenWindowsDesktop.cs') }
$exe=(Resolve-Path -LiteralPath $FbeExe).Path
$inputBook=(Resolve-Path -LiteralPath $Fixture).Path
if ((Get-FbePeMetrics -Path $exe).machine -ne '0x8664') { throw 'RC89 100 MiB regression requires x64 PE.' }
if ((Get-Item -LiteralPath $inputBook).Length -lt 100MB) { throw 'RC89 requires the complex 100 MiB fixture.' }
if (@($Mode | Select-Object -Unique).Count -ne $Mode.Count -or @($WriteMode | Select-Object -Unique).Count -ne $WriteMode.Count) { throw 'Duplicate matrix parameters.' }
$inputHash=(Get-FileHash -LiteralPath $inputBook).Hash
$exeHash=(Get-FileHash -LiteralPath $exe).Hash
$base=$ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputDirectory)
if(Test-Path -LiteralPath $base){throw 'Use a fresh output directory for RC89.'}
New-Item -ItemType Directory -Path $base | Out-Null
foreach($stats in $Mode){
    foreach($write in $WriteMode){
        $evidence=Join-Path $base "$stats-$write"
        New-Item -ItemType Directory -Path $evidence | Out-Null
        $identity=[ordered]@{runId=[guid]::NewGuid().ToString('N');machine='0x8664';executableSha256=$exeHash;fixtureSha256=$inputHash;statisticsMode=$stats;writeMode=$write;status='FAIL';statisticsSourceTransitionStatus='NOT_REACHED';statisticsBSourceEntryStatus='NOT_ATTEMPTED';statisticsBEditPath='NOT_REACHED';createExit=$null;restoreExit=$null;startedUtc=[DateTime]::UtcNow.ToString('o')}
        $iso=New-IsolatedFbeRuntime -FbeExe $exe -Name 'rc89-statistics-recovery'
        $desktop=$null; $process=$null; $passed=$false
        try {
            if((Get-FileHash -LiteralPath $iso.Exe).Hash -cne $exeHash){throw 'Isolated executable differs.'}
            New-IsolatedFbeSettingsSeed -Isolation $iso -StartupScriptsDirectory (Join-Path $iso.Root 'empty-scripts') | Out-Null
            $original=Join-Path $iso.Root 'original.fb2'
            Copy-Item -LiteralPath $inputBook -Destination $original
            $injected=Join-Path $evidence 'statistics-failure.js'
            [IO.File]::WriteAllText($injected,'function Run(){throw new Error(-2147467259,"RC89 statistics fault");}',[Text.UTF8Encoding]::new($false))
            $statisticsScript=if($stats -eq 'Injected'){$injected}else{Join-Path $iso.Runtime 'Scripts/10_Статистика/07_Общая статистика.js'}
            $identity.statisticsScriptSha256=(Get-FileHash -LiteralPath $statisticsScript).Hash
            $report=Join-Path $evidence 'creation.txt'
            $envMap=@{
                FBE_NEXT_TRACE='1'; FBE_NEXT_TEST_MODE='1'; FBE_NEXT_TEST_SCENARIO='recovery-cleanup-create';
                FBE_NEXT_TEST_RECOVERY_CLEANUP_LOCK=$null; FBE_NEXT_TEST_RECOVERY_CLEANUP_WRITE=$write;
                FBE_NEXT_TEST_RECOVERY_STATS_MODE=$stats; FBE_NEXT_TEST_RECOVERY_STATS_EVIDENCE=$evidence;
                FBE_NEXT_TEST_RECOVERY_RESTORED_COPY=$null
            }
            $desktop=[FbeHiddenWindowsDesktop]::new()
            $inputDesktop=[FbeHiddenWindowsDesktop]::InputDesktopName()
            $process=$desktop.Start($iso.Exe,$iso.Runtime,[string[]]@('--portable','-b',$report,$original),$envMap)
            if(!$process.WaitForExit($TimeoutSeconds*1000)){ $null=Stop-IsolatedRuntimeProcess $process; throw 'RC89 creation timed out.' }
            $process.Refresh(); $identity.createExit=$process.ExitCode; $process.Dispose(); $process=$null
            $lines=@(Get-Content -LiteralPath $report)
            $expected=@('statistics-configuration=1','fresh-profile=1','edit-a=1','owned-a=1','statistics-write-mode=1','snapshot-a-copied=1','statistics-script-present=1','statistics-dialogs-captured=1','statistics-dialogs-restored=1')
            $hr=@($lines | Where-Object { $_ -cmatch '^statistics_hresult=0x[0-9A-F]{8}$' })
            $diagnostic=@($lines | Where-Object { $_ -cmatch '^statistics_error_reported=[01]$' })
            $sourceRows=@($lines | Where-Object { $_ -clike 'statistics-source-transition=*' })
            if($sourceRows.Count -eq 1 -and $sourceRows[0] -cmatch '^statistics-source-transition=[01]$'){
                $identity.statisticsSourceTransitionStatus=if($sourceRows[0] -ceq 'statistics-source-transition=1'){'PASS'}else{'FAIL'}
            }elseif($sourceRows.Count -ne 0){
                $identity.statisticsSourceTransitionStatus='INVALID_EVIDENCE'
            }
            $bSourceRows=@($lines | Where-Object { $_ -clike 'b-source-entry=*' })
            if($bSourceRows.Count -eq 1 -and $bSourceRows[0] -cmatch '^b-source-entry=[01]$'){
                $identity.statisticsBSourceEntryStatus=if($bSourceRows[0] -ceq 'b-source-entry=1'){'PASS'}else{'FAIL'}
            }elseif($bSourceRows.Count -ne 0){
                $identity.statisticsBSourceEntryStatus='INVALID_EVIDENCE'
            }
            $bPathRows=@($lines | Where-Object { $_ -clike 'b-edit-path-*' })
            if($bPathRows.Count -eq 1 -and $bPathRows[0] -cmatch '^b-edit-path-(source|body)=1$'){
                $identity.statisticsBEditPath=if($bPathRows[0] -ceq 'b-edit-path-source=1'){'SOURCE'}else{'BODY'}
            }elseif($bPathRows.Count -ne 0){
                $identity.statisticsBEditPath='INVALID_EVIDENCE'
            }
            if($hr.Count -ne 1 -or $diagnostic.Count -ne 1){throw 'Statistics outcome evidence missing or repeated.'}
            $identity.statisticsHResult=$hr[0].Substring('statistics_hresult='.Length)
            $identity.statisticsErrorReported=$diagnostic[0].EndsWith('1')
            $expected+=@($hr[0],$diagnostic[0],'statistics-result-recorded=1','statistics-message-created=1','statistics-message-written=1','statistics-output-created=1','statistics-output-written=1')
            if($stats -eq 'Injected'){
                $expected+='statistics-controlled-failure=1'
                if($identity.statisticsHResult -cne '0x80004005' -or !(Get-Content -LiteralPath (Join-Path $evidence 'statistics-message.txt') -Raw).Contains('RC89 statistics fault')) {throw 'Exact injected error was not observed.'}
            }
            if($identity.statisticsSourceTransitionStatus -notin @('PASS','FAIL')){throw 'Exact Statistics Source-transition evidence missing, malformed or repeated.'}
            $expected+=@('snapshot-a-retained-after-statistics=1','statistics-source-body-before=1',$sourceRows[0],
                'statistics-source-transition-recorded=1','statistics-source-body-ready=1','snapshot-a-retained-after-source-transition=1','b-marker-before=1')
            if($identity.statisticsSourceTransitionStatus -ceq 'PASS'){
                if($identity.statisticsBSourceEntryStatus -notin @('PASS','FAIL')){throw 'B Source entry evidence missing or invalid.'}
                $expected+=@($bSourceRows[0],'b-source-entry-recorded=1')
            }elseif($identity.statisticsBSourceEntryStatus -cne 'NOT_ATTEMPTED'){
                throw 'B Source entry was attempted despite failure of the post-Statistics transition.'
            }
            $expected+=@('b-document-identity-before=1','b-markup-version-before=1')
            if($identity.statisticsBSourceEntryStatus -ceq 'PASS'){
                if($identity.statisticsBEditPath -cne 'SOURCE'){throw 'Successful B Source entry did not use Source edit.'}
                $expected+=@('b-edit-path-source=1','b-source-active=1','b-source-length=1','b-source-marker-before=1','b-source-selection-exact=1',
                    'b-source-native-edit-returned=1','b-source-marker-after=1','b-source-committed-body=1')
            }else{
                if($identity.statisticsBEditPath -cne 'BODY'){throw 'B must use the live Body after Source refusal.'}
                $rangeRows=@($lines | Where-Object { $_ -cmatch '^b-body-range-(direct|found)=1$' })
                if($rangeRows.Count -ne 1){throw 'B Body range selection missing or failed.'}
                $expected+=@('b-edit-path-body=1','b-body-marker-before=1','b-body-paragraph=1','b-body-range-created=1','b-body-range-positioned=1',
                    $rangeRows[0],'b-body-range-exact=1','b-body-select-returned=1','b-body-selection-exact=1','b-body-native-edit-returned=1')
            }
            $expected+=@('b-live-marker-after=1','b-markup-version-changed=1','b-document-dirty=1','b-document-identity-after=1',
                'edit-b-new-generation=1','b-written-current-generation=1','b-replaced-a-stamp=1','snapshot-b-copied=1','original-unchanged=1','b-remains-dirty=1')
            if($identity.createExit -ne 0 -or ($lines -join "`n") -cne ($expected -join "`n")){throw 'RC89 creation evidence is incomplete or failed.'}
            $snapshot=Join-Path $iso.DataPath 'Recovery/Recovery.fb2'
            $a=Join-Path $evidence 'snapshot-a.fb2';$b=Join-Path $evidence 'snapshot-b.fb2'
            $identity.aSha256=(Get-FileHash -LiteralPath $a).Hash
            $identity.bSha256=(Get-FileHash -LiteralPath $b).Hash
            if($identity.aSha256 -eq $identity.bSha256 -or (Get-FileHash -LiteralPath $snapshot).Hash -ne $identity.bSha256 -or (Get-FileHash -LiteralPath $original).Hash -ne $inputHash){throw 'Recovery publication/ownership or original identity changed.'}
            $restore=Join-Path $evidence 'restore.txt'; $restored=Join-Path $evidence 'restored-copy.fb2'
            $envMap.FBE_NEXT_TEST_SCENARIO='recovery-cleanup-verify'; $envMap.FBE_NEXT_TEST_RECOVERY_STATS_MODE=$null
            $envMap.FBE_NEXT_TEST_RECOVERY_RESTORED_COPY=$restored
            $process=$desktop.Start($iso.Exe,$iso.Runtime,[string[]]@('--portable','-b',$restore),$envMap)
            if(!$process.WaitForExit($TimeoutSeconds*1000)){ $null=Stop-IsolatedRuntimeProcess $process; throw 'RC89 restart timed out.' }
            $process.Refresh(); $identity.restoreExit=$process.ExitCode; $process.Dispose();$process=$null
            if($identity.restoreExit -ne 0 -or ((Get-Content -LiteralPath $restore) -join "`n") -cne "latest=1 identity=1 save_as=1 dirty=1 retained=1`nrestored_copy=1"){throw 'RC89 original recovery restart did not prove the latest snapshot.'}
            if((Get-FileHash -LiteralPath $snapshot).Hash -ne $identity.bSha256 -or (Get-FileHash -LiteralPath $original).Hash -ne $inputHash -or (Get-FileHash -LiteralPath $inputBook).Hash -ne $inputHash){throw 'Recovery restart modified the original or retained snapshot.'}
            if([FbeHiddenWindowsDesktop]::InputDesktopName() -ne $inputDesktop){throw 'Input desktop changed.'}
            $oracle=Join-Path $PSScriptRoot 'check-rc-large-book-semantics.py'
            & python $oracle --source $inputBook --saved $a --expect-anchor RECOVERY_CLEANUP_A --report (Join-Path $evidence 'snapshot-a-oracle.json')
            if($LASTEXITCODE){throw 'A is not the expected complete FB2.'}
            & python $oracle --source $inputBook --saved $b --reopened $restored --expect-anchor RECOVERY_CLEANUP_B --report (Join-Path $evidence 'snapshot-b-and-restored-oracle.json')
            if($LASTEXITCODE){throw 'B/restored document differs from the expected complete FB2.'}
            $identity.naturalReproduction=if($stats -eq 'Injected'){'CONTROLLED_FAILURE'}elseif($identity.statisticsHResult -ceq '0x80004005'){'OBSERVED_0x80004005'}elseif($identity.statisticsHResult -ceq '0x00000000'){'NOT_REPRODUCED'}else{'DIFFERENT_HRESULT'}
            $passed=$true
        } catch {
            $identity.failure=$_.Exception.Message
            throw
        } finally {
            try {
                if($process){if(!$process.HasExited){$null=Stop-IsolatedRuntimeProcess $process};$process.Dispose()}
                if($desktop){$desktop.Dispose()}
                $traceDirectory=Join-Path $iso.DataPath 'Diagnostics'
                if(Test-Path -LiteralPath $traceDirectory){Copy-Item -LiteralPath $traceDirectory -Destination (Join-Path $evidence 'Diagnostics') -Recurse}
                Complete-IsolatedFbeRuntime -Isolation $iso -Passed $passed
            } catch {
                $identity.cleanupFailure=$_.Exception.Message
                $passed=$false
                if (!$identity.Contains('failure')) { throw }
            } finally {
                $identity.status=if($passed){'PASS'}else{'FAIL'}
                $identity.finishedUtc=[DateTime]::UtcNow.ToString('o')
                $identity | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath (Join-Path $evidence 'summary.json') -Encoding utf8
            }
        }
    }
}
