[CmdletBinding()]
param([Parameter(Mandatory)][ValidateSet('clang-tidy','cppcheck')][string]$Tool)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$scratch = (New-Item -ItemType Directory -Force (Join-Path $root "out/tests/static-analysis/$Tool/canary")).FullName
$positive = Join-Path $scratch 'canary.cpp'
$negative = Join-Path $scratch 'invalid.cpp'
'int Canary() { int* p = nullptr; return *p; }' | Set-Content -LiteralPath $positive -Encoding ascii
'#error expected_analyzer_infrastructure_failure' | Set-Content -LiteralPath $negative -Encoding ascii
if ($Tool -eq 'clang-tidy') {
    $llvm = & (Join-Path $PSScriptRoot 'prepare-tool.ps1') -Tool llvm
    $analyzer = Join-Path $llvm 'bin/clang-tidy.exe'
    $configuration = '--config-file=' + (Join-Path $root '.clang-tidy')
    $arguments = @($configuration, '--quiet')
    $flags = @('--','--target=i686-pc-windows-msvc','-std=c++17')
    $finding = (& $analyzer @arguments $positive @flags 2>&1) -join "`n"
    if ($LASTEXITCODE -or $finding -notmatch 'clang-analyzer-core.NullDereference') { throw 'Clang-Tidy missed the control defect.' }
    $failure = (& $analyzer @arguments $negative @flags 2>&1) -join "`n"
    if (!$LASTEXITCODE -or $failure -notmatch 'expected_analyzer_infrastructure_failure') { throw 'Clang-Tidy did not fail on an invalid input.' }
} else {
    @'
import sys
sys.path.insert(0, sys.argv[1])
from static_analysis import category

for rule in ("containerOutOfBounds", "negativeIndex", "shiftNegative", "invalidFunctionArg", "uninitvar", "zerodiv", "zerodivcond"):
    if category(rule, "warning") != "defect":
        raise RuntimeError(f"Native Cppcheck severity change weakened the gate for {rule}.")
'@ | python - $PSScriptRoot
    if ($LASTEXITCODE) { throw 'Cppcheck defect classification contract failed.' }
    $cppcheck = & (Join-Path $PSScriptRoot 'prepare-tool.ps1') -Tool cppcheck
    $analyzer = Join-Path $cppcheck 'cppcheck.exe'
    $arguments = @('--platform=win32W','--library=windows','--std=c++17','--enable=warning','--xml','--xml-version=2','--quiet')
    $finding = (& $analyzer @arguments $positive 2>&1) -join "`n"
    if ($LASTEXITCODE -or $finding -notmatch 'id="nullPointer"') { throw 'Cppcheck missed the control defect.' }
    $failure = (& $analyzer @arguments $negative 2>&1) -join "`n"
    if ($failure -notmatch 'id="preprocessorErrorDirective"' -or $failure -notmatch 'expected_analyzer_infrastructure_failure') {
        throw 'Cppcheck did not record an infrastructure diagnostic for an invalid input.'
    }
}
$finding | Set-Content -LiteralPath (Join-Path $scratch 'positive.log') -Encoding utf8
$failure | Set-Content -LiteralPath (Join-Path $scratch 'negative.log') -Encoding utf8
Write-Host "$Tool canary PASS: known null dereference and invalid input."
exit 0
