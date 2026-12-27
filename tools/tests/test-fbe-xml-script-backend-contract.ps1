<# Guards the non-COM XML scripting backend and its production boundaries. #>
[CmdletBinding()]
param()
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$backend = Get-Content -Raw (Join-Path $root 'src\fbe\scripts\XmlScriptBackend.cpp')
$header = Get-Content -Raw (Join-Path $root 'src\fbe\scripts\XmlScriptBackend.h')
$doc = Get-Content -Raw (Join-Path $root 'src\fbe\FBDoc.cpp')
$frame = Get-Content -Raw (Join-Path $root 'src\fbe\mainfrm.cpp')
$runtime = Get-Content -Raw (Join-Path $root 'src\fbe\testing\RuntimeTestEditorAndExport.inl')
$runtime += Get-Content -Raw (Join-Path $root 'src\fbe\testing\RuntimeTestXmlScriptBackend.inl')
$runtime += Get-Content -Raw (Join-Path $root 'src\fbe\testing\RuntimeTestScenarios.inl')
$idl = Get-Content -Raw (Join-Path $root 'src\contracts\fbe.idl')
$external = Get-Content -Raw (Join-Path $root 'src\fbe\ExternalHelper.cpp')
$scriptJson = Get-Content -Raw (Join-Path $root 'src\fbe\scripts\ScriptJson.h')
function Require([string]$text, [string]$token, [string]$message) { if($text -notmatch $token) { throw $message } }
Require $header 'class XmlScriptBackend' 'Internal XML backend is missing.'
Require $backend 'SourceDocumentTransfer::ReadSourceText' 'Active Source must be read from Scintilla.'
Require $backend 'CreateDOMForAnalysis\(' 'BODY XML must use read-only production serialization without adding native undo units.'
Require $backend 'SetXMLAndValidate\(m_source\.m_hWnd, true' 'Validation must use the production validation path.'
Require $backend 'SetXMLAndValidate\(m_source\.m_hWnd, false' 'Apply must use the production LoadFromDOM path.'
Require $backend 'GetSourceText\(previous\)' 'Apply must capture a rollback snapshot before mutation.'
Require $backend 'public IOleParentUndoUnit' 'Apply must use the standard MSHTML undo manager.'
Require $backend 'manager->Close\(unit,TRUE\)' 'Apply must commit one standard parent undo unit.'
Require $backend 'GetDescription' 'The standard undo unit must expose its operation name.'
Require $backend 'm_description = operationName' 'The caller supplied operation name must describe the undo unit.'
Require $backend 'UAS_BLOCKED' 'Internal XML changes must use a blocked parent unit.'
Require $backend 'XmlRecordingScope suppress\(manager\)' 'Undo/Redo must suppress internal units without clearing history.'
Require $backend 'XmlVisualState' 'Undo must restore binary values and savepoints alongside native history.'
Require $backend 'BinaryPayloadStore::RetainedPayload' 'XML history must retain document-owned payload leases, not SAFEARRAY copies.'
Require $backend 'payloads\.Retain\(payload\)' 'XML snapshots must retain canonical payload identity.'
Require $backend 'payloads\.Attach\(element\)' 'Native XML Undo must rebind the legacy facade to restored markup.'
Require $backend 'payloads\.Assign\(element,payload\)' 'XML Undo must restore the canonical payload through its store.'
Require $backend 'BinaryOwner\(m_documentIdentity\)' 'Closed XML history must not replay against a new document.'
Require $backend '(?s)STDMETHOD\(Add\).*?OnNextAdd\(' 'Native child units must be notified when a following child is added.'
Require $backend '(?s)STDMETHOD\(FindUnit\).*?CComQIPtr<IOleParentUndoUnit>.*?FindUnit\(' 'FindUnit must search nested native parent units.'
if($backend -match 'Enable\(FALSE\)') { throw 'Disabling the undo manager destroys preceding history.' }
if($backend -match 'm_undoSnapshots|UndoLastApply') { throw 'XML backend must not maintain a parallel undo stack.' }
Require $backend 'documentWasDirty' 'Undo must restore the captured dirty-state contract.'
$apply = [regex]::Match($backend, '(?ms)^XmlScriptDiagnostic XmlScriptBackend::ApplySourceText\(.*?^\}').Value
Require $apply '(?s)if\s*\(\s*previous\s*==\s*text\s*&&\s*encoding\.IsEmpty\(\)\s*\)\s*\{\s*if\s*\(clearHistory\).*?ClearHistory\(\).*?return diagnostic;.*?ReplaceSourceText\(text\).*?manager->Open\(unit\).*?ApplySnapshot\(text,\s*true,\s*candidate,\s*!clearHistory\)' 'No-op XML Apply without an encoding change must finish before replacing Source, registering undo or loading the DOM.'
Require $apply 'if\s*\(!encoding\.IsEmpty\(\)\)\s*\{\s*mutationStarted\s*=\s*true;\s*m_document->SetScriptSaveEncoding\(encoding\);\s*\}' 'An explicit save encoding must still be applied to unchanged XML.'
Require $backend 'm_document->ResetSavePoint' 'Successful XML application must mark the document dirty.'
Require $backend 'm_synchronize\(text\)' 'Successful XML application must request UI synchronization.'
Require $doc 'BSTR sourceOverride' 'Production validation must accept an internal candidate without a second parser.'
Require $frame 'SynchronizeAfterXmlScriptApply' 'Frame must synchronize a successful XML application.'
Require $frame 'SCI_SETSAVEPOINT' 'Source cache must be synchronized after XML application.'
Require $frame 'GetDocumentStructure\(m_doc->m_body.Document\(\)\)' 'Document Tree must be refreshed after XML application.'
Require $frame 'MarkRecoveryDirty\(\)' 'XML application must update recovery/dirty UI state.'
Require $runtime 'xml-script-backend-runtime' 'A real editor runtime scenario is required.'
Require $runtime 'invalid_rejected' 'Runtime scenario must cover rejected XML.'
Require $runtime 'ID_EDIT_UNDO' "Runtime scenario must invoke FBE's normal Undo command."
Require $runtime 'ID_EDIT_REDO' "Runtime scenario must invoke FBE's normal Redo command."
Require $runtime 'no_op' 'Runtime scenario must cover a no-op XML Apply.'
Require $runtime 'undo_second' 'Runtime scenario must cover the second Undo transition.'
Require $runtime 'redo_second' 'Runtime scenario must cover the second Redo transition.'
Require $runtime 'payload_lifetime' 'XML history must release canonical bytes on real document replacement.'
Require $runtime 'detached_history' 'Retained old XML history must reject replay in the new document.'
Require $idl '\[id\(32\).*GetSourceText' 'GetSourceText must use DISPID 32.'
Require $idl '\[id\(33\).*ValidateSourceText' 'ValidateSourceText must use DISPID 33.'
Require $idl '\[id\(34\).*GetLastSourceDiagnostic' 'GetLastSourceDiagnostic must use DISPID 34.'
Require $idl '\[id\(35\).*ApplySourceText' 'ApplySourceText must use DISPID 35.'
Require $external '#include "scripts/ScriptJson.h"' 'COM adapter must include the shared JSON escaping implementation.'
Require $external 'using FbeScripts::JsonEscape' 'COM adapter must use the shared JSON escaping implementation.'
Require $external 'JsonEscape\(diagnostic\.message\)' 'Source diagnostic JSON must escape parser text.'
foreach($escapeCase in @(
    @{ Text = 'case L''\\'': escaped += L"\\\\"'; Name = 'backslash' },
    @{ Text = 'case L''\"'': escaped += L"\\\""'; Name = 'quote' },
    @{ Text = 'case L''\r'': escaped += L"\\r"'; Name = 'CR' },
    @{ Text = 'case L''\n'': escaped += L"\\n"'; Name = 'LF' },
    @{ Text = 'case L''\t'': escaped += L"\\t"'; Name = 'tab' }
)) { if(-not $scriptJson.Contains($escapeCase.Text)) { throw "Shared scripting JSON must deterministically escape $($escapeCase.Name)." } }
Require $external 'WM_XML_SCRIPT_API' 'COM adapter must delegate XML work to the editor backend.'
Require $runtime 'xml-script-com-runtime' 'A real JScript window.external runtime scenario is required.'
Require $runtime 'GetLastSourceDiagnostic' 'Runtime scenario must parse the public diagnostic.'
Require $runtime 'diagnosticProbe' 'Runtime scenario must verify escaping through JScript eval.'
Require $runtime 'diagnostic escaping' 'Runtime scenario must reject incorrectly parsed escaped diagnostics.'
Write-Host 'XML scripting backend and COM adapter contract passed.'
