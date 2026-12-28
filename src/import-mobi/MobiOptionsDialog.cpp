#include "MobiOptionsDialog.h"
#include "MobiOptionsResource.h"
#include "../common/RuntimeLocalizationCommon.h"

namespace FbeMobi {
namespace {

struct DialogState {
    FormatProbeResult probe;
    ImportOptions options;
    std::map<std::wstring, ATL::CStringW> strings;
};

struct Check {
    int id;
    bool ImportOptions::*field;
    const wchar_t* key;
};

constexpr Check Checks[] = {
    {IDC_MOBI_COVER, &ImportOptions::cover, L"fbe.import_mobi.cover"},
    {IDC_MOBI_IMAGES, &ImportOptions::images, L"fbe.import_mobi.images"},
    {IDC_MOBI_NOTES, &ImportOptions::notes, L"fbe.import_mobi.notes"},
    {IDC_MOBI_LINKS, &ImportOptions::links, L"fbe.import_mobi.links"},
};

const wchar_t* Text(const DialogState& state, const wchar_t* key, const wchar_t* fallback = L"")
{
    const auto found = state.strings.find(key);
    return found == state.strings.end() ? fallback : found->second.GetString();
}

void ApplyOptions(HWND dialog, const ImportOptions& options)
{
    for (const auto& check : Checks)
        ::CheckDlgButton(dialog, check.id, options.*check.field ? BST_CHECKED : BST_UNCHECKED);
}

const wchar_t* FormatName(BookKind kind)
{
    switch (kind) {
    case BookKind::PalmDoc: return L"PalmDOC";
    case BookKind::Kf7: return L"Mobipocket (KF7)";
    case BookKind::Kf8: return L"Kindle (KF8)";
    case BookKind::Hybrid: return L"Mobipocket / Kindle (KF7 + KF8)";
    default: return L"";
    }
}

INT_PTR CALLBACK DialogProc(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam)
{
    auto* state = reinterpret_cast<DialogState*>(::GetWindowLongPtrW(dialog, DWLP_USER));
    if (message == WM_INITDIALOG) {
        state = reinterpret_cast<DialogState*>(lParam);
        ::SetWindowLongPtrW(dialog, DWLP_USER, reinterpret_cast<LONG_PTR>(state));
        ::SetWindowTextW(dialog, Text(*state, L"fbe.import_mobi.options_title", L"Import Mobipocket / Kindle"));
        ::SetDlgItemTextW(dialog, IDC_MOBI_KIND, FormatName(state->probe.kind));
        const auto status = state->probe.status == ProbeStatus::Ok ?
            Text(*state, L"fbe.import_mobi.unprotected", L"No DRM detected.") :
            state->probe.status == ProbeStatus::Protected ?
            Text(*state, L"fbe.import_mobi.protected", L"The book is protected.") :
            Text(*state, L"fbe.import_mobi.invalid", L"The book is unreadable or has an unsupported format.");
        ::SetDlgItemTextW(dialog, IDC_MOBI_STATUS, status);
        const bool available = state->probe.status == ProbeStatus::Ok;
        for (const auto& check : Checks) {
            if (const auto* label = Text(*state, check.key); *label)
                ::SetDlgItemTextW(dialog, check.id, label);
            ::EnableWindow(::GetDlgItem(dialog, check.id), available);
        }
        if (const auto* label = Text(*state, L"fbe.import_mobi.defaults"); *label)
            ::SetDlgItemTextW(dialog, IDC_MOBI_DEFAULTS, label);
        if (const auto* label = Text(*state, L"fbe.import_mobi.confirm"); *label)
            ::SetDlgItemTextW(dialog, IDOK, label);
        if (const auto* label = Text(*state, L"fbe.import_mobi.cancel"); *label)
            ::SetDlgItemTextW(dialog, IDCANCEL, label);
        ::EnableWindow(::GetDlgItem(dialog, IDOK), available);
        ::EnableWindow(::GetDlgItem(dialog, IDC_MOBI_DEFAULTS), available);
        ApplyOptions(dialog, state->options);
        if (!available) {
            ::SendMessageW(dialog, DM_SETDEFID, IDCANCEL, 0);
            ::SetFocus(::GetDlgItem(dialog, IDCANCEL));
            return FALSE;
        }
        return TRUE;
    }
    if (message == WM_COMMAND && state) {
        switch (LOWORD(wParam)) {
        case IDOK:
            if (state->probe.status != ProbeStatus::Ok)
                return TRUE;
            for (const auto& check : Checks)
                state->options.*check.field = ::IsDlgButtonChecked(dialog, check.id) == BST_CHECKED;
            ::EndDialog(dialog, IDOK);
            return TRUE;
        case IDCANCEL:
            ::EndDialog(dialog, IDCANCEL);
            return TRUE;
        case IDC_MOBI_DEFAULTS:
            ApplyOptions(dialog, {});
            return TRUE;
        }
    }
    return FALSE;
}

}

HRESULT ShowMobiOptions(HINSTANCE instance, HWND owner, FormatProbeResult probe, ImportOptions& options)
{
    DialogState state{probe, options, {}};
    FbeRuntimeLocalization::LoadBundledPluginRuntimeStringFiles(instance, L"fbe.json", state.strings);
    const auto result = ::DialogBoxParamW(instance, MAKEINTRESOURCEW(IDD_MOBI_OPTIONS), owner,
        DialogProc, reinterpret_cast<LPARAM>(&state));
    if (result == IDOK) {
        options = state.options;
        return S_OK;
    }
    if (result == IDCANCEL)
        return HRESULT_FROM_WIN32(ERROR_CANCELLED);
    const auto error = ::GetLastError();
    return error ? HRESULT_FROM_WIN32(error) : E_FAIL;
}

}
