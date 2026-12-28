#include "PrintResultDialog.h"
#include "PreviewResources.h"
#include "../common/RuntimeLocalizationCommon.h"

#include <shellapi.h>

namespace FbePrint {
namespace {

using Strings = std::map<std::wstring, ATL::CStringW>;

const wchar_t* Text(const Strings& strings, const wchar_t* key, const wchar_t* fallback)
{
    const auto found = strings.find(key);
    return found == strings.end() ? fallback : found->second.GetString();
}

struct DialogContent {
    const std::filesystem::path& destination;
    Strings strings;
};

INT_PTR CALLBACK ResultProc(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam)
{
    if (message == WM_INITDIALOG) {
        const auto& content = *reinterpret_cast<const DialogContent*>(lParam);
        auto& strings = content.strings;
        SetWindowTextW(dialog, Text(strings, L"fbe.export_pdf.result_title", L"PDF saved"));
        SetDlgItemTextW(dialog, IDC_PDF_RESULT_PATH, content.destination.c_str());
        SetDlgItemTextW(dialog, IDC_PDF_RESULT_OPEN_PDF, Text(strings, L"fbe.export_pdf.result_open_pdf", L"Open &PDF"));
        SetDlgItemTextW(dialog, IDC_PDF_RESULT_OPEN_FOLDER, Text(strings, L"fbe.export_pdf.result_open_folder", L"Open &folder"));
        SetDlgItemTextW(dialog, IDCANCEL, Text(strings, L"fbe.messagebox.close", L"Close"));
        return TRUE;
    }
    if (message == WM_CLOSE) {
        EndDialog(dialog, IDCANCEL);
        return TRUE;
    }
    if (message == WM_COMMAND) {
        const auto command = LOWORD(wParam);
        if (command == IDCANCEL || command == IDC_PDF_RESULT_OPEN_PDF || command == IDC_PDF_RESULT_OPEN_FOLDER) {
            EndDialog(dialog, command);
            return TRUE;
        }
    }
    return FALSE;
}

}

PrintResultAction ChoosePrintResultAction(HINSTANCE instance, HWND owner, const std::filesystem::path& destination)
{
    DialogContent content{destination, {}};
    FbeRuntimeLocalization::LoadBundledPluginRuntimeStringFiles(instance, L"fbe.json", content.strings);
    const auto result = DialogBoxParamW(instance, MAKEINTRESOURCEW(IDD_PDF_RESULT), owner,
        ResultProc, reinterpret_cast<LPARAM>(&content));
    if (result == IDC_PDF_RESULT_OPEN_PDF)
        return PrintResultAction::OpenPdf;
    if (result == IDC_PDF_RESULT_OPEN_FOLDER)
        return PrintResultAction::OpenFolder;
    return PrintResultAction::Close;
}

void PresentPrintResult(HINSTANCE instance, HWND owner, const std::filesystem::path& destination) noexcept
try {
    const auto action = ChoosePrintResultAction(instance, owner, destination);
    if (action == PrintResultAction::Close)
        return;
    const auto target = action == PrintResultAction::OpenPdf ? destination : destination.parent_path();
    SHELLEXECUTEINFOW open{sizeof(open)};
    open.fMask = SEE_MASK_FLAG_NO_UI;
    open.hwnd = owner;
    open.lpVerb = L"open";
    open.lpFile = target.c_str();
    open.nShow = SW_SHOWNORMAL;
    if (::ShellExecuteExW(&open))
        return;
    Strings strings;
    FbeRuntimeLocalization::LoadBundledPluginRuntimeStringFiles(instance, L"fbe.json", strings);
    const std::wstring message = std::wstring(Text(strings, L"fbe.export_pdf.result_open_failed",
        L"Could not open the selected location.")) + L"\r\n\r\n" + target.wstring();
    MessageBoxW(owner, message.c_str(), Text(strings, L"fbe.export_pdf.result_title", L"PDF saved"), MB_OK | MB_ICONWARNING);
} catch (...) { }

}
