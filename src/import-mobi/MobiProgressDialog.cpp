#include "MobiProgressDialog.h"
#include "MobiOptionsResource.h"
#include "../common/RuntimeLocalizationCommon.h"

#include <atomic>
#include <commctrl.h>
#include <thread>

namespace FbeMobi {
namespace {

constexpr UINT_PTR ProgressTimer = 1;
constexpr UINT ProgressChanged = WM_APP + 17;
constexpr HRESULT Cancelled = HRESULT_FROM_WIN32(ERROR_CANCELLED);

struct DialogState {
    const ImportJob& job;
    const IsCancelled& hostCancelled;
    const ImportProgress& report;
    std::map<std::wstring, ATL::CStringW> strings;
    std::thread worker;
    std::atomic<bool> stop{false};
    std::atomic<bool> done{false};
    std::atomic<ImportPhase> phase{ImportPhase::Reading};
    std::optional<ImportPhase> reported;
    HRESULT result = E_FAIL;

    void Run(HWND dialog)
    {
        const auto apartment = ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        result = apartment;
        if (SUCCEEDED(apartment)) {
            try {
                result = job([&] { return stop.load(); }, [&](ImportPhase next) {
                    phase.store(next);
                    ::PostMessageW(dialog, ProgressChanged, 0, 0);
                });
            } catch (const ATL::CAtlException& error) {
                result = error.m_hr;
            } catch (const std::bad_alloc&) {
                result = E_OUTOFMEMORY;
            } catch (...) {
                result = E_FAIL;
            }
            ::CoUninitialize();
        }
        done.store(true, std::memory_order_release);
        ::PostMessageW(dialog, ProgressChanged, 0, 0);
    }
};

const wchar_t* Text(const DialogState& state, const wchar_t* key, const wchar_t* fallback)
{
    const auto entry = state.strings.find(key);
    return entry == state.strings.end() ? fallback : entry->second.GetString();
}

void RequestCancel(HWND dialog, DialogState& state)
{
    state.stop.store(true);
    ::SetDlgItemTextW(dialog, IDC_MOBI_PROGRESS_STATUS,
        Text(state, L"fbe.import_mobi.progress_cancelling", L"Cancelling import…"));
    ::EnableWindow(::GetDlgItem(dialog, IDCANCEL), FALSE);
}

void UpdateProgress(HWND dialog, DialogState& state)
{
    const auto phase = state.phase.load();
    if (state.reported == phase)
        return;
    const wchar_t* caption = L"";
    switch (phase) {
    case ImportPhase::Reading:
        caption = Text(state, L"fbe.import_mobi.progress_reading", L"Opening the book…");
        break;
    case ImportPhase::Extracting:
        caption = Text(state, L"fbe.import_mobi.progress_extracting", L"Extracting book contents…");
        break;
    case ImportPhase::Converting:
        caption = Text(state, L"fbe.import_mobi.progress_converting", L"Converting and validating FB2…");
        break;
    }
    const auto first = state.reported ? static_cast<int>(*state.reported) + 1 : 0;
    state.reported = phase;
    ::SetDlgItemTextW(dialog, IDC_MOBI_PROGRESS_STATUS, caption);
    ::SendDlgItemMessageW(dialog, IDC_MOBI_PROGRESS_BAR, PBM_SETPOS, static_cast<WPARAM>(phase), 0);
    if (state.report) {
        for (auto stage = first; stage <= static_cast<int>(phase); ++stage)
            state.report(static_cast<ImportPhase>(stage));
    }
}

INT_PTR CALLBACK DialogProc(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam)
try {
    auto* state = reinterpret_cast<DialogState*>(::GetWindowLongPtrW(dialog, DWLP_USER));
    if (message == WM_INITDIALOG) {
        state = reinterpret_cast<DialogState*>(lParam);
        ::SetWindowLongPtrW(dialog, DWLP_USER, reinterpret_cast<LONG_PTR>(state));
        ::SetWindowTextW(dialog, Text(*state, L"fbe.import_mobi.options_title", L"Import Mobipocket / Kindle"));
        ::SetDlgItemTextW(dialog, IDCANCEL, Text(*state, L"fbe.import_mobi.cancel", L"Cancel"));
        ::SendDlgItemMessageW(dialog, IDC_MOBI_PROGRESS_BAR, PBM_SETRANGE32, 0, 3);
        UpdateProgress(dialog, *state);
        if (!::SetTimer(dialog, ProgressTimer, 50, nullptr)) {
            ::EndDialog(dialog, IDABORT);
            return TRUE;
        }
        state->worker = std::thread(&DialogState::Run, state, dialog);
        return TRUE;
    }
    if (!state)
        return FALSE;
    if (message == WM_CLOSE || (message == WM_COMMAND && LOWORD(wParam) == IDCANCEL)) {
        RequestCancel(dialog, *state);
        return TRUE;
    }
    if (message == ProgressChanged || (message == WM_TIMER && wParam == ProgressTimer)) {
        if (!state->stop.load()) {
            if (state->hostCancelled && state->hostCancelled())
                RequestCancel(dialog, *state);
            else
                UpdateProgress(dialog, *state);
        }
        if (state->done.load(std::memory_order_acquire))
            ::EndDialog(dialog, state->stop.load() ? IDCANCEL : IDOK);
        return TRUE;
    }
    return FALSE;
} catch (...) {
    ::EndDialog(dialog, IDABORT);
    return TRUE;
}

}

HRESULT RunMobiImportWithProgress(HINSTANCE instance, HWND owner, const ImportJob& job,
    const IsCancelled& hostCancelled, const ImportProgress& report)
{
    const INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_PROGRESS_CLASS};
    if (!::InitCommonControlsEx(&controls))
        return E_FAIL;
    DialogState state{job, hostCancelled, report};
    FbeRuntimeLocalization::LoadBundledPluginRuntimeStringFiles(instance, L"fbe.json", state.strings);
    const auto result = ::DialogBoxParamW(instance, MAKEINTRESOURCEW(IDD_MOBI_PROGRESS), owner,
        DialogProc, reinterpret_cast<LPARAM>(&state));
    const auto error = result == -1 ? ::GetLastError() : ERROR_SUCCESS;
    state.stop.store(true);
    if (state.worker.joinable())
        state.worker.join();
    if (result == IDCANCEL)
        return Cancelled;
    if (result == IDOK)
        return state.result;
    return error ? HRESULT_FROM_WIN32(error) : E_FAIL;
}

}
