#include "stdafx.h"
#include "../mainfrm.h"
#include "../document/recent/RecentDocumentsManager.h"
#include "../../common/DeploymentContext.h"
#include "Fb2OperationsDialog.h"

LRESULT CMainFrame::OnFileFb2Operations(WORD, WORD command, HWND, BOOL&)
{
    const bool split = command == ID_FILE_SPLIT_FB2;
    CString xml;
    CString sourcePath;
    if (m_doc && m_doc->GetDocumentFileType() == FictionBookFileType::Fb2) {
        CString snapshotError;
        if (IsSourceActive()) {
            if (!m_xml_script_backend.GetSourceText(xml)) xml.Empty();
        } else {
            const auto snapshot = m_doc->CreateDOMForAnalysis(&snapshotError);
            if (snapshot) xml = static_cast<const wchar_t*>(_bstr_t(snapshot->xml));
        }
        if (xml.IsEmpty()) {
            CString message(FbeLoadRuntimeStringByKey(L"fbe.fb2_operations.snapshot_error",
                L"Unable to read the current FB2 document. You can choose files from disk."));
            if (!snapshotError.IsEmpty()) {
                message += L"\n\n";
                message += snapshotError;
            }
            ::MessageBoxW(m_hWnd, message, L"FB2", MB_OK | MB_ICONWARNING);
        } else {
            sourcePath = m_document_session.Location().storagePath;
        }
    }

    const CString schema = U::GetProgDirFile(L"FictionBook.xsd");
    const auto result = Fb2Operations::ShowDialog(m_hWnd, split,
        std::wstring(static_cast<const wchar_t*>(xml), xml.GetLength()),
        static_cast<const wchar_t*>(sourcePath),
        !xml.IsEmpty() && (sourcePath.IsEmpty() || DocChanged()),
        static_cast<const wchar_t*>(m_document_session.Location().entryPath), static_cast<const wchar_t*>(schema),
        DeploymentContext::SettingsDirectory());
    if (result.empty()) return 0;

    const auto status = LoadFile(result.c_str());
    if (status == OK && m_doc) {
        FbeRecentDocuments::RememberNormalMruRecord(m_recentDocuments.List(), m_doc->m_filename);
    } else if (status == CANCELLED) {
        CString message(FbeLoadRuntimeStringByKey(L"fbe.fb2_operations.open_cancelled",
            L"The result is saved. Open its folder?"));
        if (::MessageBoxW(m_hWnd, message, L"FB2", MB_YESNO | MB_ICONINFORMATION) == IDYES) {
            const auto folder = result.substr(0, result.find_last_of(L"\\/") + 1);
            if (!folder.empty()) ::ShellExecuteW(m_hWnd, L"open", folder.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        }
    }
    return 0;
}
