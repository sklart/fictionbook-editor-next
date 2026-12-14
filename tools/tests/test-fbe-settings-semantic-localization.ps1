[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$catalog = Get-Content -Raw -LiteralPath (Join-Path $root 'localization\app-ui\fbe-small-dialogs.json') | ConvertFrom-Json
$translations = @{
	'fbe.dialog.idd_setting_other.check_scripts_on_startup' = @{ resource = 'IDD_SETTINGS_ADVANCED'; targetId = 'IDC_CHECK_SCRIPTS_ON_STARTUP' }
    'fbe.dialog.idd_setting_other.keep_manual' = @{ resource = 'IDD_SETTINGS_GENERAL'; targetId = 'IDC_KEEP' }
    'fbe.dialog.idd_setting_other.restore_position' = @{ resource = 'IDD_SETTINGS_GENERAL'; targetId = 'IDC_RESTORE_POS' }
    'fbe.dialog.idd_setting_other.clear_images' = @{ resource = 'IDD_SETTINGS_IMAGES'; targetId = 'IDC_OPTIONS_CLEARIMGS' }
    'fbe.dialog.idd_setting_other.image_settings' = @{ resource = 'IDD_SETTINGS_IMAGES'; targetId = 'IDC_SETTINGS_OTHER_PASTE' }
    'fbe.settings.editor.nbsp_label' = @{ resource = 'IDD_SETTINGS_EDITOR'; targetId = '' }
}

$languages = @($catalog.targetLanguages)
foreach($key in $translations.Keys) {
    $expected = $translations[$key]
    $entry = $catalog.strings.$key
    if(-not $entry -or $entry.resource -ne $expected.resource -or $entry.targetId -ne $expected.targetId) { throw "Semantic localization metadata mismatch: $key" }
    for($index = 0; $index -lt $languages.Count; ++$index) {
        if([string]::IsNullOrWhiteSpace($entry.translations.($languages[$index]))) { throw "Missing settings localization: $key / $($languages[$index])" }
    }
}
Write-Host 'Settings semantic localization passed.'
