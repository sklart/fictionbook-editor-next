#pragma once

namespace FbeScripts {
enum DocumentAutomationMethod : DISPID {
    OpenDocument = 169, CloseCurrentDocument, NewDocument, IsDocumentOpen, ExitApplication,
    GetXML, GetXMLDocument, SetXML, SetXMLDocument, ValidateXML, ValidateXMLDocument,
    ValidateDocument, SaveDocument, SaveDocumentAs, GetDocumentEncoding, SetDocumentEncoding,
    RunDocumentScript,
    ListFiles, ListDirectories, ScriptCopyFile, ScriptMoveFile, GetFileInfo, GetFileHash, AreSameFile, AreSameDirectory,
    ListScripts, GetScriptInfo, SetCurrentViewMode, GetDocumentInfo, GetDocumentLocation,
    CanUndo, CanRedo, ScriptUndo, ScriptRedo,
    RunDocumentScriptEx, IsBatchMode, GetScriptArguments, SetScriptResult,
    GetDocumentStatistics, GetBookMetadata, InspectDocumentFile, GetDocumentOutline, GetDocumentLinks,
    FindBrokenLinks, FindDuplicateIds, FindUnreferencedBinaries, GetNotes,
    ListBinaries, GetBinaryReferences, GetBinaryHash, FindDuplicateBinaries, GetCoverImage,
    ScriptFindText, FindAllText, ScriptReplaceText, ReplaceAllText, CountMatches, GoToElement, GoToSourcePosition, SelectElement,
    SetBookMetadata, RenameElementId, GenerateUniqueElementId, RenumberNotes,
    GetImportFormats, GetExportFormats, ImportDocument, ExportDocument, ConvertFile,
    NormalizeDocumentStructure, MergeSections, RenameBinary, SetCoverImage, RemoveCoverImage,
    ShowForm, ShowTable, ShowTextReport, ShowPreview,
    SelectFile, SelectFiles, CloseDocument
};

inline bool UsesDocumentAutomation(DISPID method)
{
    return (method >= OpenDocument && method <= RunDocumentScript) ||
        (method >= ListScripts && method <= RunDocumentScriptEx) ||
        (method >= GetDocumentStatistics && method <= RemoveCoverImage) || method == CloseDocument;
}

enum class SaveMode { None, Abort, Save, Discard, Prompt };
inline constexpr HRESULT ControllerRequired = MAKE_HRESULT(SEVERITY_ERROR, FACILITY_ITF, 0x601);
inline constexpr HRESULT UnsupportedXmlDeclaration = MAKE_HRESULT(SEVERITY_ERROR, FACILITY_ITF, 0x602);
inline constexpr HRESULT SavedWithPendingState = MAKE_HRESULT(SEVERITY_ERROR, FACILITY_ITF, 0x603);
inline constexpr wchar_t SavedWithPendingStateMessage[] = L"The file was saved. The requested operation did not complete.";
inline bool IsDocumentController(const CString& path)
{
    return path.Right(9).CompareNoCase(L".batch.js") == 0;
}
inline thread_local bool silentDocumentOperation = false;

class SilentDocumentOperation {
    bool m_previous = silentDocumentOperation;
public:
    SilentDocumentOperation() { silentDocumentOperation = true; }
    ~SilentDocumentOperation() { silentDocumentOperation = m_previous; }
};
}
