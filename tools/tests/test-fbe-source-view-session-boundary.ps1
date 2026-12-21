<# Guards the source-view document exchange session boundary. #>
[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$header = Get-Content -Raw -LiteralPath (Join-Path $root 'src\fbe\source\SourceViewSession.h')
$source = Get-Content -Raw -LiteralPath (Join-Path $root 'src\fbe\source\SourceViewSession.cpp')
$mainHeader = Get-Content -Raw -LiteralPath (Join-Path $root 'src\fbe\mainfrm.h')
$mainSource = Get-Content -Raw -LiteralPath (Join-Path $root 'src\fbe\mainfrm.cpp')
$unit = $header + $source

foreach($required in @('class\s+SourceViewSession', 'IEditorSourceExchange', 'SourceDocumentTransfer', 'CommitSourceDocument', 'PrepareSourceDocument', 'm_savedXml')) {
    if($unit -notmatch $required) { throw "Source view session is missing: $required" }
}
foreach($forbidden in @('mainfrm\.h', 'CMainFrame', 'DocumentSession', 'DocumentSave', 'Recovery', 'RecentDocuments', 'PluginExecution', 'PluginUi')) {
    if($unit -match $forbidden) { throw "Source view session must not own $forbidden." }
}
if($mainHeader -match 'm_saved_xml') { throw 'Main frame retains the source XML snapshot.' }
foreach($conversion in @('PrepareSerializedSource', 'ApplySourceDocument')) {
    if($mainSource -match $conversion) { throw "Main frame retains source conversion: $conversion" }
}
$showView = [regex]::Match($mainSource, '(?s)void\s+CMainFrame::ShowView\(.*?(?=void\s+CMainFrame::ApplyEditorViewCommandUi)').Value
if([string]::IsNullOrEmpty($showView)) { throw 'Unable to locate CMainFrame::ShowView.' }
if($showView -notmatch 'm_editor_view_controller\.ChangeView\(m_editor_view_state,\s*\*this,\s*presentation,\s*vt\)') {
    throw 'View lifecycle must use the CMainFrame application source adapter.'
}
if($showView -match 'ChangeView\(m_editor_view_state,\s*m_source_view_session') {
    throw 'View lifecycle bypasses the application source adapter.'
}
$commit = [regex]::Match($mainSource, '(?s)EditorSourceOperationResult\s+CMainFrame::CommitSourceDocument\(\).*?(?=bool\s+CMainFrame::SourceToHTML\()').Value
if($commit -notmatch '(?s)sessionResult\s*!=\s*EditorSourceOperationResult::Success.*?return\s+sessionResult;\s*\}\s*if\s*\(_Settings\.ViewDocumentTree\(\)\s*&&\s*!m_document_tree\.m_tree\.m_tree\.IsScriptMode\(\)\)') {
    throw 'Only a successful Source commit may refresh the visible non-script document tree.'
}
if($commit -notmatch '(?s)const bool treeCurrent\s*=\s*!m_source_view_session\.DocumentChanged\(\)\s*&&\s*!m_doc_changed\s*&&\s*markupVersion\s*>=\s*0\s*&&\s*markupVersion\s*==\s*m_document_tree_markup_version\s*&&\s*m_document_tree_markup_generation\s*==\s*m_document_session\.OpenGeneration\(\);\s*if\s*\(!treeCurrent\)\s*\{.*?RebuildDocumentTree\(\);') {
    throw 'Successful Source commit must rebuild the document tree unless its markup, dirty state and open generation prove it current.'
}
$rebuild = [regex]::Match($mainSource, '(?s)void\s+CMainFrame::RebuildDocumentTree\(\)\s*\{.*?\n\}').Value
if($rebuild -notmatch '(?s)m_document_tree_markup_version\s*=\s*-1;.*?m_doc_changed\s*=\s*false;\s*tree\.GetDocumentStructure\(m_doc->m_body\.Document\(\),.*?\);\s*if\s*\(tree\.GetCount\(\)\s*>\s*0\s*&&\s*generation\s*==\s*m_document_session\.OpenGeneration\(\)\s*&&\s*markupVersion\s*>=\s*0\s*&&\s*m_doc->m_body\.GetVersionNumber\(\)\s*==\s*markupVersion\)\s*\{\s*m_document_tree_markup_generation\s*=\s*generation;\s*m_document_tree_markup_version\s*=\s*markupVersion;') {
    throw 'Tree rebuild must consume the prior dirty notification and publish a fresh stamp only for a populated tree whose document and markup remain current.'
}
Write-Host 'Source view session boundary contract passed.'
