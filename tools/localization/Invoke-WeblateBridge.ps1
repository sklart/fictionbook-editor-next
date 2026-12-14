# Общий запуск Python для инструментов Weblate.
param([string[]]$Arguments)

$ErrorActionPreference = 'Stop'
if ($env:FBE_TEST_PYTHON) {
    $python = $env:FBE_TEST_PYTHON
    $prefix = @()
}
elseif ($command = Get-Command py.exe -ErrorAction SilentlyContinue) {
    $python = $command.Source
    $prefix = @('-3')
}
else {
    $python = (Get-Command python -ErrorAction Stop).Source
    $prefix = @()
}
& $python @prefix -B (Join-Path $PSScriptRoot 'weblate_bridge.py') @Arguments
exit $LASTEXITCODE
