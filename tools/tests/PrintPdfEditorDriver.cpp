#define UNICODE
#define _UNICODE
#include <windows.h>

#include "../../src/export-pdf/PreviewResources.h"
#include "../../src/fbe/resource.h"
#include "../../third_party/scintilla/include/Scintilla.h"

#include <cstdio>
#include <cwchar>
#include <filesystem>
#include <string>
#include <string_view>

namespace {

template<typename Ready>
bool WaitFor(Ready ready, ULONGLONG milliseconds = 15000)
{
    const auto deadline = GetTickCount64() + milliseconds;
    do {
        if (ready())
            return true;
        Sleep(25);
    } while (GetTickCount64() < deadline);
    return false;
}

bool ClassIs(HWND window, const wchar_t* expected)
{
    wchar_t name[64]{};
    return GetClassNameW(window, name, _countof(name)) && std::wcscmp(name, expected) == 0;
}

HWND FindWindowOf(HWND parent, DWORD process, const wchar_t* windowClass)
{
    struct Search { DWORD process; const wchar_t* windowClass; HWND found = nullptr; };
    Search search{process, windowClass};
    const auto find = [](HWND window, LPARAM data) -> BOOL {
        auto& lookup = *reinterpret_cast<Search*>(data);
        DWORD pid = 0;
        GetWindowThreadProcessId(window, &pid);
        if (lookup.process != pid || !IsWindowVisible(window) || !ClassIs(window, lookup.windowClass))
            return TRUE;
        lookup.found = window;
        return FALSE;
    };
    if (parent)
        EnumChildWindows(parent, find, reinterpret_cast<LPARAM>(&search));
    else
        EnumWindows(find, reinterpret_cast<LPARAM>(&search));
    return search.found;
}

HWND FindExportDialog(HWND frame, bool preview)
{
    struct Search { HWND frame; bool preview; HWND found = nullptr; };
    Search search{frame, preview};
    EnumThreadWindows(GetWindowThreadProcessId(frame, nullptr), [](HWND window, LPARAM data) -> BOOL {
        auto& lookup = *reinterpret_cast<Search*>(data);
        if (GetWindow(window, GW_OWNER) != lookup.frame || !IsWindowVisible(window) || !ClassIs(window, L"#32770"))
            return TRUE;
        const auto valid = lookup.preview ? GetDlgItem(window, IDC_PDF_CANVAS) != nullptr :
            FindWindowExW(window, nullptr, L"DUIViewWndClassName", nullptr) != nullptr;
        if (!valid)
            return TRUE;
        lookup.found = window;
        return FALSE;
    }, reinterpret_cast<LPARAM>(&search));
    return search.found;
}

LRESULT EditorValue(HWND source, UINT message, WPARAM parameter = 0)
{
    DWORD_PTR value = 0;
    return SendMessageTimeoutW(source, message, parameter, 0, SMTO_ABORTIFHUNG, 3000, &value) ?
        static_cast<LRESULT>(value) : -256;
}

std::string SourceText(HWND source)
{
    const auto length = EditorValue(source, SCI_GETLENGTH);
    if (length <= 0 || length > 65536)
        return {};
    std::string text(static_cast<std::size_t>(length), '\0');
    for (std::size_t i = 0; i < text.size(); ++i) {
        const auto value = EditorValue(source, SCI_GETCHARAT, i);
        if (value < -128 || value > 255)
            return {};
        text[i] = static_cast<char>(static_cast<unsigned char>(value));
    }
    return text;
}

bool Run(DWORD process, UINT command, const std::filesystem::path& pdf)
{
    HWND frame = nullptr;
    if (!WaitFor([&] { return (frame = FindWindowOf(nullptr, process, L"FictionBookEditorFrame")) != nullptr; }))
        return false;
    PostMessageW(frame, WM_COMMAND, ID_VIEW_SOURCE, 0);
    HWND source = nullptr;
    if (!WaitFor([&] {
        source = FindWindowOf(frame, process, L"Scintilla");
        return source && EditorValue(source, SCI_GETLENGTH) > 0;
    }))
        return false;
    const auto original = SourceText(source);
    const auto body = original.find("<body");
    const auto paragraph = body == original.npos ? original.npos : original.find("<p>", body);
    if (paragraph == original.npos || EditorValue(source, SCI_GETMODIFY) != 0)
        return false;
    const auto pos = paragraph + 3;
    constexpr char marker[] = "UNSAVED PDF MARKER ";
    SendMessageW(source, SCI_GOTOPOS, pos, 0);
    for (const char ch : std::string_view(marker))
        SendMessageW(source, WM_CHAR, static_cast<WPARAM>(ch), 1);
    SendMessageW(source, SCI_SETSEL, pos, static_cast<LPARAM>(pos + sizeof(marker) - 1));
    auto expected = original;
    expected.insert(pos, marker);
    const auto unchanged = [&] {
        return IsWindowVisible(source) && EditorValue(source, SCI_GETMODIFY) == 1 &&
            EditorValue(source, SCI_CANUNDO) == 1 && EditorValue(source, SCI_CANREDO) == 0 &&
            EditorValue(source, SCI_GETSELECTIONSTART) == static_cast<LRESULT>(pos) &&
            EditorValue(source, SCI_GETSELECTIONEND) == static_cast<LRESULT>(pos + sizeof(marker) - 1) &&
            SourceText(source) == expected;
    };
    if (!unchanged())
        return false;
    std::puts("source-edit=PASS");
    std::fflush(stdout);

    for (const bool cancel : {true, false}) {
        PostMessageW(frame, WM_COMMAND, command, 0);
        HWND preview = nullptr;
        if (!WaitFor([&] {
            preview = FindExportDialog(frame, true);
            return preview && IsWindowEnabled(GetDlgItem(preview, IDOK));
        }))
            return false;
        std::puts(cancel ? "cancel-preview=opened" : "export-preview=opened");
        std::fflush(stdout);
        PostMessageW(preview, WM_COMMAND, cancel ? IDCANCEL : IDOK, 0);
        if (cancel) {
            if (!WaitFor([&] { return !IsWindow(preview) && IsWindowEnabled(frame); }) ||
                std::filesystem::exists(pdf) || !unchanged())
                return false;
            continue;
        }
        HWND save = nullptr;
        if (!WaitFor([&] {
            save = FindExportDialog(frame, false);
            return save && IsWindowEnabled(GetDlgItem(save, IDOK));
        }))
            return false;
        PostMessageW(save, WM_COMMAND, IDOK, 0);
        if (!WaitFor([&] {
            return !IsWindow(save) && IsWindowEnabled(frame) && std::filesystem::exists(pdf);
        }) || !unchanged())
            return false;
    }
    SendMessageW(source, SCI_UNDO, 0, 0);
    if (SourceText(source).size() >= expected.size() || EditorValue(source, SCI_CANREDO) != 1)
        return false;
    SendMessageW(source, SCI_REDO, 0, 0);
    return SourceText(source) == expected && EditorValue(source, SCI_GETMODIFY) == 1;
}

}

int wmain(int argc, wchar_t** argv)
{
    FILE* report = nullptr;
    if (argc != 5 || _wfreopen_s(&report, argv[4], L"wt", stdout))
        return 2;
    const auto process = static_cast<DWORD>(std::wcstoul(argv[1], nullptr, 10));
    const auto command = static_cast<UINT>(std::wcstoul(argv[2], nullptr, 10));
    const bool success = command >= ID_EXPORT_BASE && command <= ID_PLUGIN_EXPORT_LAST &&
        Run(process, command, argv[3]);
    std::puts(success ? "result=PASS" : "result=FAIL");
    return success ? 0 : 1;
}
