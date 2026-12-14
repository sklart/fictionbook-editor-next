# Предпросмотр по умолчанию. Отчёт JSON пишется в stdout.
[CmdletBinding(DefaultParameterSetName='Revision')]
param(
    [Parameter(Mandatory)][string]$BaseRef,
    [Parameter(Mandatory, ParameterSetName='Revision')][string]$IncomingRef,
    [Parameter(Mandatory, ParameterSetName='Directory')][string]$InputDirectory,
    [string]$Component,
    [string]$Locale,
    [switch]$Check,
    [switch]$Apply
)

$ErrorActionPreference = 'Stop'
if ($Check -and $Apply) { throw 'Параметры -Check и -Apply взаимоисключающие.' }
$arguments = @('import', '--base-ref', $BaseRef)
if ($IncomingRef) { $arguments += @('--incoming-ref', $IncomingRef) }
else {
    $arguments += @('--input-directory', $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($InputDirectory))
}
if ($Component) { $arguments += @('--component', $Component) }
if ($Locale) { $arguments += @('--locale', $Locale) }
if ($Check) { $arguments += '--check' }
if ($Apply) { $arguments += '--apply' }
& (Join-Path $PSScriptRoot 'Invoke-WeblateBridge.ps1') -Arguments $arguments
exit $LASTEXITCODE
