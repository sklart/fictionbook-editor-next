[CmdletBinding()]
param(
    [ValidateSet('Address','Undefined')][string]$Sanitizer='Address',
    [ValidateSet('Fast','Full')][string]$Contour='Fast',
    [ValidateSet('Win32','x64')][string]$Platform='Win32',
    [string]$OutputDirectory,
    [string[]]$Id=@(),
    [string]$AdditionalCases,
    [switch]$List,
    [switch]$SkipInfrastructureSelfTest,
    # Only use in a disposable user profile: the registration test writes HKCU.
    [switch]$AllowUserComRegistration,
    [int]$CaseTimeoutSeconds=900
)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot '../build/ArtifactTasks.ps1')
if (!$List -and !(Test-FbeArtifactEntryActive -Kind Test -Arguments $PSBoundParameters)) {
    Invoke-FbeArtifactEntry -Path $PSCommandPath -Arguments $PSBoundParameters -Kind Test
    exit $LASTEXITCODE
}
if([Environment]::OSVersion.Version.Major -lt 10) { throw 'AddressSanitizer diagnostics require Windows 10/11.' }
$root=(Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$folder=if($Sanitizer -eq 'Address') {'asan'} else {'ubsan'}
$targetArch=if($Platform -eq 'x64') {'x64'} else {'x86'}
$platformDirectory=if($Platform -eq 'x64') {'x64/'} else {''}
if(-not $OutputDirectory) { $OutputDirectory=Join-Path $root ("out/$folder/{0}Release" -f $platformDirectory) }
$OutputDirectory=(Resolve-Path -LiteralPath $OutputDirectory).Path
. (Join-Path $PSScriptRoot 'SanitizerCatalog.ps1')
$catalog=(& (Join-Path $PSScriptRoot 'get-release-test-catalog.ps1') -AsJson -Validate) | ConvertFrom-Json
$effective=if($Contour -eq 'Full') { @('FAST','TABLE','FULL') } else { @('FAST') }
$selected=@($catalog.tests | Where-Object { $_.sanitizer.eligible -and @($_.sanitizer.contours | Where-Object { $_ -in $effective }).Count })
if($Id.Count) {
    if ('release.import-epub-batch-dll-abi' -in $Id -and 'release.export-epub-cyrillic' -notin $Id) {
        throw 'Select release.export-epub-cyrillic with release.import-epub-batch-dll-abi: the export creates the required EPUB fixture.'
    }
    foreach($requested in $Id) { if($requested -notin $selected.id) { throw "Unknown/ineligible sanitizer case: $requested" } }
    $selected=@($selected | Where-Object id -in $Id)
}
if($List) { $selected | Select-Object id,@{n='sanitizer';e={$_.sanitizer}}; return }
. (Join-Path $root 'tools/build/Import-VsDevEnvironment.ps1') -Arch $targetArch -HostArch x64 -PlatformToolset v143 -VcVarsVersion 14.44
if(-not $selected.Count -and -not $AdditionalCases) { throw 'Sanitizer contour is empty.' }
$manifest=Get-Content -Raw (Join-Path $OutputDirectory 'fbe-sanitizer.json') | ConvertFrom-Json
if($manifest.sanitizer -ne $Sanitizer -or $manifest.platform -ne $Platform -or $manifest.publishable) { throw 'Expected the selected diagnostic sanitizer output.' }
$head=(& git -C $root rev-parse HEAD).Trim()
if ($LASTEXITCODE -ne 0) { throw 'Cannot determine source SHA for sanitizer run.' }
Assert-FbeSanitizerProvenance -Head $head -BuildCommit $manifest.gitCommit
& git -C $root -c diff.ignoreSubmodules=all diff --quiet HEAD --
if ($LASTEXITCODE -ne 0) { throw 'Sanitizer source worktree has tracked changes; use a clean checkout.' }
if($Sanitizer -eq 'Undefined' -and $manifest.vendorExceptionPolicy.sha256 -ne (Get-FileHash -LiteralPath (Join-Path $root 'tools/msbuild/ubsan.ignorelist')).Hash) { throw 'UBSan binaries were built with another vendor exception policy.' }
. (Join-Path $root 'tools/build/PeBinaryMetrics.ps1')
$expectedMachine=if($Platform -eq 'x64') {'0x8664'} else {'0x014c'}
foreach($module in $manifest.modules) {
    if ((Get-FbePeMetrics -Path (Join-Path $OutputDirectory $module.path)).machine -ne $expectedMachine) { throw 'Diagnostic module PE architecture mismatch.' }
    if((Get-FileHash (Join-Path $OutputDirectory $module.path)).Hash -ne $module.sha256) { throw "Stale sanitizer module: $($module.path)" }
}
. (Join-Path $PSScriptRoot 'SanitizerHarness.ps1')
$run=Join-Path $root ("out/tests/$folder/"+[DateTime]::UtcNow.ToString('yyyyMMdd-HHmmss')+'-'+[guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Force $run | Out-Null
$summary=[ordered]@{schemaVersion=1;commit=$head;sanitizer=$Sanitizer;platform=$Platform;contour=$Contour;selectionComplete=($Id.Count -eq 0);status='RUNNING';outputDirectory=$OutputDirectory;modules=$manifest.modules;uninstrumented=$manifest.uninstrumented;selfTest='NOT RUN';results=@();excluded=@($catalog.tests | Where-Object {-not $_.sanitizer.eligible} | ForEach-Object { @{id=$_.id;reason=$_.sanitizer.reason} })}
$summaryPath=Join-Path $run 'summary.json'
$summary | ConvertTo-Json -Depth 12 | Set-Content $summaryPath -Encoding utf8
$savedPath=$env:PATH; $savedCL=$env:_CL_; $savedSymbolizer=$env:ASAN_SYMBOLIZER_PATH; $savedUbsanSymbolizer=$env:UBSAN_SYMBOLIZER_PATH
try {
    $env:PATH=$OutputDirectory+';'+$savedPath
    if($Sanitizer -eq 'Address') { $env:ASAN_SYMBOLIZER_PATH=Join-Path $OutputDirectory 'llvm-symbolizer.exe' }
    else { $env:UBSAN_SYMBOLIZER_PATH=Join-Path $OutputDirectory 'llvm-symbolizer.exe' }
    if(-not $SkipInfrastructureSelfTest) {
        $selfTest=if($Sanitizer -eq 'Address') {'test-asan-infrastructure.ps1'} else {'test-ubsan-infrastructure.ps1'}
        $selfTestArguments=@{Platform=$Platform}
        if($Sanitizer -eq 'Undefined') { $selfTestArguments.LlvmRoot=Split-Path (Split-Path $manifest.toolchain.compilerPath) }
        & (Join-Path $PSScriptRoot $selfTest) @selfTestArguments *> (Join-Path $run 'self-test.log')
        if(-not $? -or $LASTEXITCODE -ne 0) { throw 'Sanitizer infrastructure self-test failed.' }
        $summary.selfTest='PASS'
    }
    $matrices=Get-FbeSanitizerMatrices -RepositoryRoot $root
    $cases=@(foreach($entry in $selected) {
        $variant=0
        foreach($command in @(Get-FbeSanitizerCommands -Entry $entry -Matrices $matrices -Sanitizer $Sanitizer -Platform $Platform)) {
            @{name=$entry.id+'.'+(++$variant);command=$command;expectedChildExitCodes=$entry.sanitizer.expectedChildExitCodes}
        }
    })
    if($AdditionalCases) { $cases+=@(Get-Content -Raw -LiteralPath $AdditionalCases | ConvertFrom-Json) }
    Assert-FbeSanitizerRegistrationIsolation -Cases $cases -AllowUserComRegistration:$AllowUserComRegistration
    $seen=[Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
    foreach($case in $cases) {
        $safeName=$case.name -replace '[^A-Za-z0-9._-]','_'
        if(-not $seen.Add($safeName)) { throw "Duplicate sanitizer case output: $safeName" }
    }
    $summary.plannedCases=@($cases | ForEach-Object name)
    $summary.expectedCount=$cases.Count
    foreach($case in $cases) {
        $directory=Join-Path $run ($case.name -replace '[^A-Za-z0-9._-]','_')
        New-Item -ItemType Directory -Force $directory | Out-Null
        $caseFile=Join-Path $directory 'case.json'
        $helperOptions=@()
        if($Sanitizer -eq 'Address') {
            $env:_CL_=($savedCL+' /fsanitize=address /Zi /D_DISABLE_VECTOR_ANNOTATION /D_DISABLE_STRING_ANNOTATION /Fd"'+(Join-Path $directory 'harness.pdb')+'"').Trim()
        } else {
            # clang-cl appends _CL_ after /link; pass sanitizer switches explicitly.
            $env:_CL_=$savedCL
            $helperOptions=@(('-fsanitize-ignorelist='+(Join-Path $root 'tools/msbuild/ubsan.ignorelist')),'-fuse-ld=lld','-fsanitize=undefined','-fno-sanitize-recover=undefined','/clang:-fno-omit-frame-pointer','/clang:-fno-sanitize-merge','/Zi','/DFBE_CLANG_TYPELIBS',('/I'+(Join-Path $root ("build/ubsan/generated/{0}type-libraries" -f $platformDirectory))),('/Fd'+(Join-Path $directory 'harness.pdb')))
        }
        @{command=$case.command;outputDirectory=$OutputDirectory;sanitizer=$Sanitizer;platform=$Platform;clangClPath=$(if($Sanitizer -eq 'Undefined'){$manifest.toolchain.compilerPath}else{$null});helperOptions=$helperOptions} | ConvertTo-Json | Set-Content $caseFile -Encoding utf8
        Write-Host "$Sanitizer $Contour $($case.name)"
        $result=Invoke-SanitizerCase -Sanitizer $Sanitizer -Name $case.name -Worker (Join-Path $PSScriptRoot 'SanitizerWorker.ps1') -WorkerArguments @('-CaseFile',$caseFile) -Directory $directory -Executable (Join-Path $OutputDirectory 'FBE.exe') -TimeoutSeconds $CaseTimeoutSeconds -ExpectedChildExitCodes $case.expectedChildExitCodes
        $summary.results+=@($result)
        $summary | ConvertTo-Json -Depth 12 | Set-Content $summaryPath -Encoding utf8
    }
    $summary.status=if(@($summary.results | Where-Object status -eq 'FAIL').Count) {'FAIL'} else {'PASS'}
    if($summary.results.Count -ne $summary.expectedCount) { throw 'Sanitizer case execution is incomplete.' }
} catch {
    $summary.status='FAIL'; $summary.error=$_.ToString()
    throw
} finally {
    $env:PATH=$savedPath; $env:_CL_=$savedCL; $env:ASAN_SYMBOLIZER_PATH=$savedSymbolizer; $env:UBSAN_SYMBOLIZER_PATH=$savedUbsanSymbolizer
    $summary | ConvertTo-Json -Depth 12 | Set-Content $summaryPath -Encoding utf8
    Write-Host "Sanitizer report: $summaryPath"
}
if($summary.status -ne 'PASS') { throw "$Sanitizer sanitizer $Contour failed; see $summaryPath" }
Write-Host "$Sanitizer sanitizer $Contour PASS: $($summary.results.Count) runtime invocations."
