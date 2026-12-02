#pragma once

namespace FbeScripts {
enum DocumentAutomationMethod : DISPID {
    OpenDocument = 169, CloseCurrentDocument, NewDocument, IsDocumentOpen, ExitApplication,
    GetXML, GetXMLDocument, SetXML, SetXMLDocument, ValidateXML, ValidateXMLDocument,
    ValidateDocument, SaveDocument, SaveDocumentAs, GetDocumentEncoding, SetDocumentEncoding,
    RunDocumentScript
};

enum class SaveMode { None, Abort, Save, Discard, Prompt };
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
