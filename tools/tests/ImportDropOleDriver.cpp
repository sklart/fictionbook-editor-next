#define UNICODE
#define _UNICODE
#define STRICT_TYPED_ITEMIDS
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <shlobj.h>
#include <atlbase.h>
#include <atomic>
#include <cstdio>
#include <cwchar>
#include <cstring>
#include <memory>
#include <string_view>
#include <thread>
#include <vector>
#include "../../src/import-mobi/MobiOptionsResource.h"
#include "../../src/fbe/resource.h"

namespace {

class DropSource final : public IDropSource {
public:
    explicit DropSource(HWND target) : expected(target) {}

    STDMETHOD(QueryInterface)(REFIID id, void** value) override
    {
        *value = nullptr;
        if (id != IID_IUnknown && id != IID_IDropSource) return E_NOINTERFACE;
        *value = static_cast<IDropSource*>(this);
        AddRef();
        return S_OK;
    }
    STDMETHOD_(ULONG, AddRef)() override { return 2; }
    STDMETHOD_(ULONG, Release)() override { return 1; }
    STDMETHOD(QueryContinueDrag)(BOOL escape, DWORD) override
    {
        if (escape) return DRAGDROP_S_CANCEL;
        if (!release) return S_OK;
        const DWORD position = GetMessagePos();
        const POINT point{GET_X_LPARAM(position), GET_Y_LPARAM(position)};
        wchar_t target[128]{};
        const HWND arrived = WindowFromPoint(point);
        hitTarget = arrived == expected;
        GetClassNameW(arrived, target, _countof(target));
        wprintf(L"queue-position=%ld,%ld\nqueue-window=%ls\n", point.x, point.y, target);
        return DRAGDROP_S_DROP;
    }
    STDMETHOD(GiveFeedback)(DWORD) override { return DRAGDROP_S_USEDEFAULTCURSORS; }

    std::atomic<bool> release{false};
    bool hitTarget = false;

private:
    HWND expected;
};

struct Target {
    DWORD process;
    const wchar_t* windowClass;
    HWND window = nullptr;
    bool allowHidden = false;

    static BOOL CALLBACK Find(HWND window, LPARAM value)
    {
        auto& target = *reinterpret_cast<Target*>(value);
        DWORD process = 0;
        wchar_t name[128]{};
        RECT area{};
        GetWindowThreadProcessId(window, &process);
        GetClassNameW(window, name, _countof(name));
        if (process != target.process || wcscmp(name, target.windowClass) != 0 ||
            (!target.allowHidden && (!IsWindowVisible(window) || !GetWindowRect(window, &area) ||
            area.right - area.left < 10 || area.bottom - area.top < 10)))
            return TRUE;
        target.window = window;
        return FALSE;
    }
};

struct FreePidl {
    void operator()(ITEMIDLIST_ABSOLUTE* list) const { CoTaskMemFree(list); }
};

HRESULT ShellFiles(int count, wchar_t** paths, IDataObject** result)
{
    std::vector<std::unique_ptr<ITEMIDLIST_ABSOLUTE, FreePidl>> files;
    std::vector<PCUITEMID_CHILD> children;
    std::unique_ptr<ITEMIDLIST_ABSOLUTE, FreePidl> parent;
    for (int index = 0; index < count; ++index) {
        PIDLIST_ABSOLUTE file = nullptr;
        const HRESULT hr = SHParseDisplayName(paths[index], nullptr, &file, 0, nullptr);
        if (FAILED(hr)) return hr;
        files.emplace_back(file);
        std::unique_ptr<ITEMIDLIST_ABSOLUTE, FreePidl> current(ILCloneFull(file));
        if (!current || !ILRemoveLastID(current.get())) return E_INVALIDARG;
        if (!parent) parent = std::move(current);
        else if (!ILIsEqual(parent.get(), current.get())) return E_INVALIDARG;
        children.push_back(ILFindLastID(file));
    }
    ATL::CComPtr<IShellFolder> folder;
    HRESULT hr = SHGetDesktopFolder(&folder);
    if (FAILED(hr)) return hr;
    if (!ILIsEmpty(parent.get())) {
        ATL::CComPtr<IShellFolder> selectedFolder;
        hr = folder->BindToObject(parent.get(), nullptr, IID_PPV_ARGS(&selectedFolder));
        if (FAILED(hr)) return hr;
        folder = selectedFolder;
    }
    return folder->GetUIObjectOf(nullptr, static_cast<UINT>(children.size()), children.data(),
        IID_IDataObject, nullptr, reinterpret_cast<void**>(result));
}

HRESULT Drop(IDataObject* files, HWND target, POINT screenPoint, DWORD& effect)
{
    const DWORD thread = GetCurrentThreadId();
    DropSource source(target);
    // On the hidden desktop the physical cursor is inaccessible. Feed mouse
    // messages to OLE's own capture window, letting DoDragDrop locate and call
    // the registered target. This leaves the input desktop and pointer alone.
    std::thread mouse([&] {
        GUITHREADINFO state{};
        state.cbSize = sizeof(state);
        for (int attempt = 0; attempt < 30; ++attempt) {
            if (GetGUIThreadInfo(thread, &state) && state.hwndCapture) break;
            Sleep(25);
        }
        if (!state.hwndCapture) return;
        POINT point = screenPoint;
        ScreenToClient(state.hwndCapture, &point);
        const LPARAM coordinates = MAKELPARAM(point.x, point.y);
        for (int move = 0; move < 3; ++move) {
            PostMessageW(state.hwndCapture, WM_MOUSEMOVE, MK_LBUTTON, coordinates);
            Sleep(75);
        }
        source.release = true;
        PostMessageW(state.hwndCapture, WM_LBUTTONUP, 0, coordinates);
    });
    const HRESULT result = DoDragDrop(files, &source, DROPEFFECT_COPY, &effect);
    mouse.join();
    return result == DRAGDROP_S_DROP && !source.hitTarget ? E_UNEXPECTED : result;
}

bool ConfirmMobiOptions(HWND owner, bool fallback)
{
    const DWORD thread = GetWindowThreadProcessId(owner, nullptr);
    const auto deadline = GetTickCount64() + 8000;
    do {
        struct Dialog {
            HWND owner;
            HWND match = nullptr;
        } dialog{owner};
        EnumThreadWindows(thread, [](HWND window, LPARAM parameter) -> BOOL {
            auto& probe = *reinterpret_cast<Dialog*>(parameter);
            if (GetWindow(window, GW_OWNER) != probe.owner || !IsWindowVisible(window) ||
                !GetDlgItem(window, IDC_MOBI_BOOK_COUNTS) || !GetDlgItem(window, IDC_MOBI_SECTIONS) ||
                !IsWindowEnabled(GetDlgItem(window, IDOK)))
                return TRUE;
            probe.match = window;
            return FALSE;
        }, reinterpret_cast<LPARAM>(&dialog));
        if (dialog.match) {
            if (fallback) {
                for (const int id : {IDC_MOBI_KF7_FALLBACK, IDC_MOBI_WRITE_LOG, IDC_MOBI_SAVE_COPY}) {
                    const auto option = GetDlgItem(dialog.match, id);
                    if (!IsWindowEnabled(option) || SendMessageW(option, BM_GETCHECK, 0, 0) != BST_UNCHECKED)
                        return false;
                    SendMessageW(option, BM_SETCHECK, BST_CHECKED, 0);
                }
            }
            return PostMessageW(dialog.match, WM_COMMAND, IDOK, 0) != FALSE;
        }
        Sleep(25);
    } while (GetTickCount64() < deadline);
    return false;
}

bool CancelMobiProgress(HWND owner)
{
    const DWORD thread = GetWindowThreadProcessId(owner, nullptr);
    const auto deadline = GetTickCount64() + 10000;
    do {
        struct Dialog {
            HWND owner;
            HWND match = nullptr;
        } dialog{owner};
        EnumThreadWindows(thread, [](HWND window, LPARAM parameter) -> BOOL {
            auto& probe = *reinterpret_cast<Dialog*>(parameter);
            if (GetWindow(window, GW_OWNER) != probe.owner || !IsWindowVisible(window) ||
                !GetDlgItem(window, IDC_MOBI_PROGRESS_BAR) || !IsWindowEnabled(GetDlgItem(window, IDCANCEL)))
                return TRUE;
            probe.match = window;
            return FALSE;
        }, reinterpret_cast<LPARAM>(&dialog));
        if (dialog.match && SendDlgItemMessageW(dialog.match, IDC_MOBI_PROGRESS_BAR, PBM_GETPOS, 0, 0) >= 1) {
            const auto started = GetTickCount64();
            if (!PostMessageW(dialog.match, WM_COMMAND, IDCANCEL, 0))
                return false;
            do {
                if (!IsWindow(dialog.match)) {
                    wprintf(L"mobi-progress-cancel-ms=%llu\n", GetTickCount64() - started);
                    return true;
                }
                Sleep(25);
            } while (GetTickCount64() - started < 15000);
            return false;
        }
        Sleep(25);
    } while (GetTickCount64() < deadline);
    return false;
}

enum class MobiNotice { Diagnostics, Kf7Fallback, MissingImage };

bool ConfirmMobiNotice(HWND owner, MobiNotice kind)
{
    const auto thread = GetWindowThreadProcessId(owner, nullptr);
    const auto deadline = GetTickCount64() + 8000;
    do {
        struct Notice { HWND owner; MobiNotice kind; HWND window = nullptr; } notice{owner, kind};
        EnumThreadWindows(thread, [](HWND window, LPARAM data) -> BOOL {
            auto& target = *reinterpret_cast<Notice*>(data);
            const auto field = GetDlgItem(window, IDC_MOBI_NOTICE_TEXT);
            if (!field || GetAncestor(window, GA_ROOTOWNER) != target.owner || !IsWindowVisible(window))
                return TRUE;
            wchar_t text[1024]{};
            SendMessageW(field, WM_GETTEXT, _countof(text), reinterpret_cast<LPARAM>(text));
            const std::wstring_view message(text);
            const bool matches = target.kind == MobiNotice::Diagnostics ?
                message.find(L"Диагностические файлы импорта сохранены.") == 0 &&
                    message.find(L".ImportMOBI.log") != message.npos && message.find(L".imported.fb2") != message.npos :
                target.kind == MobiNotice::Kf7Fallback ?
                    message == L"Текст KF8 не удалось декодировать. Импортирована часть KF7." :
                    message.find(L"Не удалось найти ресурс изображения: ") == 0 &&
                    message.find(L"resource00001.dat") != message.npos;
            if (!matches)
                return TRUE;
            target.window = window;
            return FALSE;
        }, reinterpret_cast<LPARAM>(&notice));
        if (notice.window)
            return PostMessageW(notice.window, WM_COMMAND, IDOK, 0) != FALSE;
        Sleep(25);
    } while (GetTickCount64() < deadline);
    return false;
}

bool RunBatchImport(HWND owner, int inputs)
{
    const auto thread = GetWindowThreadProcessId(owner, nullptr);
    const auto deadline = GetTickCount64() + 20000;
    HWND dialog = nullptr;
    while (!dialog && GetTickCount64() < deadline) {
        struct FindBatch { HWND owner; HWND result = nullptr; } probe{owner};
        EnumThreadWindows(thread, [](HWND window, LPARAM data) -> BOOL {
            auto& target = *reinterpret_cast<FindBatch*>(data);
            if (GetWindow(window, GW_OWNER) != target.owner || !IsWindowVisible(window) ||
                !GetDlgItem(window, IDC_CONVERT_BOOKS))
                return TRUE;
            target.result = window;
            return FALSE;
        }, reinterpret_cast<LPARAM>(&probe));
        dialog = probe.result;
        if (!dialog)
            Sleep(25);
    }
    if (!dialog)
        return false;
    const auto list = GetDlgItem(dialog, IDC_CONVERT_BOOKS);
    const auto rows = static_cast<int>(SendMessageW(list, LVM_GETITEMCOUNT, 0, 0));
    wprintf(L"batch-inputs=%d\n", rows);
    if (rows != inputs || !IsWindowEnabled(GetDlgItem(dialog, IDC_CONVERT_START)))
        return false;
    PostMessageW(dialog, WM_COMMAND, IDC_CONVERT_START, 0);
    while (GetTickCount64() < deadline) {
        if (IsWindowEnabled(GetDlgItem(dialog, IDC_CONVERT_SAVE))) {
            wprintf(L"batch-results=%lld\n", static_cast<long long>(SendMessageW(list, LVM_GETITEMCOUNT, 0, 0)));
            PostMessageW(dialog, WM_COMMAND, IDCANCEL, 0);
            return true;
        }
        Sleep(25);
    }
    return false;
}

bool DropBatchFiles(HWND owner, int count, wchar_t** paths)
{
    // This scenario exercises the batch window after the file drop. The
    // other scenarios exercise OLE drag transport on the private desktop.
    std::size_t characters = 1;
    for (int i = 0; i < count; ++i)
        characters += wcslen(paths[i]) + 1;
    const auto memory = GlobalAlloc(GHND, sizeof(DROPFILES) + characters * sizeof(wchar_t));
    if (!memory)
        return false;
    auto* drop = static_cast<DROPFILES*>(GlobalLock(memory));
    if (!drop) {
        GlobalFree(memory);
        return false;
    }
    drop->pFiles = sizeof(DROPFILES);
    drop->fWide = TRUE;
    auto* out = reinterpret_cast<wchar_t*>(drop + 1);
    for (int i = 0; i < count; ++i) {
        const auto entries = wcslen(paths[i]) + 1;
        std::memcpy(out, paths[i], entries * sizeof(wchar_t));
        out += entries;
    }
    GlobalUnlock(memory);
    if (PostMessageW(owner, WM_DROPFILES, reinterpret_cast<WPARAM>(memory), 0))
        return true;
    GlobalFree(memory);
    return false;
}

int Run(int count, wchar_t** arguments)
{
    const DWORD process = wcstoul(arguments[1], nullptr, 10);
    wchar_t runBatch[2]{};
    const bool batch = GetEnvironmentVariableW(L"FBE_NEXT_TEST_RUN_BATCH", runBatch, _countof(runBatch)) == 1 &&
        runBatch[0] == L'1';
    wchar_t accept[2]{};
    const bool confirmMobi = GetEnvironmentVariableW(L"FBE_NEXT_TEST_CONFIRM_MOBI", accept, _countof(accept)) == 1;
    const bool cancelMobi = confirmMobi && accept[0] == L'4';
    Target frame{process, L"FictionBookEditorFrame", nullptr, batch};
    Target target{process, arguments[2]};
    const auto readyDeadline = GetTickCount64() + 12000;
    do {
        EnumWindows(Target::Find, reinterpret_cast<LPARAM>(&frame));
        if (frame.window) {
            if (!batch)
                EnumChildWindows(frame.window, Target::Find, reinterpret_cast<LPARAM>(&target));
        }
        if (frame.window || !batch)
            break;
        Sleep(50);
    } while (GetTickCount64() < readyDeadline);
    if (!frame.window) {
        wprintf(L"editor-frame=missing\n");
        return 3;
    }
    struct CloseEditor {
        HWND owner;
        ~CloseEditor() { if (owner) PostMessageW(owner, WM_CLOSE, 0, 0); }
    } close{batch || cancelMobi ? frame.window : nullptr};
    wchar_t originalTitle[256]{};
    if (batch || cancelMobi) {
        wchar_t expectedDocument[MAX_PATH]{};
        const auto length = GetEnvironmentVariableW(L"FBE_NEXT_TEST_SHELL_DROP_ORIGINAL_NAME",
            expectedDocument, _countof(expectedDocument));
        if (!length || length >= _countof(expectedDocument))
            return 14;
        // Startup enters the message loop before the first idle title update.
        const auto deadline = GetTickCount64() + 10000;
        while (IsWindow(frame.window) && GetTickCount64() < deadline) {
            GetWindowTextW(frame.window, originalTitle, _countof(originalTitle));
            if (wcsstr(originalTitle, expectedDocument)) {
                if (batch)
                    break;
                target.window = nullptr;
                EnumChildWindows(frame.window, Target::Find, reinterpret_cast<LPARAM>(&target));
                if (target.window)
                    break;
            }
            Sleep(25);
        }
        if (!wcsstr(originalTitle, expectedDocument)) {
            wprintf(L"original-document-title-missing=1\noriginal-title=%ls\n", originalTitle);
            return 14;
        }
    }
    if (batch) {
        wchar_t after[256]{};
        const bool finished = DropBatchFiles(frame.window, count - 4, arguments + 4)
            && RunBatchImport(frame.window, count - 4);
        GetWindowTextW(frame.window, after, _countof(after));
        const bool unchanged = wcscmp(originalTitle, after) == 0;
        wprintf(L"batch-document-unchanged=%d\n", unchanged);
        if (!unchanged)
            wprintf(L"batch-title-before=%ls\nbatch-title-after=%ls\n", originalTitle, after);
        return finished && unchanged ? 0 : 12;
    }
    if (!target.window) {
        wprintf(L"target-window=missing\n");
        return 4;
    }
    RECT area{};
    GetWindowRect(target.window, &area);
    const POINT point{(area.left + area.right) / 2, (area.top + area.bottom) / 2};
    if (const auto actual = WindowFromPoint(point); actual != target.window) {
        wchar_t hit[128]{};
        GetClassNameW(actual, hit, _countof(hit));
        wprintf(L"hit-window=%ls\n", hit);
        return 5;
    }

    ATL::CComPtr<IDataObject> files;
    const HRESULT read = ShellFiles(count - 4, arguments + 4, &files);
    if (FAILED(read)) {
        wprintf(L"shell=0x%08lX\n", static_cast<unsigned long>(read));
        return 6;
    }
    DWORD effect{};
    const HRESULT result = Drop(files, target.window, point, effect);
    wprintf(L"target=%ls\nresult=0x%08lX\neffect=%lu\n", target.windowClass,
        static_cast<unsigned long>(result), effect);
    if (result != DRAGDROP_S_DROP || effect != DROPEFFECT_COPY)
        return 7;
    if (confirmMobi && (accept[0] == L'1' || accept[0] == L'2' || accept[0] == L'3' || cancelMobi)) {
        const bool fallback = accept[0] == L'2';
        const bool confirmed = ConfirmMobiOptions(frame.window, fallback);
        wprintf(L"mobi-options=%ls\n", confirmed ? L"confirmed" : L"missing");
        if (!confirmed)
            return 8;
        if (cancelMobi) {
            const bool cancelled = CancelMobiProgress(frame.window);
            wchar_t after[256]{};
            GetWindowTextW(frame.window, after, _countof(after));
            const bool unchanged = originalTitle[0] && wcscmp(originalTitle, after) == 0;
            wprintf(L"mobi-progress-cancelled=%d\nmobi-document-unchanged=%d\n", cancelled, unchanged);
            if (!unchanged)
                wprintf(L"mobi-title-before=%ls\nmobi-title-after=%ls\n", originalTitle, after);
            return cancelled && unchanged ? 0 : 13;
        }
        if (fallback) {
            const bool diagnostics = ConfirmMobiNotice(frame.window, MobiNotice::Diagnostics);
            wprintf(L"mobi-diagnostic-notice=%ls\n", diagnostics ? L"confirmed" : L"missing");
            if (!diagnostics)
                return 9;
            const bool warned = ConfirmMobiNotice(frame.window, MobiNotice::Kf7Fallback);
            wprintf(L"mobi-kf7-warning=%ls\n", warned ? L"confirmed" : L"missing");
            if (!warned)
                return 10;
        }
        if (accept[0] == L'3') {
            const bool warned = ConfirmMobiNotice(frame.window, MobiNotice::MissingImage);
            wprintf(L"mobi-missing-image-warning=%ls\n", warned ? L"confirmed" : L"missing");
            if (!warned)
                return 11;
        }
    }
    return 0;
}

} // namespace

int wmain(int argc, wchar_t** argv)
{
    if (argc < 5 || FAILED(OleInitialize(nullptr))) return 2;
    FILE* report = nullptr;
    const int result = _wfreopen_s(&report, argv[3], L"wt", stdout) ? 2 : Run(argc, argv);
    OleUninitialize();
    return result;
}
