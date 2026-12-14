[CmdletBinding()]
param()
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
function Read([string]$p) { Get-Content -Raw -Encoding UTF8 -LiteralPath (Join-Path $root $p) }
$spelling = Read 'src\fbe\settings\ui\SettingsSpellingPage.cpp'
if ($spelling -match 'OPENFILENAME|GetOpenFileName') { throw 'Spelling dictionary picker must use ModernFileDialog.' }
if ($spelling -notmatch 'ModernFileDialog::Request') { throw 'Spelling picker request is missing.' }
$image = Read 'src\fbe\FBEview.cpp'
if ($image -notmatch 'fbe\.image\.open_button') { throw 'Image picker must localize its Open button.' }
$rc = Read 'src\fbe\FBE.rc'
if ($rc -notmatch 'IDD_ADDIMAGE DIALOGEX 0, 0, 220, 78') { throw 'Empty-image dialog must have a wider layout.' }
$catalog = Read 'localization\app-ui\catalog.json'
$smallDialogs = Read 'localization\app-ui\fbe-small-dialogs.json'
if ($catalog -notmatch '"fbe\.image\.open_button"') { throw 'Image Open localization key is missing.' }
$hotkeys = Read 'src\fbe\settings\ui\SettingsHotkeysDlg.cpp'
$hotkeyDefaults = Read 'src\fbe\settings\hotkeys\HotkeyDefaults.cpp'
$runtime = Read 'src\fbe\RuntimeLocalization.cpp'
if ($hotkeys -match 'CompareNoCase\(L"Add to dictionary"|CompareNoCase\(L"Ignore All"') { throw 'Hotkey display names must not depend on registration-name comparisons.' }
if ($hotkeyDefaults -notmatch 'ToolsSpellAddToDict\(L"Add to dictionary",\s*IDS_HOTKEY_TOOLS_ADD_TO_DICTIONARY' -or $hotkeyDefaults -notmatch 'ToolsSpellIgnore\(L"Ignore",\s*IDS_HOTKEY_TOOLS_IGNORE_ALL') { throw 'Spelling hotkeys must have dedicated localization resource IDs.' }
if (($catalog + $smallDialogs) -notmatch 'fbe\.hotkey\.tools\.add_to_dictionary' -or ($catalog + $smallDialogs) -notmatch 'fbe\.hotkey\.tools\.ignore_all') { throw 'Spelling hotkey localization keys are missing.' }
if ($runtime -notmatch 'IDS_HOTKEY_TOOLS_ADD_TO_DICTIONARY,\s*L"fbe\.hotkey\.tools\.add_to_dictionary"' -or $runtime -notmatch 'IDS_HOTKEY_TOOLS_IGNORE_ALL,\s*L"fbe\.hotkey\.tools\.ignore_all"') { throw 'Spelling hotkey IDs are missing from g_runtimeStringBindings.' }
$sources = @($catalog | ConvertFrom-Json; $smallDialogs | ConvertFrom-Json)
foreach ($key in @('fbe.hotkey.tools.add_to_dictionary', 'fbe.hotkey.tools.ignore_all')) {
    $values = @($sources[0].seedStrings.$key.translations.'ru-RU', $sources[1].strings.$key.translations.'ru-RU')
    if (-not ($values | Where-Object { -not [string]::IsNullOrWhiteSpace($_) })) {
        throw "Missing Russian spelling hotkey translation for $key."
    }
}
Write-Host 'Modern dialog UI localization contract passed.'
