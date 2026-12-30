# The release catalog remains authoritative; sanitizer selection adds metadata.
function Get-FbeSanitizerMetadata {
    param($Entry, [string]$RepositoryRoot)
    $tokens=$null; $errors=$null
    $ast=[Management.Automation.Language.Parser]::ParseFile((Join-Path $RepositoryRoot $Entry.path),[ref]$tokens,[ref]$errors)
    $parameters=@($ast.ParamBlock.Parameters | ForEach-Object { $_.Name.VariablePath.UserPath })
    $binaryParameters=@($parameters | Where-Object { $_ -in @('FbeExe','FbeExecutable','FbeConvertExe','BatchPath','BatchExecutable','ConvertExecutable','Importer','RuntimeDirectory','DllPath') })
    $reason=$null
    if(-not $binaryParameters.Count) { $reason='No runtime artifact override: source/contract, standalone unit, or production/package-only check.' }
    if($Entry.id -in 'release.editor-background-assets','release.fbe-runtime-dialog-coverage','release.runtime-directory-layout','release.fbe-body-source-selection-transfer') {
        $reason='The release catalog invocation checks source or runtime files without starting an instrumented module.'
    }
    if($Entry.id -match 'performance|benchmark') { $reason='Release performance thresholds are not sanitizer pass/fail criteria.' }
    if(@($Entry.requirements | Where-Object { $_ -in @('private-window-station','materialized-portable-package','external-ci-package','interactive-disposable-session') }).Count) { $reason='Separate user-logon/package boundary; not a child of the sanitizer worker.' }
    if($Entry.execution -eq 'community-runtime') { $reason='Separate FULL job exercises the verified Release build with its GUI environment.' }
    if($Entry.execution -eq 'release-p0-aggregate') { $reason='P0 aggregate binds its ordinary Release build provenance; independent sanitizer invocations have their own reports.' }
    if($errors.Count) { $reason='Existing script does not parse; not silently executed as sanitizer coverage.' }
    $contours=@($Entry.contours)
    if($Entry.id -match '^release\.(fbd-production-roundtrip|fbe-binary-production-roundtrip|fbe-clipboard-fallback-runtime|fbe-file-close-runtime|fbe-new-document-safety-runtime|plugin-settings-runtime)$') { $contours+= 'FAST' }
    $expected=@(0)
    if($Entry.id -match '^release\.(runtime-paths-cli|fbe-cli-argument-parsing|prerelease-serialization)$') { $expected+=2 }
    if($Entry.id -match '^release\.(export-epub-v2-runtime|export-epub-preflight-log|import-epub-fidelity|prerelease-epub-import)$') { $expected+=@(1,2) }
    if($Entry.id -in 'release.export-epub-v2-runtime','release.import-epub-fidelity') { $expected+=5 }
    # CLI refusal exit 5 is checked against the observed process by SanitizerHarness.
    if($Entry.id -eq 'release.epub-diagnostic-copies') { $expected+=1 }
    if($Entry.id -eq 'release.import-epub-batch-dll-abi') { $expected+=@(1,5) }
    if($Entry.id -eq 'release.fbe-convert') { $expected+=@(1,2,5) }
    if($Entry.id -eq 'release.fbe-batch-conversion-runtime') { $expected+=1 }
    # The CLI test explicitly validates refused publication and invalid folders.
    if($Entry.id -eq 'release.fbe-fb2-operations-runtime') { $expected+=@(1,2) }
    # The secure ZIP suite intentionally invokes the batch importer with
    # rejected archives and verifies failure and absence of output itself.
    if($Entry.id -eq 'release.import-epub-secure-zip') { $expected+=@(1,5) }
    if($Entry.id -eq 'release.fbe-cite-poem-undo-production') { $expected+=1 }
    if($Entry.id -match '^release\.fbe-table-failure-safety(?:\.|$)') { $expected+=1 }
    if($Entry.id -match '^release\.fbe-(save-decision|themed-message)-runtime$') { $expected+=73 }
    return [pscustomobject]@{eligible=($null -eq $reason);reason=$reason;contours=@($contours | Select-Object -Unique);parameters=$parameters;binaryParameters=$binaryParameters;expectedChildExitCodes=$expected}
}

function Assert-FbeSanitizerProvenance {
    param([string]$Head, [string]$BuildCommit)
    if ($Head -notmatch '^[0-9a-f]{40}$' -or $BuildCommit -cne $Head) {
        throw 'Sanitizer build provenance does not match the current source SHA.'
    }
}

function Assert-FbeSanitizerRegistrationIsolation {
    param([object[]]$Cases, [switch]$AllowUserComRegistration)
    if (-not $AllowUserComRegistration -and @($Cases | Where-Object {
        $_.name -match '^release\.import-epub-registration\.' -or $_.command -match '(?i)test-import-epub-registration\.ps1'
    }).Count) {
        throw 'Sanitizer contour requires user COM registration; run only in a disposable profile with -AllowUserComRegistration.'
    }
}

function Get-FbeSanitizerMatrices {
    param([string]$RepositoryRoot)
    $sources=@(Get-Content -Raw (Join-Path $RepositoryRoot 'tools/build/verify-release.ps1'))
    $sources+=@(& (Join-Path $RepositoryRoot 'tools/tests/get-required-ci-runtime-suites.ps1') | ForEach-Object Command)
    $matrices=@{}
    foreach($source in $sources) {
        $tokens=$null; $errors=$null
        $ast=[Management.Automation.Language.Parser]::ParseInput($source,[ref]$tokens,[ref]$errors)
        foreach($loop in $ast.FindAll({param($node) $node -is [Management.Automation.Language.ForEachStatementAst]},$true)) {
            $condition=$loop.Condition.Extent.Text
            # Only literal enumerations, never arbitrary code from a loop condition.
            if($condition -notmatch '^[\s@()'',"A-Za-z0-9_-]+$' -or $condition -notmatch '[''"]') { continue }
            $values=@(& ([scriptblock]::Create($condition)))
            $name=$loop.Variable.VariablePath.UserPath
            $matrices[$name]=@(@($matrices[$name]) + $values | Where-Object { $null -ne $_ } | Select-Object -Unique)
        }
    }
    return $matrices
}

function Get-FbeSanitizerCommands {
    param($Entry,[hashtable]$Matrices,[ValidateSet('Address','Undefined')][string]$Sanitizer, [ValidateSet('Win32','x64')][string]$Platform='Win32')
    $commands=@()
    foreach($invocation in $Entry.invocations) {
        $command=$invocation.command
        $command=$command -replace '(?i)out[/\\]Release[/\\]FBE\.exe', '(Join-Path $outputDir ''FBE.exe'')'
        if($command.TrimStart().StartsWith('-')) { $command='& (Join-Path $repoRoot '''+$Entry.path+''') '+$command }
        foreach($parameter in $Entry.sanitizer.binaryParameters) {
            if($command -match ('(?i)-'+$parameter+'\b')) { continue }
            switch($parameter) {
                {$_ -in 'FbeExe','FbeExecutable'} { $command+=' -'+$parameter+' (Join-Path $outputDir ''FBE.exe'')' }
                'RuntimeDirectory' { $command+=' -RuntimeDirectory $outputDir' }
                {$_ -in 'ConvertExecutable','FbeConvertExe'} { $command+=' -'+$parameter+' (Join-Path $outputDir ''FBEConvertCLI.exe'')' }
                'DllPath' {
                    $plugin=if($Entry.id -match 'import-epub') { 'ImportEPUB' } else { 'ExportEPUB' }
                    $command+=' -DllPath (Join-Path $outputDir ''Plugins/'+$plugin+'.dll'')'
                }
            }
        }
        if ('Platform' -in $Entry.sanitizer.parameters -and $command -notmatch '(?i)-Platform\b') { $command += ' -Platform ' + $Platform }
        if('IncludeBatch' -in $Entry.sanitizer.parameters -and $command -notmatch '-IncludeBatch\b') { $command+=' -IncludeBatch' }
        if ($Entry.id -eq 'release.fbe-new-document-edit-state-runtime' -and
            $command -match '\s-MetadataSnapshotXml\b') {
            # FULL can run these cases on different runners. Produce the real
            # imported snapshot in this worker's evidence directory.
            $command = '& (Join-Path $repoRoot ''tools/tests/test-fbe-custom-new-document-metadata-runtime.ps1'') -FbeExe (Join-Path $outputDir ''FBE.exe'') -EvidenceDirectory $metadataEvidence' + "`n" + $command
        }
        # Instrumented view transitions need the harness's existing upper
        # budget; ordinary Release retains its default 25-second timeout.
        if($Entry.id -eq 'release.fbe-editor-view-lifecycle-runtime' -and $command -notmatch '-TimeoutSeconds\b') { $command+=' -TimeoutSeconds 45' }
        if ($Sanitizer -eq 'Address') {
            # The 24 localized dialogs took 103 s with ASan. Only their
            # process budget changes; other FB2 operation budgets stay at 90 s.
            # FULL x64 reached seven locales at about 18.5 s each, so all
            # twelve locales need ~222 s plus application startup/cleanup.
            if ($Entry.id -eq 'release.fbe-fb2-operations-runtime' -and
                $command -notmatch '-LocalizedLayoutTimeoutSeconds\b') {
                $command += if ($Platform -eq 'x64') { ' -LocalizedLayoutTimeoutSeconds 330' } else { ' -LocalizedLayoutTimeoutSeconds 150' }
            }
            if ($Platform -eq 'x64') {
                # FULL x64 measured ~34 s for one Description theme; three themes
                # need more than the ordinary 90-second process limit.
                if ($Entry.id -eq 'release.description-layout-runtime') {
                    $command = $command -replace '(?i)-TimeoutSeconds\s+90\b', '-TimeoutSeconds 240'
                }
                # Twelve live locale changes create a new document each time.
                # Keep the independent single-locale/other scenario budgets.
                if ($Entry.id -eq 'release.fbe-new-document-metadata-runtime' -and
                    $command -notmatch '-LiveLanguageSwitchTimeoutSeconds\b') {
                    $command += ' -LiveLanguageSwitchTimeoutSeconds 330'
                }
            }
            # The 40-cycle menu probe reached restoration between 273 s and
            # 287 s on hosted ASan. Allow it to verify restoration and close.
            if ($Entry.id -eq 'release.fbe-ui-defects-runtime' -and
                $command -match '\s-Part\s+Menu(?:\s|$)' -and $command -notmatch '-TimeoutSeconds\b') {
                $command += ' -TimeoutSeconds 360'
            }
        }
        $expanded=@($command)
        foreach($name in $Matrices.Keys) {
            $pattern='\$'+[regex]::Escape($name)+'\b'
            if($command -notmatch $pattern) { continue }
            $expanded=@(foreach($item in $expanded) { foreach($value in $Matrices[$name]) { [regex]::Replace($item,$pattern,(''''+[string]$value+'''')) } })
        }
        $commands+=$expanded
    }
    return @($commands | Select-Object -Unique)
}
