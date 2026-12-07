<#
.SYNOPSIS
Verifies that low-level visual DOM normalization remains independent from UI.
#>
[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$normalizer = Get-Content -Raw -LiteralPath (Join-Path $root 'src\fbe\view\VisualDomNormalizer.cpp')
$header = Get-Content -Raw -LiteralPath (Join-Path $root 'src\fbe\view\VisualDomNormalizer.h')
$view = Get-Content -Raw -LiteralPath (Join-Path $root 'src\fbe\FBEview.cpp')

foreach($forbidden in @('CFBEView', 'CMainFrame', 'FBEview.h', 'mainfrm.h', 'Settings', 'SourceEditor', 'PluginManager')) {
    if($normalizer -match [regex]::Escape($forbidden) -or $header -match [regex]::Escape($forbidden)) {
        throw "VisualDomNormalizer зависит от запрещённого компонента: $forbidden"
    }
}

foreach($required in @('NormalizeStructure', 'PackText', 'RelocateParagraphs', 'FixupParagraphs', 'KillDivs', 'KillStyles', 'RemoveEmptyNodes', 'SplitBRs', 'BubbleUp', 'FlattenNestedContainers', 'MergeDirectSectionTitles')) {
    if($normalizer -notmatch ("\b" + [regex]::Escape($required) + "\b")) { throw "VisualDomNormalizer не содержит $required" }
}

foreach($legacy in @('static void PackText', 'static void RelocateParagraphs', 'static void FixupParagraphs', 'static void KillDivs', 'static void KillStyles', 'static void RemoveEmptyNodes', 'static void SplitBRs', 'void BubbleUp')) {
    if($view -match [regex]::Escape($legacy)) { throw "FBEview.cpp всё ещё определяет $legacy" }
}

if($view -notmatch '(?s)void CFBEView::Normalize\([^)]*\)\s*\{\s*CheckError\(NormalizeWithoutUndo\(dom, normalizeLinks, preferBranches\)\);') {
    throw 'CFBEView::Normalize не вызывает общий путь нормализации.'
}
if($view -notmatch '(?s)HRESULT CFBEView::NormalizeWithoutUndo\(.*?MSHTML::IHTMLDOMNodePtr original\(scope\), copy\(original->cloneNode\(VARIANT_TRUE\)\);.*?MSHTML::IHTMLDOMNodePtr copyScope\(copy\);.*?NormalizeOrphan\(Document\(\), copyScope, normalizeLinks, tracePaste\);') {
    throw 'Общий путь нормализации не передаёт подготовленную копию DOM в NormalizeOrphan.'
}
if($view -notmatch '(?s)void NormalizeOrphan\([^)]*\)\s*\{[^{}]*FbeVisualDom::NormalizeStructure\(document, scope\);') {
    throw 'NormalizeOrphan не вызывает VisualDomNormalizer для переданного узла.'
}
Write-Host 'Visual DOM normalizer boundary passed.'
