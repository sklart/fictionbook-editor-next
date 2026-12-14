# Проверяет POPUP тем же разбором мнемоник, что и импортёр.
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$python = $env:FBE_TEST_PYTHON
$prefix = @()
if (-not $python) {
    $launcher = Get-Command py.exe -ErrorAction SilentlyContinue
    if ($launcher) { $python = $launcher.Source; $prefix = @('-3') }
    else { $python = (Get-Command python).Source }
}
& $python @prefix -B (Join-Path $root 'tools/localization/weblate_quality.py') --popups (Join-Path $root 'localization/app-ui/fbe-idr-mainframe-menu.json')
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
Write-Host 'Проверены мнемоники подменю FBE.'
