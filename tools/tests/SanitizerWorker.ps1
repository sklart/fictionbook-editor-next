[CmdletBinding()]
param([Parameter(Mandatory)][string]$CaseFile)
$ErrorActionPreference='Stop'
$case=Get-Content -Raw -LiteralPath $CaseFile | ConvertFrom-Json
$repoRoot=(Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$outputDir=$case.outputDirectory; $batchOutputDir=$outputDir
$metadataEvidence=Join-Path (Split-Path -Parent $CaseFile) 'custom-new-document-metadata'
$Configuration='Release'; $PlatformToolset='v143'
$Platform=if($case.platform){$case.platform}else{'Win32'}
if($Platform -notin @('Win32','x64')) {throw 'Unsupported sanitizer architecture.'}
$targetArch=if($Platform -eq 'x64') {'x64'} else {'x86'}
$env:FBE_SANITIZER_TARGET_ARCH=$targetArch
$epubSmokePath=Join-Path (Split-Path -Parent $outputDir) 'tests/export-epub-cyrillic/fb2-metadata-cyrillic-smoke.epub'
$env:MSBUILDDISABLENODEREUSE='1'
Set-Location -LiteralPath $repoRoot
try {
    if($env:VCToolsVersion -notlike '14.44*' -or $env:VSCMD_ARG_TGT_ARCH -ne $targetArch) { throw 'Sanitizer worker requires the prepared VC 14.44 target environment.' }
    # Harnesses request v143, latest, or explicit 14.44 through the shared
    # importer. All three must reuse this pinned diagnostic environment.
    # Re-running VsDevCmd inside every worker also spawns short-lived registry
    # probes unrelated to the runtime scenario under observation.
    foreach($version in @('v143','latest','14.44')) { [Environment]::SetEnvironmentVariable("FBE_VSDEV_$($targetArch)_x64_${version}_INITIALIZED",'1','Process') }
    if($case.sanitizer -eq 'Undefined') {
        if(-not (Test-Path -LiteralPath $case.clangClPath)) { throw 'Recorded UBSan clang-cl is unavailable; no compiler fallback.' }
        $env:FBE_UBSAN_CLANG=$case.clangClPath
        if(-not $case.helperOptions.Count) { throw 'Missing explicit UBSan helper compiler options.' }
        $global:FbeUbsanHelperOptions=@($case.helperOptions)
        $resourceDirectory = ((& $case.clangClPath -print-resource-dir) -join '').Trim()
        if ($LASTEXITCODE -ne 0 -or !$resourceDirectory) { throw 'Could not locate UBSan helper resources.' }
        $global:FbeUbsanHelperRuntimeDirectory = Join-Path $resourceDirectory 'lib/windows'
        # Existing standalone test compilers share the same diagnostic toolchain.
        # MSVC /GL is incompatible with this separate non-LTO clang contour.
        function global:cl.exe {
            # Shell Drop also builds an opposite-bitness driver after selecting
            # its VC environment. Match that compiler target to the active LIB paths.
            $clangTarget = switch ($env:VSCMD_ARG_TGT_ARCH) {
                'x86' { 'i686-pc-windows-msvc' }
                'x64' { 'x86_64-pc-windows-msvc' }
                default { throw 'UBSan helper requires an active x86 or x64 VC environment.' }
            }
            $runtimeArch = if ($env:VSCMD_ARG_TGT_ARCH -eq 'x86') { 'i386' } else { 'x86_64' }
            foreach ($library in "clang_rt.ubsan_standalone-$runtimeArch.lib", "clang_rt.ubsan_standalone_cxx-$runtimeArch.lib") {
                if (!(Test-Path -LiteralPath (Join-Path $global:FbeUbsanHelperRuntimeDirectory $library) -PathType Leaf)) {
                    throw "Missing UBSan helper runtime $library. Prepare compiler-rt for the active VC architecture."
                }
            }
            $forward=@($args | Where-Object {$_ -ne '/GL'} | ForEach-Object {if($_ -eq '/MD'){'/MT'}else{$_}})
            [string[]]$compilerOptions=$global:FbeUbsanHelperOptions
            & $env:FBE_UBSAN_CLANG "--target=$clangTarget" @compilerOptions @forward
            $global:LASTEXITCODE=$LASTEXITCODE
        }
    }
    $global:LASTEXITCODE=0
    & ([scriptblock]::Create($case.command))
    if ($LASTEXITCODE -ne 0) { throw "Runtime harness native exit: $LASTEXITCODE" }
} catch { Write-Error $_; exit 1 }
