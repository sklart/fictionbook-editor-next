[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$source = Get-Content -Raw -LiteralPath (Join-Path $repoRoot 'src\fbe\FBEview.cpp')
$header = Get-Content -Raw -LiteralPath (Join-Path $repoRoot 'src\fbe\FBEview.h')
$controller = Get-Content -Raw -LiteralPath (Join-Path $repoRoot 'src\fbe\search\DesignSearchController.h')
$searchReplace = Get-Content -Raw -LiteralPath (Join-Path $repoRoot 'src\fbe\SearchReplace.h')
$viewport = Get-Content -Raw -LiteralPath (Join-Path $repoRoot 'src\fbe\search\SearchViewportResults.h')
$pane = Get-Content -Raw -LiteralPath (Join-Path $repoRoot 'src\fbe\FindResultsPane.cpp')
$generation = Get-Content -Raw -LiteralPath (Join-Path $repoRoot 'src\fbe\search\SearchDocumentGeneration.h')

function Assert-Contains([string]$text, [string]$pattern, [string]$description) {
    if ($text -notmatch $pattern) { throw "Missing $description." }
}

function Assert-NotContains([string]$text, [string]$pattern, [string]$description) {
    if ($text -match $pattern) { throw "Unexpected $description." }
}

Assert-Contains $header 'CSearchHighlightOverlay\*\s+m_search_highlight_overlay' 'overlay ownership boundary'
Assert-Contains $header 'DesignSearchController\s+m_design_search' 'editor-owned Design search runtime'
Assert-Contains $controller 'AU::Search::SearchDocumentGeneration\s+m_generation' 'controller-owned semantic search generation'
Assert-Contains $generation 'Only a content/structure mutation or a full' 'semantic generation contract'
Assert-Contains $generation 'void Advance\(\)' 'semantic generation advance operation'
$searchGeneration = [regex]::Match($source, '(?ms)^void CFBEView::AdvanceSearchDocumentGeneration\(.*?^}').Value
Assert-Contains $searchGeneration 'm_design_search\.Advance\(' 'semantic generation invalidation'
Assert-NotContains $searchGeneration 'GetVersionNumber\(\)' 'MSHTML layout version used as a Search Core semantic generation'
Assert-Contains $source 'class\s+CSearchHighlightOverlay' 'native highlight overlay'
Assert-Contains $source 'WS_POPUP\s*\|\s*WS_DISABLED' 'Win7-compatible owned popup overlay'
Assert-Contains $source 'WS_EX_LAYERED\s*\|\s*WS_EX_TRANSPARENT' 'non-interactive transparent popup overlay'
Assert-Contains $source 'LWA_COLORKEY' 'colour-key transparency'
Assert-Contains $source 'static void DestroySearchHighlightOverlay\(CSearchHighlightOverlay\*& ownedOverlay\)\s*\{\s*CSearchHighlightOverlay\* overlay = ownedOverlay;\s*ownedOverlay = nullptr;\s*if \(overlay && overlay->IsWindow\(\)\)\s*overlay->DestroyWindow\(\);\s*delete overlay;' 'popup ownership is cleared before HWND teardown and ATL object deletion'
Assert-Contains $source 'CreateResultRange\(' 'Search Core result-to-range mapping'
Assert-Contains $source 'TryGetViewportSearchRange\(' 'post-layout viewport range discovery'
Assert-Contains $source 'moveToPoint\(probeX, 1\)' 'viewport probing through MSHTML text ranges'
Assert-NotContains $source 'elementFromPoint\(0,' 'left-edge elementFromPoint viewport shortcut'
Assert-Contains $viewport 'SelectViewportResults' 'pure viewport result selection helper'
Assert-Contains $viewport 'FindFirstAtOrAfter' 'ordered result lookup in viewport helper'
Assert-Contains $source 'maxOverlayRects\s*=\s*128' 'bounded viewport geometry limit'
Assert-Contains $source 'remaining > 0[\s\S]{0,400}if \(hasCurrentPoint\)\s*append\(selectedIndex\)' 'current position rendered after the bounded background selection'
Assert-Contains $source 'void CFBEView::RefreshSourceSearchPoint\(\)[\s\S]{0,2000}SCI_POINTXFROMPOSITION' 'native Code position geometry'
Assert-NotContains $source 'FindResultCount\(\)\s*>\s*maxOverlayRects' 'global result-count overlay cutoff'
Assert-Contains $source 'AdvanceSearchDocumentGeneration\(true, !m_ignore_changes\);\s*if \(IsReplaceDialogOpen\(\)\) m_replace_dlg->OnSearchDocumentUpdated\(\);' 'continuation follows semantic search invalidation on editor mutation'
Assert-NotContains $searchReplace 'kPositionReplacementTimer' 'fixed delay for continuing positional replacements'
Assert-Contains $header 'DIID_FBEHTMLElementEvents2, DISPID_HTMLELEMENTEVENTS2_ONSCROLL, &CFBEView::OnScroll, &VoidEventInfo' 'post-scroll MSHTML element event sink'
Assert-Contains $source 'void CFBEView::OnScroll\(IDispatch \*/\* unused: evt \*/\)\s*\{[\s\S]*?UpdateSearchHighlightsForScroll\(\);' 'post-scroll overlay refresh'
Assert-Contains $source 'void CFBEView::UpdateSearchHighlightsForScroll\(\)[\s\S]{0,650}PostMessage\(AU::WM_REFRESH_SEARCH_HIGHLIGHTS\)' 'coalesced refresh outside the MSHTML scroll callback'
Assert-Contains $header 'OnWindowScroll\(IDispatch\*\)\s*\{\s*UpdateSearchHighlightsForScroll\(\);' 'window-only scroll notification refreshes search decorations'
Assert-NotContains $header 'OnSearchHighlightScroll|WM_MOUSEWHEEL|WM_VSCROLL|WM_HSCROLL' 'pre-scroll Win32 overlay hooks'
$scrollCallCount = [regex]::Matches($source, 'UpdateSearchHighlightsForScroll\(\);').Count
if ($scrollCallCount -ne 1) { throw "Expected one post-scroll overlay refresh call, got $scrollCallCount." }

Assert-Contains $pane 'LVS_OWNERDATA' 'virtual results preview column'
Assert-Contains $pane 'OnGetDispInfo[\s\S]*?FindResultPreview' 'lazy results preview column'
Assert-NotContains $pane 'FindResultSection|Section' 'disabled unsafe results section column'

$overlay = [regex]::Match($source, 'class\s+CSearchHighlightOverlay\s*:\s*public.*?^};', [Text.RegularExpressions.RegexOptions]::Singleline -bor [Text.RegularExpressions.RegexOptions]::Multiline).Value
if ([string]::IsNullOrWhiteSpace($overlay)) {
    throw 'Unable to locate the native highlight overlay implementation.'
}
if ($overlay -match 'execCommand|innerHTML|outerHTML|\.text\s*=') {
    throw 'Search highlight overlay must not mutate the Design-mode DOM.'
}
if ($overlay -match 'WS_CHILD|FBE_SEARCH_HIGHLIGHT_TIMER') {
    throw 'Windows 7 Highlight All must not use a layered child window or polling timer.'
}
if ($overlay -notmatch '(?s)RGB\(255,\s*128,\s*0\).*RGB\(255,\s*215,\s*0\)') {
    throw 'The current hit must be rendered distinctly from other hits.'
}

Write-Host 'Native Search Highlight All contract test passed.'
