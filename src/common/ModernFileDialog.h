#pragma once

#include <shobjidl.h>
#include <shlobj.h>
#include <atlbase.h>
#include "DiagnosticLog.h"
#include "win32/WindowIcons.h"
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace ModernFileDialog {
enum class Outcome { Accepted, Cancelled, Failed };

// A header-local TLS counter is not shared between the EXE and plugin DLLs.
// A message-only HWND is thread-owned, module-independent and gone at scope exit.
inline const std::wstring& ScopeName() { static thread_local const std::wstring name = L"FBE.NativeFileDialog.Scope." + std::to_wstring(::GetCurrentThreadId()); return name; }
inline HWND ScopeWindow() { return ::FindWindowExW(HWND_MESSAGE, NULL, ScopeName().c_str(), NULL); }
inline UINT ScopeChangedMessage() { static const UINT message = ::RegisterWindowMessageW(L"FBE.NativeFileDialog.ScopeChanged"); return message; }
inline bool IsShowingOnCurrentThread() { return ScopeWindow() != NULL; }
inline HWND CurrentOwnerOnThread() { return reinterpret_cast<HWND>(::GetPropW(ScopeWindow(), L"FBE.ScopeOwner")); }
inline HWND DialogWindowOnThread() {
    IFileDialog* dialog = reinterpret_cast<IFileDialog*>(::GetPropW(ScopeWindow(), L"FBE.ScopeDialog"));
    if(!dialog) return NULL;
    CComQIPtr<IOleWindow> window(dialog); HWND root = NULL;
    return window && SUCCEEDED(window->GetWindow(&root)) ? root : NULL;
}
inline void NotifyScopeChanged() {
    ::EnumThreadWindows(::GetCurrentThreadId(), [](HWND window, LPARAM message) -> BOOL {
        return ::SendMessageW(window, static_cast<UINT>(message), 0, 0) != 1;
    }, ScopeChangedMessage());
}
class ShowingScope {
    HWND state = NULL, previousOwner = NULL;
    HANDLE previousDialog = NULL;
    bool outer = false;
    bool registeredClass = false;
public:
    explicit ShowingScope(HWND owner) {
        state = ScopeWindow(); outer = state == NULL;
        if(outer) {
            WNDCLASSW klass={};klass.lpfnWndProc=::DefWindowProcW;klass.hInstance=::GetModuleHandleW(NULL);klass.lpszClassName=ScopeName().c_str();
            const ATOM atom=::RegisterClassW(&klass);
            registeredClass = atom != 0;
            if(atom || ::GetLastError()==ERROR_CLASS_ALREADY_EXISTS)
                state=::CreateWindowExW(0,ScopeName().c_str(),L"",0,0,0,0,0,HWND_MESSAGE,NULL,klass.hInstance,NULL);
        }
        if(!state) return;
        previousOwner = reinterpret_cast<HWND>(::GetPropW(state, L"FBE.ScopeOwner"));
        previousDialog = ::GetPropW(state, L"FBE.ScopeDialog");
        ::RemovePropW(state, L"FBE.ScopeDialog");
        if(owner) ::SetPropW(state, L"FBE.ScopeOwner", owner); else ::RemovePropW(state, L"FBE.ScopeOwner");
        if(outer && state) NotifyScopeChanged();
    }
    ~ShowingScope() {
        if(!state) {
            if(registeredClass) ::UnregisterClassW(ScopeName().c_str(),::GetModuleHandleW(NULL));
            return;
        }
        const HWND dialog=DialogWindowOnThread();
        if(dialog)::RemovePropW(dialog,L"FBE.NativeFileDialog");
        if(outer) {
            if(state)::DestroyWindow(state);
            if(registeredClass) ::UnregisterClassW(ScopeName().c_str(),::GetModuleHandleW(NULL));
            if(state)NotifyScopeChanged();
        }
        else {
            if(previousOwner) ::SetPropW(state, L"FBE.ScopeOwner", previousOwner);
            else ::RemovePropW(state, L"FBE.ScopeOwner");
            if(previousDialog) ::SetPropW(state, L"FBE.ScopeDialog", previousDialog);
            else ::RemovePropW(state, L"FBE.ScopeDialog");
        }
    }
    bool BindDialog(IFileDialog* dialog) { return state && ::SetPropW(state, L"FBE.ScopeDialog", reinterpret_cast<HANDLE>(dialog)) != FALSE; }
    bool Valid() const { return state != NULL; }
    ShowingScope(const ShowingScope&) = delete;
    ShowingScope& operator=(const ShowingScope&) = delete;
};

struct Request {
    bool save = false, allowMultiSelect = false, fileMustExist = false, pathMustExist = false, overwritePrompt = false;
    bool pickFolders = false, strictInitialFolder = false;
    std::wstring title, okButtonLabel, fileNameLabel, defaultExtension;
    std::wstring initialFileName, initialFolder;
    const COMDLG_FILTERSPEC* filters = nullptr; UINT filterCount = 0, filterIndex = 0;
    IFileDialogEvents* events = nullptr;
    std::function<HRESULT(IFileDialogCustomize*)> customize;
    std::function<void(IFileDialogCustomize*)> readCustomization;
    HINSTANCE iconModule = nullptr;
    UINT iconResource = 0;
};
struct Result { Outcome outcome = Outcome::Failed; HRESULT error = E_FAIL; UINT filterIndex = 0; std::vector<std::wstring> paths; };

inline std::wstring FilterLabel(std::wstring_view caption, std::wstring_view pattern) {
    if (pattern.empty()) return std::wstring(caption);
    // Some localized descriptions already end in a list of shell masks.
    const auto suffix = caption.rfind(L"(*");
    if (suffix != std::wstring_view::npos && caption.back() == L')') {
        caption = caption.substr(0, suffix);
        while (!caption.empty() && caption.back() == L' ') caption.remove_suffix(1);
    }
    std::wstring label(caption);
    if (!label.empty()) label += L' ';
    label += L'(';
    for (size_t index = 0; index < pattern.size(); ++index) {
        label += pattern[index];
        if (pattern[index] == L';' && index + 1 < pattern.size() && pattern[index + 1] != L' ')
            label += L' ';
    }
    label += L')';
    return label;
}

inline void AppendPath(IShellItem* item, std::vector<std::wstring>& paths) {
    PWSTR path = nullptr;
    if (item && SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path) { paths.push_back(path); CoTaskMemFree(path); }
}

inline HRESULT CreateShellItemFromPath(LPCWSTR path, IShellItem** item) {
    typedef HRESULT (WINAPI *CreateItemFromParsingName)(PCWSTR, IBindCtx*, REFIID, void**);
    HMODULE shell32 = GetModuleHandleW(L"shell32.dll");
    const CreateItemFromParsingName createItem = shell32
        ? reinterpret_cast<CreateItemFromParsingName>(GetProcAddress(shell32, "SHCreateItemFromParsingName")) : nullptr;
    return createItem ? createItem(path, nullptr, IID_IShellItem, reinterpret_cast<void**>(item)) : E_NOTIMPL;
}

// The shell initializes its caption inside Show. Wait for the visible
// IOleWindow before replacing its icons.
class FileDialogIcons {
public:
    FileDialogIcons(IFileDialog* dialog, HINSTANCE module, UINT resource) : m_module(module), m_resource(resource) {
        if(!module || !resource) return;
        m_window = dialog;
        if(!m_window) return;
        m_timer = ::SetTimer(nullptr, 0, 40, Apply);
        if(m_timer) {
            m_previous = s_active;
            s_active = this;
        }
    }
    ~FileDialogIcons() {
        if(m_timer) ::KillTimer(nullptr, m_timer);
        if(s_active == this) s_active = m_previous;
    }
    FileDialogIcons(const FileDialogIcons&) = delete;
    FileDialogIcons& operator=(const FileDialogIcons&) = delete;

private:
    static inline thread_local FileDialogIcons* s_active = nullptr;
    FileDialogIcons* m_previous = nullptr;
    UINT_PTR m_timer = 0;
    CComQIPtr<IOleWindow> m_window;
    HINSTANCE m_module;
    UINT m_resource;
    FbeWin32::WindowIcons m_icons;

    static void CALLBACK Apply(HWND, UINT, UINT_PTR timer, DWORD) {
        auto* current = s_active;
        if(!current || current->m_timer != timer) return;
        HWND window = nullptr;
        if(SUCCEEDED(current->m_window->GetWindow(&window)) && ::IsWindowVisible(window) &&
            current->m_icons.Attach(window, current->m_module, current->m_resource)) {
            ::KillTimer(nullptr, timer);
            current->m_timer = 0;
        }
    }
};

inline Result Show(HWND owner, const Request& request) {
    Result result;
    if (request.save && request.allowMultiSelect) { result.error = E_INVALIDARG; return result; }
    // The dialog outlives the scope's borrowed pointer, including on failure.
    CComPtr<IFileDialog> dialog;
    ShowingScope showing(owner);
    if(!showing.Valid()) { result.error = HRESULT_FROM_WIN32(ERROR_NOT_ENOUGH_MEMORY); return result; }
    HRESULT hr = E_FAIL;
    if (request.save) { CComPtr<IFileSaveDialog> save; hr = save.CoCreateInstance(CLSID_FileSaveDialog); dialog = save; }
    else { CComPtr<IFileOpenDialog> open; hr = open.CoCreateInstance(CLSID_FileOpenDialog); dialog = open; }
    if (FAILED(hr)) { result.error = hr; return result; }
    if(!showing.BindDialog(dialog)) { const DWORD error=::GetLastError(); result.error=HRESULT_FROM_WIN32(error?error:ERROR_NOT_ENOUGH_MEMORY); return result; }
    DWORD options = 0; hr = dialog->GetOptions(&options);
    if (FAILED(hr)) { result.error = hr; return result; }
    options |= FOS_FORCEFILESYSTEM;
    if (request.allowMultiSelect) options |= FOS_ALLOWMULTISELECT;
    if (request.fileMustExist) options |= FOS_FILEMUSTEXIST;
    if (request.pathMustExist) options |= FOS_PATHMUSTEXIST;
    if (request.overwritePrompt) options |= FOS_OVERWRITEPROMPT;
    if (request.pickFolders) options |= FOS_PICKFOLDERS;
    if (FAILED(hr = dialog->SetOptions(options))) { result.error = hr; return result; }
    if (!request.title.empty()) dialog->SetTitle(request.title.c_str());
    if (!request.okButtonLabel.empty()) dialog->SetOkButtonLabel(request.okButtonLabel.c_str());
    if (!request.fileNameLabel.empty()) dialog->SetFileNameLabel(request.fileNameLabel.c_str());
    if (!request.defaultExtension.empty()) dialog->SetDefaultExtension(request.defaultExtension.c_str());
    if (!request.initialFileName.empty()) dialog->SetFileName(request.initialFileName.c_str());
    if (request.filters && request.filterCount) {
        std::vector<std::wstring> labels;
        std::vector<COMDLG_FILTERSPEC> filters;
        labels.reserve(request.filterCount);
        filters.reserve(request.filterCount);
        for (UINT index = 0; index < request.filterCount; ++index) {
            const auto& original = request.filters[index];
            labels.push_back(FilterLabel(original.pszName ? original.pszName : L"",
                original.pszSpec ? original.pszSpec : L""));
            filters.push_back({labels.back().c_str(), original.pszSpec});
        }
        if (FAILED(hr = dialog->SetFileTypes(request.filterCount, filters.data()))) { result.error = hr; return result; }
    }
    if (request.filterIndex && FAILED(hr = dialog->SetFileTypeIndex(request.filterIndex))) { result.error = hr; return result; }
    if (!request.initialFolder.empty()) {
        IShellItem* rawFolder = nullptr;
        hr = CreateShellItemFromPath(request.initialFolder.c_str(), &rawFolder);
        if (SUCCEEDED(hr)) {
            CComPtr<IShellItem> folder;
            folder.Attach(rawFolder);
            hr = dialog->SetFolder(folder);
        }
        if (request.strictInitialFolder && FAILED(hr)) { result.error = hr; return result; }
    }
    CComPtr<IFileDialogCustomize> customize;
    if (request.customize || request.readCustomization) {
        if (FAILED(hr = dialog->QueryInterface(IID_PPV_ARGS(&customize)))) { result.error = hr; return result; }
        if (request.customize && FAILED(hr = request.customize(customize))) { result.error = hr; return result; }
    }
    DWORD cookie = 0;
    if (request.events && FAILED(hr = dialog->Advise(request.events, &cookie))) { result.error = hr; return result; }
    {
        FileDialogIcons icons(dialog, request.iconModule, request.iconResource);
        hr = dialog->Show(owner);
    }
    if (cookie) dialog->Unadvise(cookie);
    if (hr == HRESULT_FROM_WIN32(ERROR_CANCELLED)) { result.outcome = Outcome::Cancelled; result.error = hr; return result; }
    if (FAILED(hr)) { result.error = hr; return result; }
    dialog->GetFileTypeIndex(&result.filterIndex);
    if (request.readCustomization) request.readCustomization(customize);
    if (request.allowMultiSelect) {
        CComPtr<IFileOpenDialog> open; CComPtr<IShellItemArray> items;
        if (FAILED(hr = dialog->QueryInterface(IID_PPV_ARGS(&open))) || FAILED(hr = open->GetResults(&items)) || !items) { result.error = FAILED(hr) ? hr : E_FAIL; return result; }
        DWORD count = 0; items->GetCount(&count);
        for (DWORD i = 0; i < count; ++i) { CComPtr<IShellItem> item; if (SUCCEEDED(items->GetItemAt(i, &item))) AppendPath(item, result.paths); }
    } else {
        CComPtr<IShellItem> item; if (FAILED(hr = dialog->GetResult(&item))) { result.error = hr; return result; } AppendPath(item, result.paths);
    }
    if (result.paths.empty()) { result.error = E_FAIL; return result; }
    result.outcome = Outcome::Accepted; result.error = S_OK; return result;
}
}
