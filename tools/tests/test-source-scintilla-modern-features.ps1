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
# The interface overload forwards to the implementation that accepts the
# same-transition canonical proof. Inspect that implementation, not the wrapper.
Assert-Contains $sourceViewSession 'SourceViewSession::PrepareSourceDocument\(EditorView previous\)\s*\{\s*return\s+PrepareSourceDocument\(previous,\s*nullptr\);\s*\}' 'Source preparation interface delegates to the implementation'
$prepareSource = [regex]::Match($sourceViewSession, '(?s)SourceViewSession::PrepareSourceDocument\(EditorView previous,\s*const FB::SourceCanonicalProof\*\s*sourceProof\)\s*\{.*?\n\}').Value
if ([string]::IsNullOrWhiteSpace($prepareSource)) { throw 'Unable to locate the Source preparation implementation.' }
Assert-Contains $prepareSource '(?s)if\s*\(m_savedXml\s*&&\s*m_serializedSourceCache\.xml\s*==\s*m_savedXml\s*&&\s*m_document->SourceProjectionCheckpointDisplaced\(\)\)\s*\{\s*m_serializedSourceCache\s*=\s*SourceSerializedTextCache\(\);\s*m_savedXml\s*=\s*nullptr;\s*InvalidateSerializedBuffer\(\);\s*\}' 'displaced Source checkpoint invalidates XML and serialized buffer together'
Assert-Contains $prepareSource '(?s)if\s*\(refreshBuffer\)\s*InvalidateSerializedBuffer\(\);\s*CString sourceText;\s*if\s*\(SourceDocumentTransfer::PrepareSerializedSource\(\*m_document,\s*m_savedXml,\s*m_sourceEncoding,\s*m_serializedSourceCache,\s*sourceText,\s*sourceProof\)\s*!=\s*SourceTransitionResult::Success\)\s*return\s+EditorSourceOperationResult::Failed;' 'Source serialization receives canonical proof after buffer invalidation and propagates failure'
Assert-Contains $prepareSource 'const bool refreshBuffer\s*=\s*!m_serializedBufferCurrent\s*\|\|\s*!m_savedXml\s*\|\|\s*m_serializedSourceCache\.xml\s*!=\s*m_savedXml\s*\|\|\s*m_serializedSourceCache\.encoding\s*!=\s*m_sourceEncoding\s*\|\|\s*m_serializedSourceCache\.documentType\s*!=\s*static_cast<int>\(m_document->GetDocumentFileType\(\)\)\s*\|\|\s*bodyChanged\s*;' 'Source refresh on invalid buffer, first load, changed XML identity, encoding, document type or changed Body'
Assert-Contains $prepareSource '(?s)bool bodyChanged\s*=\s*m_document->DocRelChanged\(\);\s*if\s*\(bodyChanged\s*&&\s*m_savedXml\s*&&\s*m_serializedSourceCache\.xml\s*==\s*m_savedXml\s*&&\s*m_document->ReconcileSourceProjectionCheckpoint\(\)\)\s*\{\s*bodyChanged\s*=\s*false\s*;' 'Body changes require refresh unless the matching Source checkpoint proves equivalence'
Assert-Contains $prepareSource '(?s)if\s*\(refreshBuffer\)\s*InvalidateSerializedBuffer\(\);.*?if\s*\(refreshBuffer\)\s*\{\s*const int length\s*=\s*sourceText\.GetLength\(\);\s*const int byteCount\s*=\s*length\s*\?\s*::WideCharToMultiByte\(CP_UTF8,\s*0,\s*sourceText,\s*length,\s*nullptr,\s*0,\s*nullptr,\s*nullptr\)\s*:\s*0' 'UTF-8 size pass only during Source reload after buffer invalidation'
Assert-Contains $prepareSource '(?s)if\s*\(m_source\.SendMessage\(SCI_GETSTATUS\)\s*!=\s*SC_STATUS_OK\s*\|\|\s*m_source\.SendMessage\(SCI_GETLENGTH\)\s*!=\s*byteCount\)\s*return EditorSourceOperationResult::Failed;\s*m_serializedBufferCurrent\s*=\s*true\s*;' 'Source buffer declared current only after successful Scintilla status and length validation'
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
