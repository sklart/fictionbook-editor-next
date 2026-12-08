<#
.SYNOPSIS
Guards table toolbar image-list, UpdateUI and disabled drawing integration.
#>
[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$cpp = Get-Content -Raw -LiteralPath (Join-Path $repoRoot 'src\fbe\mainfrm.cpp')
$header = Get-Content -Raw -LiteralPath (Join-Path $repoRoot 'src\fbe\mainfrm.h')
$runtimeUi = Get-Content -Raw -LiteralPath (Join-Path $repoRoot 'src\fbe\ui\MainFrameRuntimeUi.inl')
$factory = Get-Content -Raw -LiteralPath (Join-Path $repoRoot 'src\fbe\toolbars\ToolbarFactory.cpp')
$bitmapScaler = Get-Content -Raw -LiteralPath (Join-Path $repoRoot 'src\fbe\toolbars\ToolbarBitmapScaling.h')
$tableCatalog = Get-Content -Raw -LiteralPath (Join-Path $repoRoot 'src\fbe\toolbars\TableToolbarCommands.cpp')

$selectControls = [regex]::Match($cpp, 'LRESULT\s+CMainFrame::OnSelectCtl\([\s\S]*?\r?\n}\r?\n\r?\nLRESULT\s+CMainFrame::OnNextItem').Value
if ([string]::IsNullOrWhiteSpace($selectControls)) { throw 'Unable to locate attribute-band selection handler.' }
foreach ($tableControl in @('ID_SELECT_IDT', 'ID_SELECT_STYLET', 'ID_SELECT_STYLE')) {
    if ($selectControls -notmatch "(?s)case\s+$tableControl\s*:.*?ATL_IDW_BAND_FIRST\s*\+\s*4") {
        throw "$tableControl must reveal the first table attribute band (+4), not the links/image band."
    }
}

$bitmapHelper = [regex]::Match($factory, '(?s)int ToolbarFactory::AddBitmapFromModule\(.*?return imageIndex;\s*\}')
if (-not $bitmapHelper.Success -or
    $bitmapHelper.Value -notmatch 'LoadImage\(module, MAKEINTRESOURCE\(bitmapResourceId\)' -or
    $bitmapHelper.Value -notmatch 'toolbar\.GetImageList\(\)' -or
	$bitmapHelper.Value -notmatch 'CreateAlphaBitmap\(source, 24, 24\)' -or
    $bitmapHelper.Value -notmatch 'ImageList_Add\(toolbar\.GetImageList\(\), alpha, NULL\)') {
    throw 'Table toolbar bitmap helper must append a 24x24 alpha bitmap through the owned image list.'
}
$menuBitmapHelper = [regex]::Match($cpp, '(?s)static bool AddCommandBarBitmapFromModule\(.*?return added != FALSE;\s*\}')
if (-not $menuBitmapHelper.Success -or
	$menuBitmapHelper.Value -notmatch 'const COLORREF previousMask = commandBar\.SetImageMaskColor\(RGB\(255, 0, 255\)\)' -or
	$menuBitmapHelper.Value -notmatch '(?s)SetImageMaskColor\(RGB\(255, 0, 255\)\).*?commandBar\.AddBitmap\(bitmap, commandId\).*?commandBar\.SetImageMaskColor\(previousMask\)') {
	throw 'WTL table-menu bitmap registration must scope the exact magenta mask to AddBitmap and restore the prior mask.'
}
if ($menuBitmapHelper.Value -match 'm_clrMask') {
	throw 'WTL table-menu bitmap registration must not modify CCommandBarCtrl global m_clrMask directly.'
}
if ($bitmapScaler -notmatch '(?s)HBITMAP CreateAlphaBitmapCell\(.*?biBitCount = 32.*?bytesPerPixel.*?alpha == 0 \|\| \(blue == 0xFF && green == 0x00 && red == 0xFF\).*?return target;' -or
    $factory -notmatch 'return ToolbarBitmapScaling::CreateAlphaBitmapCell\(source, cellSize, cellIndex\)') {
	throw 'Command and table toolbar bitmap conversion must create 32-bit alpha pixels using only the exact magenta transparency key.'
}
$commandImageFactory = [regex]::Match($factory, '(?ms)^bool ToolbarFactory::CreateCommandToolbarImages\(.*?(?=^bool ToolbarFactory::ApplyCommandToolbarMetrics\()').Value
if ($commandImageFactory -notmatch 'documentTreeResources\[\] = \{ IDR_DOCUMENT_TREE, IDB_DOCUMENT_TREE_30, IDB_DOCUMENT_TREE_36, IDB_DOCUMENT_TREE_42, IDB_DOCUMENT_TREE_HIRES \}' -or
    $commandImageFactory -notmatch '(?s)documentTreeNativeSize = documentTreeHighResolution.*?sourceSize = lastScriptHighResolution \? 48 : documentTreeHighResolution \? \(documentTreeNativeSize \? imageSize : 48\).*?ownedImages\.Create\(imageSize, imageSize, ILC_COLOR32,.*?CreateAlphaBitmapCell\(source, sourceSize, index\).*?lastScriptHighResolution \|\| documentTreeHighResolution \|\| mainToolbar.*?ToolbarBitmapScaling::ScaleHighResolutionAlphaBitmap\(alpha, sourceSize, imageSize, areaCoverage\).*?ScaleLegacyToolbarAlphaBitmap\(alpha, sourceSize, imageSize\).*?ImageList_Add\(') {
    throw 'Command-toolbar images must select native-size document icons and scale cells through the shared ARGB pipeline.'
}
if ($commandImageFactory -notmatch 'classicMainToolbar = mainToolbar && effectiveDpi == 96 && baseImageSize == 24' -or
    $commandImageFactory -notmatch 'areaCoverage = mainToolbar && \(sourceSize > imageSize \|\| formattingGlyph \|\| command == ID_STYLE_SUBTITLE\)') {
    throw 'The main toolbar must retain the classic BMP and area-scale restored and formatting glyphs.'
}
if ($commandImageFactory -match '\bImageList_(?:LoadImage|GetIcon|AddIcon)\s*\(|\bILC_COLOR32\s*\|\s*ILC_MASK\b') {
	throw 'Command-toolbar ARGB images must not recompose a mask through the legacy image-list/icon path.'
}
if ($factory -notmatch '(?s)HBITMAP ScaleLegacyToolbarAlphaBitmap\(.*?targetSize < sourceSize \* 2.*?const int offset = \(targetSize - sourceSize\) / 2.*?sourcePixels\[y \* sourceSize \+ x\].*?y \* sourceSize\) / targetSize.*?return scaled;' -or
    $factory -notmatch 'CreateScaledLegacyToolbarAlphaBitmap\(HBITMAP source, int sourceSize, int targetSize\).*?ScaleLegacyToolbarAlphaBitmap' -or
    $factory -notmatch 'HBITMAP ToolbarFactory::CreateScaledAlphaBitmap\(HBITMAP source, int sourceSize, int targetSize\) \{ return ScaleAlphaBitmap\(') {
    throw 'Legacy toolbar scaling must retain its existing fractional-DPI behavior, while table bitmaps retain the premultiplied ARGB scaler.'
}
foreach ($forbidden in @('connectedCanvas', 'edge-connected', 'pending.Enqueue', 'maximum =', 'minimum =')) {
    if ($factory.Contains($forbidden) -or $bitmapScaler.Contains($forbidden)) { throw "Table toolbar alpha conversion must not use a brightness or flood-fill heuristic: $forbidden" }
}
if ($factory -notmatch '(?s)HWND ToolbarFactory::CreateCommandToolbarCtrl\(.*?UINT dpi.*?CreateCommandToolbarImages\(ownedImages, toolbarResourceId, dpi, baseImageSize\).*?ApplyCommandToolbarMetrics\(window, toolbarResourceId, dpi, baseImageSize\).*?TB_SETIMAGELIST.*?TB_ADDBUTTONS') {
    throw 'Command toolbar must install its current-DPI owned image list and geometry before adding buttons.'
}
if ($factory -notmatch 'CommandToolbarImageSize' -or $factory -notmatch 'CreateCommandToolbarImages' -or $cpp -notmatch 'RebuildCommandToolbarImages\(newDpi\)') {
    throw 'Command toolbar must rebuild its owned DPI-aware image list on WM_DPICHANGED.'
}
if ($factory -match 'TB_SETBITMAPSIZE[^\r\n]*MAKELONG\(24, 24\)') { throw 'Runtime command-toolbar geometry must not be fixed to 24px.' }
if ($cpp -match 'EnsureToolbarImageListHasMask') { throw 'Delayed command-toolbar image-list reconstruction must not remain.' }
foreach ($required in @('CreateScaledAlphaBitmap(source, 16, UiMetrics::ScaleForDpi(16, _Settings.InterfaceIconDpi(dpi)))', 'RebuildOwnedNativeMenuBitmaps', 'RebuildOwnedNativeMenuBitmaps(ATL::_AtlBaseModule.GetModuleInstance(), newDpi)')) {
    if (-not $cpp.Contains($required)) { throw "Missing DPI-aware table menu bitmap contract: $required" }
}if ($header -notmatch 'CImageList\s+m_commandToolbarImages') {
    throw 'CMainFrame must explicitly own the command toolbar image list.'
}
if ($cpp -notmatch '(?s)const UINT iconDpi = _Settings\.InterfaceIconDpi\(UiMetrics::DpiForWindow\(m_hWnd\)\);\s*m_CmdToolbar = ToolbarFactory::CreateCommandToolbarCtrl\(m_hWnd, m_commandToolbarImages, IDR_MAINFRAME, iconDpi,.*?InitToolBar\(m_CmdToolbar, IDR_MAINFRAME\)') {
    throw 'The owned image list must be installed during command toolbar creation while InitToolBar retains customization metadata.'
}
if ($cpp -notmatch '(?s)LRESULT CMainFrame::OnDestroy\(.*?m_CmdToolbar\.SetImageList\(NULL\).*?m_commandToolbarImages\.Destroy\(\)') {
    throw 'OnDestroy must detach the owned image list before destroying it.'
}
foreach ($forbidden in @('TB_ADDBITMAP', 'ImageList_Replace', 'SetDisabledImageList', 'TB_SETDISABLEDIMAGELIST')) {
    if ($cpp.Contains($forbidden)) { throw "Command toolbar implementation must not use $forbidden." }
}
if ($bitmapHelper.Value.Contains('maskOneCount')) { throw 'Table toolbar bitmap helper must not retain the redundant mask-one counter.' }

if ($runtimeUi -notmatch '(?s)LRESULT CMainFrame::OnCommandToolbarCustomDraw\(.*?isCommandToolbar\s*=\s*pnmh->hwndFrom == m_CmdToolbar\.m_hWnd.*?isScriptsToolbar\s*=\s*pnmh->hwndFrom == m_ScriptsToolbar\.m_hWnd.*?!isCommandToolbar && !isScriptsToolbar && !isContextAttributeBar.*?isCommandToolbar && \(IsTableToolbarCommand\(commandId\) \|\|.*?commandId == ID_VIEW_DESC \|\| commandId == ID_VIEW_BODY \|\| commandId == ID_VIEW_SOURCE\) &&\s*disabled.*?TB_GETBITMAP.*?DrawThemeParentBackground.*?return ToolbarFactory::DrawToolbarImage\(imageList, imageIndex, customDraw->nmcd.hdc, rect, true\)\s*\? CDRF_SKIPDEFAULT : CDRF_DODEFAULT' -or
    $header -notmatch 'NOTIFY_CODE_HANDLER\(NM_CUSTOMDRAW, OnCommandToolbarCustomDraw\)') {
    throw 'Toolbar custom draw must delegate disabled table and Description/Body/Source icons and fall back to native painting on failure.'
}
if ($factory -notmatch '(?ms)^bool ToolbarFactory::DrawToolbarImage\((?:(?!^\}).)*?draw\.fState = disabled \? ILS_SATURATE : ILS_NORMAL;\s*return ::ImageList_DrawIndirect\(&draw\) != FALSE;') {
    throw 'Toolbar drawing helper must grayscale disabled images and return the ImageList_DrawIndirect result.'
}
if ($cpp -notmatch '(?s)GetRuntimeToolbarToolTipText\(UINT commandId\).*?kTableToolbarCommands.*?FbeLoadRuntimeStringByKey\(command\.localizationKey, command\.fallbackText\)' -or
    $runtimeUi -notmatch '(?s)OnRuntimeToolTipTextA.*?GetRuntimeToolbarToolTipText\(static_cast<UINT>\(idCtrl\)\)' -or
    $runtimeUi -notmatch '(?s)OnRuntimeToolTipTextW.*?GetRuntimeToolbarToolTipText\(static_cast<UINT>\(idCtrl\)\)') {
    throw 'Table toolbar tooltips must use the runtime-localized command captions in both ANSI and Unicode notifications.'
}
if ($cpp -notmatch '(?s)GetRuntimeToolbarToolTipText\(UINT commandId\).*?FindRuntimeMainFrameMenuCommandKey\(commandId\).*?FbeLoadRuntimeStringByKey\(key, fallback\).*?StripMenuMnemonics') {
    throw 'Regular command-toolbar tooltips must use the same runtime-localized menu key instead of an English string-table fallback.'
}
foreach ($forbidden in @('TBCDRF_BLENDICON', 'TBCDRF_NOETCHEDEFFECT', 'DrawState', 'SetDisabledImageList', 'TB_SETDISABLEDIMAGELIST')) {
    if ($cpp.Contains($forbidden) -or $header.Contains($forbidden)) { throw "Forbidden table toolbar drawing workaround remains: $forbidden." }
}

$tableCommands = @(
    'ID_TABLE_INSERT_ROW_ABOVE', 'ID_TABLE_INSERT_ROW_BELOW', 'ID_TABLE_DELETE_ROW',
    'ID_TABLE_INSERT_COLUMN_LEFT', 'ID_TABLE_INSERT_COLUMN_RIGHT', 'ID_TABLE_DELETE_COLUMN',
    'ID_TABLE_MAKE_HEADER_CELLS', 'ID_TABLE_MAKE_NORMAL_CELLS', 'ID_TABLE_DELETE_TABLE'
)
foreach ($command in $tableCommands) {
    if ($header -notmatch "UPDATE_ELEMENT\($command,\s*UPDUI_MENUPOPUP\|UPDUI_TOOLBAR\)") {
        throw "$command must be registered as both menu popup and toolbar UI."
    }
}
if ($cpp -match 'm_CmdToolbar\.EnableButton\(tableCommands\[') { throw 'Table buttons must use CUpdateUI instead of manual EnableButton.' }

foreach ($required in @('TBIF_IMAGE', 'm_table_toolbar_image_indices[index]', 'DeploymentContext::RegistryPersistenceAllowed()', 'm_CmdToolbar.RestoreState', 'm_CmdToolbar.SaveState')) {
    if (-not $cpp.Contains($required)) { throw "Missing table toolbar persistence contract: $required" }
}

$resourceDirectory = Join-Path $repoRoot 'src\fbe\res'
$toolbarBitmapPaths = Get-ChildItem -LiteralPath $resourceDirectory -Filter 'table_toolbar_*.bmp'
$menuBitmapPaths = @('delete_table.bmp', 'insert_row_above.bmp', 'insert_row_below.bmp', 'delete_row.bmp', 'insert_column_left.bmp',
	'insert_column_right.bmp', 'delete_column.bmp', 'make_header_cells.bmp', 'make_normal_cells.bmp') |
	ForEach-Object { Get-Item -LiteralPath (Join-Path $resourceDirectory $_) }
if ($toolbarBitmapPaths.Count -ne 9) { throw "Expected 9 table toolbar bitmaps, found $($toolbarBitmapPaths.Count)." }
if ($menuBitmapPaths.Count -ne 9) { throw "Expected 9 table menu bitmaps, found $($menuBitmapPaths.Count)." }
$disabledBitmapPaths = Get-ChildItem -LiteralPath $resourceDirectory -Filter 'table_toolbar_*_disabled.bmp'
if ($disabledBitmapPaths.Count -ne 0) { throw 'Disabled table toolbar bitmaps must not be present; disabled rendering is generated programmatically.' }
$operationColors = @{
	'insert_row_above.bmp' = @(45, 170, 100)
	'insert_row_below.bmp' = @(45, 170, 100)
	'delete_table.bmp' = @(205, 70, 70)
	'delete_row.bmp' = @(205, 70, 70)
	'insert_column_left.bmp' = @(45, 170, 100)
	'insert_column_right.bmp' = @(45, 170, 100)
	'delete_column.bmp' = @(205, 70, 70)
	'make_header_cells.bmp' = @(65, 130, 190)
	'make_normal_cells.bmp' = @(110, 165, 195)
}
$neutralColors = @('220,225,230', '195,205,215')
$gridColor = '70,78,88'

function Assert-TableBitmapSet([System.IO.FileInfo[]]$paths, [int]$expectedSize, [string]$setName) {
foreach ($path in $paths) {
    $bytes = [IO.File]::ReadAllBytes($path.FullName)
    if ($bytes.Length -lt 54 -or $bytes[0] -ne [byte][char]'B' -or $bytes[1] -ne [byte][char]'M') { throw "$($path.Name) is not a valid BMP." }
    $width = [BitConverter]::ToInt32($bytes, 18)
    $signedHeight = [BitConverter]::ToInt32($bytes, 22)
    $height = [Math]::Abs($signedHeight)
    if ($width -ne $expectedSize -or $height -ne $expectedSize) { throw "$($path.Name) must be ${expectedSize}x${expectedSize}, got ${width}x${height}." }
    $bitCount = [BitConverter]::ToInt16($bytes, 28)
    if ($bitCount -ne 24) { throw "$($path.Name) must be a 24-bpp BMP, got $bitCount bpp." }

    $pixelOffset = [BitConverter]::ToInt32($bytes, 10)
    $rowStride = [int]([Math]::Ceiling(($width * $bitCount) / 32.0) * 4)
    if ($pixelOffset -lt 54 -or $pixelOffset + ($rowStride * $height) -gt $bytes.Length) { throw "$($path.Name) has invalid BMP pixel data." }
	$keyPixels = 0
	$opaquePixels = 0
	$neutralPixels = 0
	$gridXs = [System.Collections.Generic.HashSet[int]]::new()
	$gridYs = [System.Collections.Generic.HashSet[int]]::new()
	$operationPixels = 0
	$operationName = $path.Name -replace '^table_toolbar_'
	$operation = ($operationColors[$operationName] -join ',')
	for ($y = 0; $y -lt $height; $y++) {
        $rowStart = $pixelOffset + ($y * $rowStride)
        for ($x = 0; $x -lt $width; $x++) {
            $pixelStart = $rowStart + ($x * 3)
			$color = "$($bytes[$pixelStart + 2]),$($bytes[$pixelStart + 1]),$($bytes[$pixelStart])"
			if ($color -eq '255,0,255') { ++$keyPixels; continue }
			++$opaquePixels # CreateAlphaBitmap assigns alpha=255 to every non-key pixel.
			if ($neutralColors -contains $color) { ++$neutralPixels }
			if ($color -eq $gridColor) { [void]$gridXs.Add($x); [void]$gridYs.Add($y) }
			if ($color -eq $operation) { ++$operationPixels }
        }
    }
	if ($keyPixels -lt ($expectedSize * 3) -or $opaquePixels -lt ($expectedSize * 3)) { throw "$setName $($path.Name) must use magenta only as a surrounding transparency key, not as its glyph." }
	if ($operationName -ne 'delete_table.bmp' -and $neutralPixels -lt 18) { throw "$setName $($path.Name) must retain opaque neutral table cells after alpha conversion." }
	if ($gridXs.Count -lt 4 -or $gridYs.Count -lt 4) { throw "$($path.Name) is not a full table grid; a colored strip is insufficient." }
	if ($operationPixels -lt 8) { throw "$($path.Name) must visibly distinguish its table operation with the assigned colour." }
}
}
Assert-TableBitmapSet $toolbarBitmapPaths 24 'toolbar'
Assert-TableBitmapSet $menuBitmapPaths 16 'menu'

Write-Host 'Table toolbar native bitmap and UpdateUI contract passed.'
