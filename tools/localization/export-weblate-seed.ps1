# Совместимое имя команды. Использует текущий плоский формат Weblate.
[CmdletBinding()]
param(
    [string]$OutputDirectory = (Join-Path $PSScriptRoot '../../out/localization/weblate-seed')
)

& (Join-Path $PSScriptRoot 'export-weblate.ps1') -OutputDirectory $OutputDirectory
exit $LASTEXITCODE
