<# Guards the shared row formula and icon-size fallback; runtime tests verify actual listbox geometry. #>
[CmdletBinding()]
param()
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$dialog = Get-Content -Raw -LiteralPath (Join-Path $root 'src/fbe/ScriptsToolbarCustomizeDlg.cpp')
$frame = Get-Content -Raw -LiteralPath (Join-Path $root 'src/fbe/mainfrm.cpp')
foreach ($required in @(
    'itemHeight = RowHeight()',
    'const int normal = RowHeight()',
    'IDC_SCRIPTS_TOOLBAR_CURRENT), LB_SETITEMHEIGHT, 0, RowHeight()',
    'ImageList_GetIconSize(m_scriptImages, &iconWidth, &iconHeight)',
    'Scale(m_showPanelSelector ? m_settings.GetScriptIconSize() : m_settings.GetMainToolbarIconSize())',
    'return (std::max)(Scale(28), iconHeight + Scale(8));',
    'return UiMetrics::ScaleForDpi(px, m_dpi);',
    'm_dpi = UiMetrics::DpiForWindow(m_hWnd);',
    'LB_GETITEMHEIGHT, 0, 0) == rowHeight'
)) {
    if (-not $dialog.Contains($required)) { throw "Customize row metrics contract missing: $required" }
}
if ($frame -notmatch '(?s)dialog\(m_CmdToolbar,.*?UpdateCommandToolbarItems\(items\); \}, false,' -or
    $frame -notmatch '(?s)dialog\(selected,.*?UpdateScriptToolbarItems\(id, items\); \}, true,') {
    throw 'Command and script customize dialogs must identify their toolbar type.'
}
Write-Host 'Customize row metrics contract passed.'
