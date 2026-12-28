#define UNICODE
#define _UNICODE
#include <windows.h>
#include <commctrl.h>
#include <shlobj.h>
#include <atlbase.h>
#include <atlcomcli.h>
#include <mshtml.h>
#include <oleacc.h>

#include "../../src/export-pdf/PreviewResources.h"
#include "../../src/fbe/resource.h"
#include "../../third_party/scintilla/include/Scintilla.h"
#include "../../third_party/wtl/atlres.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <filesystem>
#include <fstream>
#include <iterator>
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

HWND FindWindowOf(HWND parent, DWORD process, const wchar_t* windowClass, bool visible = true)
{
    struct Search { DWORD process; const wchar_t* windowClass; bool visible; HWND found = nullptr; };
    Search search{process, windowClass, visible};
    const auto find = [](HWND window, LPARAM data) -> BOOL {
        auto& lookup = *reinterpret_cast<Search*>(data);
        DWORD pid = 0;
        GetWindowThreadProcessId(window, &pid);
        if (lookup.process != pid || (lookup.visible && !IsWindowVisible(window)) || !ClassIs(window, lookup.windowClass))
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

HWND WaitForExportDialog(HWND frame, bool preview)
{
    HWND dialog = nullptr;
    const auto ready = WaitFor([&] {
        dialog = FindExportDialog(frame, preview);
        return dialog && IsWindowEnabled(GetDlgItem(dialog, IDOK));
    });
    return ready ? dialog : nullptr;
}

bool ClosePrintResult(HWND frame, const std::filesystem::path& pdf)
{
    HWND result = nullptr;
    if (!WaitFor([&] {
        EnumThreadWindows(GetWindowThreadProcessId(frame, nullptr), [](HWND window, LPARAM data) -> BOOL {
            if (!IsWindowVisible(window) || !GetDlgItem(window, IDC_PDF_RESULT_PATH))
                return TRUE;
            *reinterpret_cast<HWND*>(data) = window;
            return FALSE;
        }, reinterpret_cast<LPARAM>(&result));
        return result != nullptr;
    }) || GetWindow(result, GW_OWNER) != frame || !std::filesystem::is_regular_file(pdf))
        return false;
    const auto pathField = GetDlgItem(result, IDC_PDF_RESULT_PATH);
    std::wstring path(pdf.native().size() + 1, L'\0');
    const auto length = SendMessageW(pathField, WM_GETTEXT, path.size(), reinterpret_cast<LPARAM>(path.data()));
    if (length <= 0 || !IsWindowEnabled(GetDlgItem(result, IDC_PDF_RESULT_OPEN_PDF)) ||
        !IsWindowEnabled(GetDlgItem(result, IDC_PDF_RESULT_OPEN_FOLDER)) ||
        LOWORD(SendMessageW(result, DM_GETDEFID, 0, 0)) != IDCANCEL)
        return false;
    path.resize(static_cast<std::size_t>(length));
    if (CompareStringOrdinal(path.c_str(), -1, pdf.c_str(), -1, TRUE) != CSTR_EQUAL)
        return false;
    PostMessageW(result, WM_COMMAND, IDCANCEL, 0);
    std::puts("pdf-result-dialog=closed");
    return true;
}

struct ReplacePrompt {
    HWND window = nullptr;
    HWND yes = nullptr;
    HWND no = nullptr;
};

ReplacePrompt FindReplacePrompt(HWND save)
{
    struct Search { HWND save; ReplacePrompt prompt; } search{save, {}};
    EnumThreadWindows(GetWindowThreadProcessId(save, nullptr), [](HWND window, LPARAM data) -> BOOL {
        auto& lookup = *reinterpret_cast<Search*>(data);
        if (GetWindow(window, GW_OWNER) != lookup.save || !IsWindowVisible(window) || !ClassIs(window, L"#32770"))
            return TRUE;
        struct Buttons { HWND yes = nullptr; HWND no = nullptr; } buttons;
        EnumChildWindows(window, [](HWND child, LPARAM data) -> BOOL {
            if (!IsWindowVisible(child) || !ClassIs(child, L"Button"))
                return TRUE;
            auto& result = *reinterpret_cast<Buttons*>(data);
            wchar_t caption[64]{};
            DWORD_PTR length = 0;
            SendMessageTimeoutW(child, WM_GETTEXT, _countof(caption), reinterpret_cast<LPARAM>(caption),
                SMTO_ABORTIFHUNG, 1000, &length);
            std::wstring name(caption);
            name.erase(std::remove(name.begin(), name.end(), L'&'), name.end());
            const auto id = GetDlgCtrlID(child);
            // Windows 11 can expose the native prompt through proxy buttons with ID 0.
            if (id == IDYES || CompareStringOrdinal(name.c_str(), -1, L"Yes", -1, TRUE) == CSTR_EQUAL || name == L"Да")
                result.yes = child;
            if (id == IDNO || CompareStringOrdinal(name.c_str(), -1, L"No", -1, TRUE) == CSTR_EQUAL || name == L"Нет")
                result.no = child;
            return TRUE;
        }, reinterpret_cast<LPARAM>(&buttons));
        if (!buttons.yes || !buttons.no)
            return TRUE;
        lookup.prompt = {window, buttons.yes, buttons.no};
        return FALSE;
    }, reinterpret_cast<LPARAM>(&search));
    return search.prompt;
}

std::string FileBytes(const std::filesystem::path& path)
{
    std::ifstream input(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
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

bool RunSource(DWORD process, UINT command, const std::filesystem::path& pdf)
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
    auto expected = original;
    auto selectionEnd = pos;
    const auto insert = [&](std::string_view text) {
        SendMessageW(source, SCI_GOTOPOS, pos, 0);
        SendMessageW(source, SCI_BEGINUNDOACTION, 0, 0);
        for (const char ch : text)
            SendMessageW(source, WM_CHAR, static_cast<WPARAM>(ch), 1);
        SendMessageW(source, SCI_ENDUNDOACTION, 0, 0);
        expected.insert(pos, text);
        selectionEnd = pos + text.size();
        SendMessageW(source, SCI_SETSEL, pos, static_cast<LPARAM>(selectionEnd));
    };
    insert("UNSAVED PDF MARKER ");
    const auto firstEdit = expected;
    const auto unchanged = [&] {
        return IsWindowVisible(source) && EditorValue(source, SCI_GETMODIFY) == 1 &&
            EditorValue(source, SCI_CANUNDO) == 1 && EditorValue(source, SCI_CANREDO) == 0 &&
            EditorValue(source, SCI_GETSELECTIONSTART) == static_cast<LRESULT>(pos) &&
            EditorValue(source, SCI_GETSELECTIONEND) == static_cast<LRESULT>(selectionEnd) &&
            SourceText(source) == expected;
    };
    if (!unchanged())
        return false;
    std::puts("source-edit=PASS");
    std::fflush(stdout);

    enum class ExportAction { CancelPreview, SaveNew, DeclineReplace, ConfirmReplace };
    std::string originalPdf;
    for (const auto action : {ExportAction::CancelPreview, ExportAction::SaveNew,
                             ExportAction::DeclineReplace, ExportAction::ConfirmReplace}) {
        const bool confirm = action == ExportAction::ConfirmReplace;
        if (confirm) {
            insert("PDF REPLACEMENT MARKER ");
            if (!unchanged())
                return false;
        }
        PostMessageW(frame, WM_COMMAND, command, 0);
        const auto preview = WaitForExportDialog(frame, true);
        if (!preview)
            return false;
        const bool cancel = action == ExportAction::CancelPreview;
        std::puts(cancel ? "cancel-preview=opened" : "export-preview=opened");
        std::fflush(stdout);
        PostMessageW(preview, WM_COMMAND, cancel ? IDCANCEL : IDOK, 0);
        if (cancel) {
            if (!WaitFor([&] { return !IsWindow(preview) && IsWindowEnabled(frame); }) ||
                std::filesystem::exists(pdf) || !unchanged())
                return false;
            continue;
        }
        const auto save = WaitForExportDialog(frame, false);
        if (!save)
            return false;
        PostMessageW(save, WM_COMMAND, IDOK, 0);
        if (confirm || action == ExportAction::DeclineReplace) {
            ReplacePrompt prompt;
            if (!WaitFor([&] { return (prompt = FindReplacePrompt(save)).window != nullptr; }))
                return false;
            std::puts("replace-prompt=opened");
            std::fflush(stdout);
            if (FileBytes(pdf) != originalPdf)
                return false;
            PostMessageW(confirm ? prompt.yes : prompt.no, BM_CLICK, 0, 0);
            if (!confirm) {
                if (!WaitFor([&] { return !IsWindow(prompt.window) && IsWindowEnabled(save); }) ||
                    FileBytes(pdf) != originalPdf)
                    return false;
                PostMessageW(save, WM_COMMAND, IDCANCEL, 0);
            }
        }
        if ((action == ExportAction::SaveNew || confirm) && !ClosePrintResult(frame, pdf))
            return false;
        if (!WaitFor([&] {
            return !IsWindow(save) && IsWindowEnabled(frame) && std::filesystem::exists(pdf);
        }) || !unchanged())
            return false;
        if (action == ExportAction::SaveNew) {
            originalPdf = FileBytes(pdf);
            if (originalPdf.rfind("%PDF-", 0) != 0)
                return false;
        } else if (confirm) {
            if (!WaitFor([&] {
                const auto replacement = FileBytes(pdf);
                return replacement.rfind("%PDF-", 0) == 0 && replacement != originalPdf;
            }))
                return false;
            std::puts("confirm-replace=PASS");
            std::fflush(stdout);
        } else {
            if (FileBytes(pdf) != originalPdf)
                return false;
            std::puts("decline-replace=PASS");
            std::fflush(stdout);
        }
    }
    SendMessageW(source, SCI_UNDO, 0, 0);
    if (SourceText(source) != firstEdit || EditorValue(source, SCI_CANREDO) != 1)
        return false;
    SendMessageW(source, SCI_REDO, 0, 0);
    return SourceText(source) == expected && EditorValue(source, SCI_GETMODIFY) == 1;
}

std::wstring ElementText(IHTMLElement& element)
{
    CComBSTR text;
    if (FAILED(element.get_innerText(&text)) || !text)
        return {};
    return {text, text.Length()};
}

bool FrameModified(HWND frame)
{
    wchar_t title[512]{};
    GetWindowTextW(frame, title, _countof(title));
    return std::wstring_view(title).find(L" + FB Editor Next") != std::wstring_view::npos;
}

bool RunVisual(DWORD process, UINT command, const std::filesystem::path& pdf)
{
    HWND frame = nullptr;
    if (!WaitFor([&] { return (frame = FindWindowOf(nullptr, process, L"FictionBookEditorFrame")) != nullptr; }, 30000)) {
        std::puts("visual-editor-window=unavailable");
        return false;
    }
    PostMessageW(frame, WM_COMMAND, ID_VIEW_BODY, 0);
    HWND editor = nullptr;
    CComPtr<IHTMLDocument2> document;
    CComPtr<IHTMLElement> content;
    const auto htmlObject = RegisterWindowMessageW(L"WM_HTML_GETOBJECT");
    if (!WaitFor([&] {
        editor = FindWindowOf(frame, process, L"Internet Explorer_Server");
        DWORD_PTR reply = 0;
        if (!editor || !SendMessageTimeoutW(editor, htmlObject, 0, 0, SMTO_ABORTIFHUNG, 1000, &reply))
            return false;
        document.Release();
        content.Release();
        if (FAILED(ObjectFromLresult(static_cast<LRESULT>(reply), __uuidof(IHTMLDocument2), 0,
            reinterpret_cast<void**>(&document))) || !document)
            return false;
        const CComQIPtr<IHTMLDocument3> lookup(document);
        return lookup && SUCCEEDED(lookup->getElementById(CComBSTR(L"fbw_body"), &content)) && content;
    })) {
        std::puts("visual-document=unavailable");
        return false;
    }
    const CComQIPtr<IHTMLElement2> content2(content);
    CComPtr<IHTMLElementCollection> paragraphs;
    long count = 0;
    if (!content2 || FAILED(content2->getElementsByTagName(CComBSTR(L"P"), &paragraphs)) ||
        !paragraphs || FAILED(paragraphs->get_length(&count)) || count < 2) {
        std::printf("visual-paragraph-count=%ld\n", count);
        return false;
    }
    CComPtr<IDispatch> node;
    if (FAILED(paragraphs->item(CComVariant(count - 1), CComVariant(), &node)))
        return false;
    const CComQIPtr<IHTMLElement> paragraph(node);
    CComPtr<IHTMLElement> body;
    if (!paragraph || FAILED(document->get_body(&body)))
        return false;
    const CComQIPtr<IHTMLBodyElement> htmlBody(body);
    CComPtr<IHTMLTxtRange> range;
    const auto original = ElementText(*content);
    if (original.empty() || FrameModified(frame) || !htmlBody || FAILED(htmlBody->createTextRange(&range)) ||
        !range) {
        std::puts("visual-paragraph-range=unavailable");
        return false;
    }
    if (FAILED(content2->focus()) || FAILED(range->moveToElementText(paragraph)) ||
        FAILED(range->collapse(VARIANT_TRUE)) || FAILED(range->select())) {
        std::puts("visual-caret=unavailable");
        return false;
    }

    constexpr std::wstring_view marker = L"VISUAL PDF MARKER ";
    for (const wchar_t ch : marker)
        SendMessageW(editor, WM_CHAR, static_cast<WPARAM>(ch), 1);
    std::wstring edited;
    if (!WaitFor([&] {
        edited = ElementText(*content);
        auto position = edited.find(marker);
        if (position == edited.npos)
            return false;
        auto remaining = edited;
        remaining.erase(position, marker.size());
        return remaining == original && FrameModified(frame);
    })) {
        std::printf("visual-typing-chars=%zu original=%zu modified=%d marker=%d\n",
            edited.size(), original.size(), FrameModified(frame), edited.find(marker) != edited.npos);
        return false;
    }
    std::puts("visual-edit=PASS");
    std::fflush(stdout);

    const CComBSTR selectionText(L"VISUAL PDF MARKER");
    VARIANT_BOOL found = VARIANT_FALSE;
    if (FAILED(range->moveToElementText(content)) || FAILED(range->findText(selectionText, 16384, 0, &found)) ||
        found != VARIANT_TRUE || FAILED(range->select()))
        return false;
    const auto selectionUnchanged = [&] {
        CComPtr<IHTMLSelectionObject> selection;
        CComPtr<IDispatch> dispatch;
        if (FAILED(document->get_selection(&selection)) || !selection || FAILED(selection->createRange(&dispatch)))
            return false;
        const CComQIPtr<IHTMLTxtRange> current(dispatch);
        VARIANT_BOOL matches = VARIANT_FALSE;
        return current && SUCCEEDED(range->isEqual(current, &matches)) && matches == VARIANT_TRUE;
    };
    if (!selectionUnchanged())
        return false;
    PostMessageW(frame, WM_COMMAND, command, 0);
    const auto preview = WaitForExportDialog(frame, true);
    if (!preview)
        return false;
    PostMessageW(preview, WM_COMMAND, IDOK, 0);
    const auto save = WaitForExportDialog(frame, false);
    if (!save)
        return false;
    PostMessageW(save, WM_COMMAND, IDOK, 0);
    if (!ClosePrintResult(frame, pdf) ||
        !WaitFor([&] { return !IsWindow(save) && IsWindowEnabled(frame) && std::filesystem::exists(pdf); }) ||
        ElementText(*content) != edited || !FrameModified(frame) || !IsWindowVisible(editor))
        return false;
    if (!selectionUnchanged()) {
        std::puts("visual-selection=FAIL");
        return false;
    }
    std::puts("visual-selection=PASS");
    PostMessageW(frame, WM_COMMAND, ID_EDIT_UNDO, 0);
    if (!WaitFor([&] { return ElementText(*content) == original; })) {
        std::puts("visual-undo=FAIL");
        return false;
    }
    PostMessageW(frame, WM_COMMAND, ID_EDIT_REDO, 0);
    const auto redone = WaitFor([&] { return ElementText(*content) == edited && FrameModified(frame); });
    std::puts(redone ? "visual-undo-redo=PASS" : "visual-redo=FAIL");
    return redone;
}

bool DropBatchDocuments(HWND dialog, int count, wchar_t** paths)
{
    std::size_t characters = 1;
    for (int i = 0; i < count; ++i)
        characters += std::wcslen(paths[i]) + 1;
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
        const auto entries = std::wcslen(paths[i]) + 1;
        std::memcpy(out, paths[i], entries * sizeof(wchar_t));
        out += entries;
    }
    GlobalUnlock(memory);
    if (PostMessageW(dialog, WM_DROPFILES, reinterpret_cast<WPARAM>(memory), 0))
        return true;
    GlobalFree(memory);
    return false;
}

bool RunBatch(DWORD process, int count, wchar_t** paths)
{
    const auto frame = FindWindowOf(nullptr, process, L"FictionBookEditorFrame", false);
    if (!frame)
        return false;
    struct CloseFrame { HWND frame; ~CloseFrame() { PostMessageW(frame, WM_CLOSE, 0, 0); } } closeFrame{frame};
    PostMessageW(frame, WM_COMMAND, ID_FILE_BATCH_EXPORT, 0);
    const auto thread = GetWindowThreadProcessId(frame, nullptr);
    struct Search { HWND frame; HWND dialog = nullptr; } search{frame};
    if (!WaitFor([&] {
        EnumThreadWindows(thread, [](HWND window, LPARAM data) -> BOOL {
            auto& target = *reinterpret_cast<Search*>(data);
            if (GetWindow(window, GW_OWNER) != target.frame || !IsWindowVisible(window) ||
                !GetDlgItem(window, IDC_CONVERT_BOOKS))
                return TRUE;
            target.dialog = window;
            return FALSE;
        }, reinterpret_cast<LPARAM>(&search));
        return search.dialog != nullptr;
    })) {
        std::puts("batch-dialog=missing");
        return false;
    }
    struct CloseDialog { HWND hwnd; ~CloseDialog() { PostMessageW(hwnd, WM_COMMAND, IDCANCEL, 0); } } closeDialog{search.dialog};
    const auto books = GetDlgItem(search.dialog, IDC_CONVERT_BOOKS);
    const auto start = GetDlgItem(search.dialog, IDC_CONVERT_START);
    if (!DropBatchDocuments(search.dialog, count, paths) ||
        !WaitFor([&] { return SendMessageW(books, LVM_GETITEMCOUNT, 0, 0) == count && IsWindowEnabled(start); })) {
        std::puts("batch-inputs=missing");
        return false;
    }
    wchar_t before[256]{}, after[256]{};
    GetWindowTextW(frame, before, _countof(before));
    PostMessageW(search.dialog, WM_COMMAND, IDC_CONVERT_START, 0);
    if (!WaitFor([&] { return IsWindowEnabled(GetDlgItem(search.dialog, IDC_CONVERT_SAVE)); }, 25000)) {
        std::puts("batch-finish=missing");
        return false;
    }
    GetWindowTextW(frame, after, _countof(after));
    const auto rows = SendMessageW(books, LVM_GETITEMCOUNT, 0, 0);
    std::printf("batch-rows=%lld\n", static_cast<long long>(rows));
    return rows == count && before[0] && std::wcscmp(before, after) == 0;
}

}

int wmain(int argc, wchar_t** argv)
{
    FILE* report = nullptr;
    if (argc >= 5 && std::wcscmp(argv[1], L"--batch") == 0) {
        if (_wfreopen_s(&report, argv[3], L"wt", stdout))
            return 2;
        const auto process = static_cast<DWORD>(std::wcstoul(argv[2], nullptr, 10));
        const bool passed = RunBatch(process, argc - 4, argv + 4);
        std::puts(passed ? "result=PASS" : "result=FAIL");
        return passed ? 0 : 1;
    }
    if (argc != 6 || _wfreopen_s(&report, argv[4], L"wt", stdout))
        return 2;
    const auto process = static_cast<DWORD>(std::wcstoul(argv[1], nullptr, 10));
    const auto command = static_cast<UINT>(std::wcstoul(argv[2], nullptr, 10));
    bool success = false;
    if (command >= ID_EXPORT_BASE && command <= ID_PLUGIN_EXPORT_LAST) {
        if (std::wcscmp(argv[5], L"Source") == 0) {
            success = RunSource(process, command, argv[3]);
        } else if (std::wcscmp(argv[5], L"Visual") == 0 && SUCCEEDED(OleInitialize(nullptr))) {
            success = RunVisual(process, command, argv[3]);
            OleUninitialize();
        }
    }
    std::puts(success ? "result=PASS" : "result=FAIL");
    return success ? 0 : 1;
}
