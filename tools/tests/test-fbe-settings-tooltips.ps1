[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$tooltips = Get-Content -Raw -LiteralPath (Join-Path $root 'src\fbe\settings\ui\SettingsTooltips.h')

foreach($contract in @(
	'void\s+Initialize\(\s*HWND\s+owner,\s*DWORD\s+style\s*=\s*0\s*\)',
	'RECT\s+tipBounds\s*=\s*\{\s*\};\s*m_tooltips\.Create\(owner,\s*tipBounds,\s*NULL,\s*WS_POPUP\s*\|\s*TTS_ALWAYSTIP\s*\|\s*style\)',
	'ATLASSERT\(m_tooltips\.IsWindow\(\)\)',
	'm_tooltips\.Activate\(TRUE\)',
	'CToolInfo\s+toolInfo\(TTF_SUBCLASS,\s*control,\s*0,\s*NULL,\s*text\.GetBuffer\(\)\)',
	'm_tooltips\.AddTool\(&toolInfo\)',
	'AddDisabledControlArea',
	'CToolInfo\s+toolInfo\(TTF_SUBCLASS,\s*m_owner,\s*id,\s*&rect,\s*text\.GetBuffer\(\)\)'))
{
	if($tooltips -notmatch $contract) { throw "Missing Settings tooltip delivery contract: $contract" }
}

$search = Get-Content -Raw -LiteralPath (Join-Path $root 'src\fbe\SearchReplace.h')
if ($search -notmatch 'm_tooltips\.Initialize\(\s*tooltipOwner,\s*IsSourceSearch\(\)\s*\?\s*TTS_NOANIMATE\s*\|\s*TTS_NOFADE\s*:\s*0\s*\)') {
	throw 'XML search tooltip creation must add the animation flags only in Source.'
}

foreach($pageContract in @{
	'SettingsGeneralPage.cpp' = @('general.backup', 'general.full_path', 'general.script_icon_size')
	'SettingsEditorPage.cpp' = @('editor.font', 'editor.nbsp')
	'SettingsSourcePage.cpp' = @('source.font', 'source.wrap', 'source.syntax', 'source.eol', 'source.whitespace', 'source.line_numbers')
	'SettingsImagesPage.cpp' = @('images.paste_format', 'images.paste_quality')
	'SettingsSpellingPage.cpp' = @('spelling.custom_dictionary')
	'SettingsHotkeysDlg.cpp' = @('hotkeys.layout')
	'SettingsWordsDlg.cpp' = @('words.list', 'words.new')
	'SettingsAdvancedPage.cpp' = @('advanced.scripts_folder', 'advanced.fast_mode')
}.GetEnumerator())
{
	$pageText = Get-Content -Raw -LiteralPath (Join-Path $root (Join-Path 'src\fbe\settings\ui' $pageContract.Key))
	foreach($key in $pageContract.Value)
	{
		if($pageText -notmatch [regex]::Escape($key)) { throw "Settings tooltip registration is missing for $($pageContract.Key): $key" }
	}
}

Write-Host 'Settings tooltip delivery contract passed.'
