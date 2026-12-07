[CmdletBinding()]
param(
    [Parameter(Mandatory)][ValidateSet('coverage','tracy')][string]$Mode,
    [Parameter(Mandatory)][string]$OutputDirectory,
    [Parameter(Mandatory)]$Toolchain
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$out = (Resolve-Path -LiteralPath $OutputDirectory).Path
if ($out -ne (Join-Path $root "out\$Mode\Release")) { throw "Unexpected diagnostic output: $out." }
$modules = @('FBE.exe','FBEConvertCLI.exe','FBV.exe','FBShell.dll','Plugins/ExportHTML.dll',
    'Plugins/ExportDOCX.dll','Plugins/ExportEPUB.dll','Plugins/ImportEPUB.dll',
    'Plugins/ImportEPUBLunaSVG.dll','Plugins/ImportFB3.dll','Plugins/ExportFB3.dll')
$marker = "FBE_$($Mode.ToUpperInvariant())_DIAGNOSTIC_BUILD"
$records = @(foreach ($name in $modules) {
    $module = Join-Path $out $name
    $data = [Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes($module))
    if (!$data.Contains($marker)) { throw "Diagnostic marker missing from $name." }
    if ($Mode -eq 'coverage' -and !$data.Contains('.lcovmap')) { throw "Coverage mapping missing from $name." }
    @{ path=$name; sha256=(Get-FileHash -LiteralPath $module).Hash }
})
$head = & git -C $root rev-parse HEAD
if ($LASTEXITCODE -or $head -notmatch '^[0-9a-f]{40}$') { throw 'Cannot determine diagnostic build source revision.' }
$sourceChanges = @(& git -C $root -c diff.ignoreSubmodules=all status --porcelain -- src runtime tools/msbuild)
if ($LASTEXITCODE) { throw 'Cannot determine diagnostic build source status.' }
@{
    schemaVersion=1; mode=$Mode; commit=$head; sourceChanges=$sourceChanges
    utc=[DateTime]::UtcNow.ToString('o'); publishable=$false; architecture='Win32'
    toolchain=$Toolchain; modules=$records
    uninstrumented=@('Windows and MSHTML','JScript runtime code','Scintilla and Lexilla','Hunspell and PCRE2',
        'libarchive and compression libraries','vendored image codecs','NSIS and UAC')
} | ConvertTo-Json -Depth 10 | Set-Content -LiteralPath (Join-Path $out "fbe-$Mode.json") -Encoding utf8
