<# Verifies that the installer records component ownership before uninstalling. #>
[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$nsis = Get-Content -Raw -LiteralPath (Join-Path $root 'packaging\nsis\Installer\MakeInstaller.nsi')
$unregister = Get-Content -Raw -LiteralPath (Join-Path $root 'tools\build\unregister-modern-property-handler.ps1')

function Require([string]$Text, [string]$Needle, [string]$Description) {
    if ($Text.IndexOf($Needle, [StringComparison]::Ordinal) -lt 0) {
        throw "${Description}: missing '$Needle'."
    }
}

foreach ($state in @('InstallScope', 'InstallLocation', 'CoreVersion', 'AssociationRegistered', 'ValidateVerbInstalled', 'PropertyHandlerInstalled')) {
    Require $nsis ('"' + $state + '"') "NSIS installer state"
}

Require $nsis 'ReadRegDWORD $0 ${PRODUCT_UNINST_ROOT_KEY} "${PRODUCT_UNINST_KEY}" "PropertyHandlerInstalled"' 'Property-handler uninstall state gate'
Require $nsis 'ReadRegDWORD $1 ${PRODUCT_UNINST_ROOT_KEY} "${PRODUCT_UNINST_KEY}" "AssociationRegistered"' 'Association uninstall state gate'
Require $nsis 'ReadRegDWORD $1 ${PRODUCT_UNINST_ROOT_KEY} "${PRODUCT_UNINST_KEY}" "ValidateVerbInstalled"' 'Validate-verb uninstall state gate'
if ($nsis -match 'LegacyComInstalled|UnregisterLegacyPluginIfOwned|\bRegDll\b') { throw 'Dead bundled Legacy COM installer state remains.' }
Require $nsis '!macro UnregisterPreviousBundledPluginIfOwned CLSID DLL' 'Owned old-registration migration helper'
Require $nsis 'IfFileExists "$INSTDIR\${DLL}"' 'Migration verifies old root DLL'
Require $nsis 'ReadRegStr $0 HKCU "Software\Classes\CLSID\${CLSID}\InprocServer32" ""' 'Migration verifies COM ownership'
$upgradeStart = $nsis.IndexOf('Call CheckFBERunning', [StringComparison]::Ordinal)
$upgradeEnd = $nsis.IndexOf('SetOutPath "$INSTDIR"', $upgradeStart, [StringComparison]::Ordinal)
if ($upgradeStart -lt 0 -or $upgradeEnd -le $upgradeStart) { throw 'Не найден upgrade cleanup до копирования Core.' }
$upgrade = $nsis.Substring($upgradeStart, $upgradeEnd - $upgradeStart)
foreach ($dll in 'ImportEPUB.dll','ExportHTML.dll','ExportDOCX.dll','ExportEPUB.dll') { Require $upgrade ('Delete "$INSTDIR\' + $dll + '"') "Legacy plugin root cleanup: $dll" }
foreach ($plugin in @('{3C19F5A2-2EC8-4EC7-B7A9-F4910B4CDD82}','{C3098839-EF69-4DE5-B27D-1E80051CA843}','{09B5ABFF-177E-4C03-98D0-9EF4E1C9DB56}','{36FCFB2D-C3D8-4B81-ABC1-5A09CA846515}')) { Require $upgrade ('!insertmacro UnregisterPreviousBundledPluginIfOwned "' + $plugin + '"') "Owned COM upgrade migration: $plugin" }
if ($upgrade -notmatch '(?m)^[ \t]*\$\{If\} \$DeploymentMode == "installed"\r?\n(?:[ \t]*!insertmacro UnregisterPreviousBundledPluginIfOwned .+\r?\n){4}[ \t]*\$\{EndIf\}') {
    throw 'Only Installed upgrades may unregister previous bundled COM plug-ins.'
}
Require $upgrade 'Delete "$INSTDIR\ImportEPUBLunaSVG.dll"' 'Legacy SVG helper root cleanup'
Require $nsis 'Delete "$INSTDIR\Plugins\plugins.json"' 'Plugin manifest uninstall cleanup'
Require $nsis 'RMDir "$INSTDIR\Plugins"' 'Empty Plugins directory uninstall cleanup'
Require $nsis 'Call MaintainShellIntegration' 'Coordinated shell maintenance'
Require (Get-Content -Raw -LiteralPath (Join-Path $root 'tools\build\manage-shell-integration.ps1')) 'FictionBook Editor\Shell' 'Legacy ProgramData shell path'
Require $nsis 'ShellRecoveryPending' 'Recoverable maintenance state'
Require $nsis 'Call un.ReadShellMaintenanceResult' 'Uninstall checks coordinator outcome'
Require $nsis '${If} $ShellRetainUninstaller != 1' 'Keep retry entry on incomplete cleanup'
Require $unregister 'function Test-ModernRegistrationOwned' 'Modern handler ownership check'
Require $unregister 'FOREIGN_REGISTRATION' 'Foreign handler safe-skip result'
Require $unregister 'Test-ComClassRegistrationOwned' 'Modern handler COM path check'

Write-Host 'NSIS ownership-safe uninstall contract passed.'
