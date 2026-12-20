<# Verifies that the NSIS script keeps the three deployment branches explicit. #>
[CmdletBinding()]
param()
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$text = Get-Content -LiteralPath (Join-Path $root 'packaging\nsis\Installer\MakeInstaller.nsi') -Raw
function Require([string]$fragment) { if ($text.IndexOf($fragment, [StringComparison]::Ordinal) -lt 0) { throw "NSIS deployment mode contract is missing: $fragment" } }

foreach ($fragment in @(
    '!include "nsDialogs.nsh"',
    'Page custom DeploymentModePageCreate DeploymentModePageLeave',
    'Page custom InstallScopePageCreate InstallScopePageLeave',
    '!define FBE_DIRECTORY_NAME "${PRODUCT_NAME} x64"',
    '!define FBE_DEFAULT_CURRENT_DIRECTORY "$LOCALAPPDATA\Programs\${FBE_DIRECTORY_NAME}"',
    '!define FBE_DEFAULT_ALLUSERS_DIRECTORY "${FBE_PROGRAM_FILES}\${FBE_DIRECTORY_NAME}"',
    '!define FBE_DEFAULT_PORTABLE_DIRECTORY "$EXEDIR\${FBE_DIRECTORY_NAME} Portable"',
    'StrCpy $INSTDIR "${FBE_DEFAULT_CURRENT_DIRECTORY}"',
    'StrCpy $INSTDIR "${FBE_DEFAULT_ALLUSERS_DIRECTORY}"',
    'StrCpy $INSTDIR "${FBE_DEFAULT_PORTABLE_DIRECTORY}"',
    'ReadRegStr $INSTDIR HKCU "${PRODUCT_UNINST_KEY}" "InstallLocation"',
    'ReadRegStr $INSTDIR HKLM "${PRODUCT_UNINST_KEY}" "InstallLocation"',
    'SetShellVarContext all',
    'Function ApplyDeploymentCommandLine',
    'Var DetectedInstallScope',
    'Var DetectedCurrentInstallLocation',
    'Var DetectedAllUsersInstallLocation',
    'Function DetectExistingInstallScope',
    'ReadRegStr $DetectedAllUsersInstallLocation HKLM',
    'ReadRegStr $DetectedCurrentInstallLocation HKCU',
    'StrCpy $INSTDIR "$DetectedAllUsersInstallLocation"',
    'StrCpy $INSTDIR "$DetectedCurrentInstallLocation"',
    'Function ApplyInstallScopeSelection',
    'Function SaveInstalledModeState',
    'Function RestoreInstalledModeState',
    'StrCpy $SavedInstallScope "$InstallScope"',
    'StrCpy $SavedInstallDirectory "$INSTDIR"',
    'SectionGetFlags ${System_Integration_id} $SavedSystemIntegrationFlags',
    'SectionGetFlags ${FB2_File_Association_id} $SavedFb2AssociationFlags',
    'SectionGetFlags ${FBD_File_Association_id} $SavedFbdAssociationFlags',
    'SectionGetFlags ${FB2_Validate_Command_id} $SavedValidateFlags',
    'SectionGetFlags ${FB2_Explorer_Properties_id} $SavedExplorerFlags',
    'SectionGetFlags ${ShCutGroup_id} $SavedShortcutsFlags',
    'SectionGetFlags ${Start_Menu_ShortCuts_id} $SavedStartMenuFlags',
    'SectionGetFlags ${Desktop_ShortCut_id} $SavedDesktopFlags',
    'SectionSetFlags ${System_Integration_id} $SavedSystemIntegrationFlags',
    'SectionSetFlags ${FB2_File_Association_id} $SavedFb2AssociationFlags',
    'SectionSetFlags ${FBD_File_Association_id} $SavedFbdAssociationFlags',
    'SectionSetFlags ${FB2_Validate_Command_id} $SavedValidateFlags',
    'SectionSetFlags ${FB2_Explorer_Properties_id} $SavedExplorerFlags',
    'SectionSetFlags ${ShCutGroup_id} $SavedShortcutsFlags',
    'SectionSetFlags ${Start_Menu_ShortCuts_id} $SavedStartMenuFlags',
    'SectionSetFlags ${Desktop_ShortCut_id} $SavedDesktopFlags',
    'StrCpy $SessionCurrentInstallLocation "$INSTDIR"',
    'StrCpy $SessionAllUsersInstallLocation "$INSTDIR"',
    '"/CURRENTUSER"',
    '"/ALLUSERS"',
    '"/PORTABLE"',
    'Function EnsureAllUsersElevation',
    'Function DisablePortableIntegration',
    'SectionSetFlags ${System_Integration_id} 0',
    'SectionSetFlags ${ShCutGroup_id} 0',
    'IfSilent 0 +2',
    'SetErrorLevel 1223',
    'WriteRegStr ${PRODUCT_UNINST_ROOT_KEY} "Software\Microsoft\Windows\CurrentVersion\Uninstall\${PRODUCT_NAME}" "InstallScope" "$InstallScope"',
    'WriteRegStr ${PRODUCT_UNINST_ROOT_KEY} "${PRODUCT_UNINST_KEY}" "DisplayVersion" "${PRODUCT_VER_NUM}"',
    'ReadRegStr $ExistingMachineInstall HKLM "${PRODUCT_UNINST_KEY}" "InstallLocation"',
    'Function CheckOtherScopeConflict',
    'ReadRegStr $0 HKCU "${PRODUCT_UNINST_KEY}" "InstallLocation"',
    'ReadRegStr $0 HKLM "${PRODUCT_UNINST_KEY}" "InstallLocation"',
    '$(InstallScopeConflict)',
    '!include "DocumentAssociations.nsh"',
    '!insertmacro FbeUnregisterDocument ".fb2" "FictionBook.2" ${FBE_DOCUMENT_FB2_ICON_ID} ""',
    'StrCmp $DeploymentMode "portable" portable_core_done installed_core_state',
    'FileOpen $0 "$INSTDIR\portable.ini" w',
    'CreateDirectory "$INSTDIR\Data\Settings"',
    'CreateDirectory "$INSTDIR\Data\Scripts"',
    'CreateDirectory "$INSTDIR\Data\Dictionaries"',
    'CreateDirectory "$INSTDIR\Data\Themes"',
    'CreateDirectory "$INSTDIR\Data\Logs"',
    'CreateDirectory "$INSTDIR\Data\Diagnostics"',
    'CreateDirectory "$INSTDIR\Data\Recovery"',
    'CreateDirectory "$INSTDIR\Data\Cache"',
    'CreateDirectory "$INSTDIR\Data\Temp"',
    'Function WriteDeploymentScopeTestProbe',
    'FBE_DEPLOYMENT_TEST_SCOPE_PROBE',
    'Goto main_section_done',
    'Function ComponentsPagePre',
    'Function StartMenuPagePre'
)) { Require $fragment }
$associations = Get-Content -Raw -LiteralPath (Join-Path $root 'packaging\nsis\Installer\DocumentAssociations.nsh')
$remove = [regex]::Match($associations, '(?ms)^!macro FbeUnregisterDocument .*?^!macroend').Value
if ($remove -notmatch 'ReadRegStr \$0 SHCTX "Software\\Classes\\\$\{PROGID\}\\shell\\Edit\\Command" ""\s+\$\{If\} \$0 == ''"\$INSTDIR\\FBE\.exe" "%1"''' -or
    $remove -notmatch 'DeleteRegValue SHCTX "Software\\Classes\\\$\{PROGID\}\\shell\\Edit\\Command" ""' -or
    $remove -notmatch 'DeleteRegKey /ifempty SHCTX "Software\\Classes\\\$\{PROGID\}\\shell\\Edit"') {
    throw 'Association removal must check the installed command and keep unrelated registry entries.'
}
Write-Host 'NSIS deployment modes contract passed.'
