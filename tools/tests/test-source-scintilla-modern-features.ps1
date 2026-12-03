[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$mainFrame = Get-Content -Raw (Join-Path $repoRoot 'src\fbe\mainfrm.cpp')
$mainFrameHeader = Get-Content -Raw (Join-Path $repoRoot 'src\fbe\mainfrm.h')
$sourceViewSession = Get-Content -Raw (Join-Path $repoRoot 'src\fbe\source\SourceViewSession.cpp')
$sourceEditor = Get-Content -Raw (Join-Path $repoRoot 'src\fbe\source\ui\SourceEditorControl.cpp')
$matchedTags = Get-Content -Raw (Join-Path $repoRoot 'src\fbe\xmlMatchedTagsHighlighter.h')

function Assert-Contains([string]$Text, [string]$Pattern, [string]$Description) {
    if ($Text -notmatch $Pattern) {
        throw "Missing $Description."
    }
}

Assert-Contains $sourceEditor 'SCI_SETCOMMANDEVENTS\s*,\s*FALSE' 'disabled legacy Scintilla command events'
Assert-Contains $sourceEditor 'SCI_SETMODEVENTMASK\s*,\s*SC_MOD_CHANGEFOLD\s*\|\s*SC_MOD_INSERTTEXT\s*\|\s*SC_MOD_DELETETEXT' 'text and fold modification event mask'
Assert-Contains $sourceEditor 'SCI_USEPOPUP\s*,\s*SC_POPUP_NEVER' 'disabled English Scintilla popup menu'
Assert-Contains $sourceEditor 'ShowContextMenu' 'localized Source context menu'
Assert-Contains $sourceEditor 'fbe\.context\.cut' 'runtime-localized Source context labels'
Assert-Contains $sourceEditor 'SCI_SETUNDOSELECTIONHISTORY\s*,\s*config\.undoSelectionHistory' 'configurable undo selection and scroll history'
Assert-Contains $sourceViewSession 'const bool refreshBuffer\s*=\s*!m_savedXml\s*\|\|\s*m_serializedSourceCache\.encoding\.CompareNoCase\(m_sourceEncoding\)\s*!=\s*0;' 'Source buffer refresh on first load or encoding change'
Assert-Contains $sourceViewSession 'if\s*\(m_document->DocRelChanged\(\)\s*\|\|\s*refreshBuffer\)\s*\{\s*const int length\s*=\s*sourceText\.GetLength\(\);\s*const int byteCount\s*=\s*length\s*\?\s*::WideCharToMultiByte\(CP_UTF8,\s*0,\s*sourceText,\s*length,\s*nullptr,\s*0,\s*nullptr,\s*nullptr\)\s*:\s*0' 'UTF-8 size pass only during Source reload'
Assert-Contains $sourceEditor 'lexer\.xml\.allow\.asp' 'disabled XML ASP lexer mode'
Assert-Contains $sourceEditor 'lexer\.xml\.allow\.php' 'disabled XML PHP lexer mode'
Assert-Contains $sourceEditor 'lexer\.xml\.allow\.scripts' 'disabled XML script lexer mode'
Assert-Contains $matchedTags 'class\s+ScintillaDirectCall' 'Scintilla direct-call wrapper'
Assert-Contains $matchedTags 'SCI_GETDIRECTFUNCTION' 'direct function lookup'
Assert-Contains $matchedTags 'SCI_GETDIRECTPOINTER' 'direct pointer lookup'
Assert-Contains $matchedTags 'return\s+m_source->SendMessage\(' 'safe SendMessage fallback'
Assert-Contains $matchedTags '~XmlSourceTagHighlighter\(\)\s*\{\s*delete\s+_pEditView;' 'XML source tag adapter cleanup'
${autocompleteHeader} = Get-Content -Raw (Join-Path $repoRoot 'src\fbe\source\Fb2SourceAutocomplete.h')
${autocomplete} = Get-Content -Raw (Join-Path $repoRoot 'src\fbe\source\Fb2SourceAutocomplete.cpp')
${generator} = Get-Content -Raw (Join-Path $repoRoot 'tools\build\generate-fb2-schema-metadata.ps1')
${generatedMetadata} = Get-Content -Raw (Join-Path $repoRoot 'src\fbe\generated\Fb2SchemaMetadata.h')
Assert-Contains $mainFrame 'm_fb2_autocomplete\.Complete' 'schema-derived autocomplete integration'
Assert-Contains $mainFrame 'Fb2SourceStructuralContextResolver' 'chunked structural autocomplete context resolver'
if ($mainFrame -match 'caret\s*-\s*256') { throw 'Production autocomplete still uses the fixed 256-byte context window.' }
Assert-Contains $mainFrame 'SCI_AUTOCSHOW' 'Scintilla autocomplete invocation'
Assert-Contains $mainFrame 'character != .<. && character != ./. && character != . . && character != .:. && character != .#.' 'structural-only autocomplete trigger'
Assert-Contains $mainFrameHeader 'ShowFb2Autocomplete\(reinterpret_cast<const SCNotification' 'Source character-added autocomplete routing'
Assert-Contains $autocompleteHeader 'class\s+Fb2SourceAutocomplete' 'separate autocomplete component'
Assert-Contains $autocomplete 'OpenElements' 'parent and closing-tag context parser'
Assert-Contains $autocomplete 'CompleteIds' 'lazy ID completion'
Assert-Contains $autocomplete 'IsSuppressed' 'comment and CDATA suppression'
Assert-Contains $autocomplete 'opened != std::string::npos' 'correct suppression of first unclosed XML construct'
Assert-Contains $autocomplete 'closed == std::string::npos' 'correct handling of missing XML construct terminator'
Assert-Contains $generator 'FictionBookLinks\.xsd' 'XLink schema generator input'
Assert-Contains $generatedMetadata 'xlink:href' 'generated XLink attribute metadata'

Write-Host 'Source modern Scintilla feature contract passed.'
