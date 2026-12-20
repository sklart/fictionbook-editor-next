<#
.SYNOPSIS
Verifies the public C ABI of ImportEPUB.dll and the FBEConvert plug-in dependency.
#>
[CmdletBinding()]
param(
    [string]$DllPath,
    [string]$DumpbinPath,
    [string]$ConvertExecutable,
    [string]$SmokeEpubPath
)

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$convertProject = Get-Content -Raw (Join-Path $root 'src\fbe-convert\FBEConvert.vcxproj')
$pluginProject = Get-Content -Raw (Join-Path $root 'src\import-epub\ImportEPUB.vcxproj')
$apiHeader = Get-Content -Raw (Join-Path $root 'src\import-epub\ImportEPUBApi.h')
$def = Get-Content -Raw (Join-Path $root 'src\import-epub\ImportEPUB.def')

if ($convertProject -match 'EpubImport\.cpp|ImportEPUB\.lib') { throw 'FBEConvert must load the importer at runtime.' }
if ($pluginProject -notmatch '<ClCompile Include="EpubImport\.cpp"') { throw 'ImportEPUB.dll must compile EpubImport.cpp.' }
if ($apiHeader -notmatch 'extern "C"' -or $apiHeader -notmatch 'HRESULT WINAPI ImportEPUB_BuildFb2XmlW' -or $apiHeader -notmatch 'BSTR\* fb2Xml' -or $apiHeader -notmatch 'BSTR\* errorText' -or $apiHeader -notmatch 'ImportEpubRuntimeStatsV1') { throw 'The stable BSTR-based C ImportEPUB ABI declaration is incomplete.' }
if ($def -notmatch '(?m)^\s*ImportEPUB_BuildFb2XmlW\s*$') { throw 'ImportEPUB.def does not export ImportEPUB_BuildFb2XmlW.' }

if ($DllPath) {
    if (-not (Test-Path -LiteralPath $DllPath -PathType Leaf)) { throw "ImportEPUB DLL not found: $DllPath" }
    $dumpbin = if ($DumpbinPath) { Get-Command $DumpbinPath -ErrorAction SilentlyContinue } else { Get-Command dumpbin.exe -ErrorAction SilentlyContinue }
    if (-not $dumpbin -and -not $DumpbinPath) {
        $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
        if (Test-Path -LiteralPath $vswhere) {
            $installation = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath | Select-Object -First 1
            if ($installation) {
                $dumpbinCandidate = Get-ChildItem -LiteralPath (Join-Path $installation 'VC\Tools\MSVC') -Directory -ErrorAction SilentlyContinue |
                    Sort-Object Name -Descending |
                    ForEach-Object { Join-Path $_.FullName 'bin\Hostx86\x86\dumpbin.exe' } |
                    Where-Object { Test-Path -LiteralPath $_ -PathType Leaf } |
                    Select-Object -First 1
                if ($dumpbinCandidate) { $dumpbin = Get-Command $dumpbinCandidate -ErrorAction SilentlyContinue }
            }
        }
    }
    if (-not $dumpbin) { throw "dumpbin.exe is required to inspect the built ImportEPUB export: $DumpbinPath" }
    $exports = & $dumpbin.Source /exports $DllPath 2>&1
    if ($LASTEXITCODE -ne 0 -or (($exports -join "`n") -notmatch 'ImportEPUB_BuildFb2XmlW')) { throw 'Built ImportEPUB.dll does not expose ImportEPUB_BuildFb2XmlW.' }
}

if ($SmokeEpubPath) {
    & (Join-Path $PSScriptRoot 'test-import-epub-api-version.ps1') -DllPath $DllPath -Fixture $SmokeEpubPath
}

if ($ConvertExecutable) {
    if (-not $SmokeEpubPath) { throw 'ConvertExecutable requires SmokeEpubPath.' }
    $ConvertExecutable = (Resolve-Path -LiteralPath $ConvertExecutable).Path
    $runtime = Split-Path -Parent $ConvertExecutable
    $testDirectory = Join-Path $root ('out\tests\epub-abi-' + [guid]::NewGuid().ToString('N'))
    $isolatedPlugins = Join-Path $testDirectory 'Plugins'
    New-Item -ItemType Directory -Force -Path $isolatedPlugins | Out-Null

    $normalOutput = Join-Path $testDirectory 'normal.fb2'
    & $ConvertExecutable import $SmokeEpubPath --output-file $normalOutput --no-report
    if ($LASTEXITCODE -notin 0,1 -or -not (Test-Path -LiteralPath $normalOutput -PathType Leaf)) {
        throw 'FBEConvert smoke test through Plugins\ImportEPUB.dll failed.'
    }

    $isolatedConvert = Join-Path $testDirectory 'FBEConvertCLI.exe'
    Copy-Item -LiteralPath $ConvertExecutable -Destination $isolatedConvert
    Get-ChildItem -LiteralPath $runtime -Filter '*.dll' -File | Copy-Item -Destination $testDirectory
    Copy-Item -LiteralPath (Join-Path $runtime 'Plugins\plugins.json') -Destination $isolatedPlugins
    $missingOutput = Join-Path $testDirectory 'missing-plugin.fb2'
    $reportPath = Join-Path $testDirectory 'missing-plugin.json'
    & $isolatedConvert import $SmokeEpubPath --output-file $missingOutput --report $reportPath
    if ($LASTEXITCODE -ne 5 -or (Test-Path -LiteralPath $missingOutput -PathType Leaf)) {
        throw 'FBEConvert did not reject the conversion when ImportEPUB.dll was missing.'
    }
    $report = Get-Content -LiteralPath $reportPath -Raw | ConvertFrom-Json
    if ($report.jobs.Count -ne 1 -or $report.jobs[0].message -notmatch '^The conversion plug-in is missing \(HRESULT -2147024770\)$') {
        throw "FBEConvert did not report ERROR_MOD_NOT_FOUND for the missing plug-in: $reportPath"
    }
}

Write-Host 'ImportEPUB DLL ABI and FBEConvert dependency checks passed.'
# The missing-plugin branch deliberately returns 5.
$global:LASTEXITCODE = 0
