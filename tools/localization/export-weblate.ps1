# Экспорт плоских JSON или проверка их синхронизации с production.
[CmdletBinding()]
param(
    [string]$Component,
    [string]$OutputDirectory,
    [switch]$Check
)

$ErrorActionPreference = 'Stop'
$arguments = @('export')
if ($Component) { $arguments += @('--component', $Component) }
if ($OutputDirectory) {
    $arguments += @('--output-directory', $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputDirectory))
}
if ($Check) { $arguments += '--check' }
& (Join-Path $PSScriptRoot 'Invoke-WeblateBridge.ps1') -Arguments $arguments
exit $LASTEXITCODE
