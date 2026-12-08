[CmdletBinding()]
param([string]$ConvertExecutable, [string[]]$Case)
$ErrorActionPreference='Stop'
if (!$ConvertExecutable) { $ConvertExecutable = Join-Path $PSScriptRoot '../../out/Release/FBEConvertCLI.exe' }
if (!(Test-Path -LiteralPath $ConvertExecutable -PathType Leaf)) {throw "Missing FBEConvertCLI.exe: $ConvertExecutable"}
$launcher=Get-Command py.exe -ErrorAction SilentlyContinue
if ($launcher) {
    & $launcher.Source -3 (Join-Path $PSScriptRoot 'test-import-epub-fidelity.py') --converter $ConvertExecutable -v @Case
} elseif ($env:FBE_TEST_PYTHON) {
    if (!(Test-Path -LiteralPath $env:FBE_TEST_PYTHON -PathType Leaf)) { throw 'FBE_TEST_PYTHON must name a Python 3 executable.' }
    & $env:FBE_TEST_PYTHON (Join-Path $PSScriptRoot 'test-import-epub-fidelity.py') --converter $ConvertExecutable -v @Case
} else {
    throw 'The short EPUB fixtures require py.exe or a Python 3 executable in FBE_TEST_PYTHON.'
}
if ($LASTEXITCODE -ne 0) {throw 'EPUB content fidelity regressions failed'}
