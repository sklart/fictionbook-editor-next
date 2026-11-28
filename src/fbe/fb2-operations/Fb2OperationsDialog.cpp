#include "stdafx.h"
#include "Fb2OperationsDialog.h"
#include "Fb2Operations.h"
#include "Fb2OperationOutput.h"
#include "BackupFileCommit.h"
#include "RuntimeLocalization.h"
#include "ThemeManager.h"
#include "UiMetrics.h"
#include "../../common/ExportFileTransaction.h"
#include "../../common/ModernFileDialog.h"
#include "../../common/RuntimeLocalizationCommon.h"

#include <algorithm>
#include <atomic>
#include <climits>
#include <map>
#include <thread>

namespace Fb2Operations
{
namespace
{
enum Control : int
{
    AddFiles = 101, AddCurrent, Books, Remove, Up, Down, UseMetadata, Details,
    Sections, Template, ResultTitle, Destination, Browse, Preview, Status,
    Progress, AnalyzeButton, RunButton, ReportButton, OpenButton,
    ProfileName, LoadProfile, SaveProfile
};

enum class Phase : unsigned { Analyze, CheckTargets, Build, Write };
constexpr UINT_PTR kPoll = 1;
constexpr size_t kMaxProfiles = 64;
constexpr size_t kMaxPattern = 200;
constexpr wchar_t kDefaultPattern[] = L"{n} - {title}";

std::wstring Tr(LPCWSTR suffix, LPCWSTR english)
{
    const std::wstring key = std::wstring(L"fbe.fb2_operations.") + suffix;
    return FbeLoadRuntimeStringByKey(key.c_str(), english).GetString();
}

std::wstring Leaf(const std::wstring& path)
{
    const size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? path : path.substr(slash + 1);
}

std::wstring Parent(const std::wstring& path)
{
    const size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? std::wstring() : path.substr(0, slash + 1);
}

std::wstring Join(const std::wstring& directory, const std::wstring& name)
{
    if (directory.empty() || directory.back() == L'\\' || directory.back() == L'/')
        return directory + name;
    return directory + L'\\' + name;
}

bool WindowsEqual(const std::wstring& left, const std::wstring& right)
{
    return ::CompareStringOrdinal(left.c_str(), -1, right.c_str(), -1, TRUE) == CSTR_EQUAL;
}

struct FileNameLess
{
    bool operator()(const std::wstring& left, const std::wstring& right) const
    {
        return ::CompareStringOrdinal(left.c_str(), -1, right.c_str(), -1, TRUE) == CSTR_LESS_THAN;
    }
};

using OutputNames = std::map<std::wstring, size_t, FileNameLess>;

HRESULT DeferOverwritePrompt(IFileDialogCustomize* customize)
{
    CComQIPtr<IFileDialog> dialog(customize);
    if (!dialog) return E_NOINTERFACE;
    FILEOPENDIALOGOPTIONS options = {};
    const HRESULT hr = dialog->GetOptions(&options);
    return FAILED(hr) ? hr : dialog->SetOptions(options & ~FOS_OVERWRITEPROMPT);
}

bool IsReserved(const std::wstring& name)
{
    std::wstring stem = name.substr(0, name.find(L'.'));
    while (!stem.empty() && stem.back() == L' ') stem.pop_back();
    for (LPCWSTR reserved : {L"CON", L"PRN", L"AUX", L"NUL", L"CONIN$", L"CONOUT$"})
        if (WindowsEqual(stem, reserved)) return true;
    if (stem.size() != 4 || !(WindowsEqual(stem.substr(0, 3), L"COM") || WindowsEqual(stem.substr(0, 3), L"LPT")))
        return false;
    return (stem[3] >= L'1' && stem[3] <= L'9') || stem[3] == L'\u00B9' || stem[3] == L'\u00B2' || stem[3] == L'\u00B3';
}

std::wstring FileStem(const std::wstring& value)
{
    std::wstring result;
    const std::wstring invalid = L"<>:\"/\\|?*";
    for (wchar_t ch : value)
    {
        if (result.size() == 140) break;
        result += ch < 32 || invalid.find(ch) != std::wstring::npos ? L'_' : ch;
    }
    // Truncation can land between the two UTF-16 code units of a character.
    if (!result.empty() && result.back() >= 0xD800 && result.back() <= 0xDBFF) result.pop_back();
    while (!result.empty() && (result.back() == L'.' || result.back() == L' ')) result.pop_back();
    const size_t start = result.find_first_not_of(L' ');
    if (start != std::wstring::npos && start > 0) result.erase(0, start);
    if (result.empty()) result = L"FB2";
    if (IsReserved(result)) result.insert(result.begin(), L'_');
    return result;
}

std::wstring ExpandName(std::wstring pattern, size_t index, const std::wstring& title)
{
    if (pattern.size() >= 4 && WindowsEqual(pattern.substr(pattern.size() - 4), L".fb2"))
        pattern.resize(pattern.size() - 4);
    std::wstring name;
    for (size_t position = 0; position < pattern.size();)
    {
        if (pattern.compare(position, 3, L"{n}") == 0)
        {
            name += std::to_wstring(index + 1);
            position += 3;
        }
        else if (pattern.compare(position, 7, L"{title}") == 0)
        {
            name += title;
            position += 7;
        }
        else
            name += pattern[position++];
    }
    return FileStem(name);
}

std::wstring UniqueFileName(const std::wstring& stem, OutputNames& names)
{
    std::wstring name = stem + L".fb2";
    const auto first = names.emplace(name, 2);
    if (first.second) return name;
    auto& suffix = first.first->second;
    do
    {
        name = stem + L" (" + std::to_wstring(suffix++) + L").fb2";
    } while (!names.emplace(name, 2).second);
    return name;
}

std::wstring AbsolutePath(const std::wstring& path)
{
    wchar_t absolute[MAX_PATH] = {};
    const DWORD length = ::GetFullPathNameW(path.c_str(), _countof(absolute), absolute, nullptr);
    if (!length || length >= _countof(absolute))
        throw Error{Tr(L"destination_path", L"The destination path is invalid or too long.")};
    return std::wstring(absolute, length);
}

std::wstring ComError(const _com_error& error)
{
    const wchar_t* message = error.ErrorMessage();
    return message ? message : L"COM error";
}

void WriteText(const std::wstring& path, const std::wstring& text, bool overwrite)
{
    if (text.size() > INT_MAX) throw Error{Tr(L"cannot_save_text", L"Could not save the text file.")};
    const int length = ::WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(),
        static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    if (length <= 0) throw Error{Tr(L"cannot_save_text", L"Could not save the text file.")};
    std::string bytes(static_cast<size_t>(length), '\0');
    if (!::WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(),
        static_cast<int>(text.size()), bytes.data(), length, nullptr, nullptr))
        throw Error{Tr(L"cannot_save_text", L"Could not save the text file.")};
    FbeExport::FileTransaction transaction;
    std::wstring temporary;
    HRESULT hr = transaction.Stage(path, temporary);
    if (FAILED(hr)) throw _com_error(hr);
    {
        const HANDLE opened = ::CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, TRUNCATE_EXISTING,
            FILE_ATTRIBUTE_NORMAL, nullptr);
        if (opened == INVALID_HANDLE_VALUE) throw _com_error(HRESULT_FROM_WIN32(::GetLastError()));
        CHandle file(opened);
        DWORD written = 0;
        if (!::WriteFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr)
            || written != bytes.size())
            throw Error{Tr(L"cannot_save_text", L"Could not save the text file.")};
    }
    if (overwrite)
    {
        hr = transaction.Commit();
        if (FAILED(hr)) throw _com_error(hr);
    }
    else
        FbeBackupFileCommit::CommitSavedFile(CString(temporary.c_str()), CString(path.c_str()), false,
            ::ReplaceFileW, nullptr, false);
}

struct Profile
{
    std::wstring name, pattern, folder;
    bool split = false;
    bool keepLinks = true;
};

bool Take(const std::wstring& json, size_t& start, wchar_t token)
{
    FbeRuntimeLocalization::JsonSkipWhitespace(json, start);
    if (start == json.size() || json[start] != token) return false;
    ++start;
    return true;
}

bool ProfileString(const std::wstring& json, size_t& start, LPCWSTR field, std::wstring& result, size_t limit)
{
    std::wstring name;
    return FbeRuntimeLocalization::JsonParseString(json, start, name) && name == field
        && Take(json, start, L':') && FbeRuntimeLocalization::JsonParseString(json, start, result)
        && result.find(L'\0') == std::wstring::npos && result.size() <= limit;
}

std::wstring Quote(const std::wstring& value)
{
    std::wstring result = L"\"";
    for (wchar_t ch : value)
    {
        if (ch == L'"' || ch == L'\\') result += L'\\';
        if (ch >= 32) result += ch;
        else
        {
            wchar_t escaped[7] = {};
            swprintf_s(escaped, L"\\u%04x", static_cast<unsigned>(ch));
            result += escaped;
        }
    }
    return result + L'"';
}

bool ParseProfiles(const std::wstring& revision, std::vector<Profile>& profiles)
{
    profiles.clear();
    if (revision.size() > 256 * 1024) return false;
    size_t cursor = 0;
    std::wstring field;
    if (!Take(revision, cursor, L'{') ||
        !FbeRuntimeLocalization::JsonParseString(revision, cursor, field) || field != L"schemaVersion" ||
        !Take(revision, cursor, L':') || !Take(revision, cursor, L'1') || !Take(revision, cursor, L',') ||
        !FbeRuntimeLocalization::JsonParseString(revision, cursor, field) || field != L"profiles" ||
        !Take(revision, cursor, L':') || !Take(revision, cursor, L'['))
        return false;
    if (!Take(revision, cursor, L']'))
    {
        do
        {
            Profile profile;
            std::wstring mode, links;
            if (profiles.size() == kMaxProfiles || !Take(revision, cursor, L'{') ||
                !ProfileString(revision, cursor, L"name", profile.name, 80) || profile.name.empty() ||
                !Take(revision, cursor, L',') || !ProfileString(revision, cursor, L"mode", mode, 5) ||
                !Take(revision, cursor, L',') || !ProfileString(revision, cursor, L"folder", profile.folder, MAX_PATH) ||
                !Take(revision, cursor, L',') || !ProfileString(revision, cursor, L"pattern", profile.pattern, kMaxPattern) ||
                !Take(revision, cursor, L',') || !ProfileString(revision, cursor, L"links", links, 8) ||
                !Take(revision, cursor, L'}') || (mode != L"merge" && mode != L"split") ||
                (links != L"strict" && links != L"relative"))
                return false;
            profile.split = mode == L"split";
            profile.keepLinks = links == L"strict";
            for (const auto& existing : profiles)
                if (existing.split == profile.split && WindowsEqual(existing.name, profile.name)) return false;
            profiles.push_back(std::move(profile));
        } while (Take(revision, cursor, L','));
        if (!Take(revision, cursor, L']')) return false;
    }
    if (!Take(revision, cursor, L'}')) return false;
    FbeRuntimeLocalization::JsonSkipWhitespace(revision, cursor);
    return cursor == revision.size();
}

bool ReadProfiles(const std::wstring& path, std::vector<Profile>& profiles, std::wstring& revision)
{
    profiles.clear();
    revision.clear();
    if (::GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES)
    {
        const DWORD error = ::GetLastError();
        return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND;
    }
    return FbeRuntimeLocalization::ReadUtf8TextFile(path.c_str(), revision) && ParseProfiles(revision, profiles);
}

std::wstring SerializeProfiles(const std::vector<Profile>& profiles)
{
    std::wstring document = L"{\"schemaVersion\":1,\"profiles\":[";
    bool first = true;
    for (const auto& profile : profiles)
    {
        if (!first) document += L',';
        first = false;
        document += L"\n{\"name\":" + Quote(profile.name) + L",\"mode\":" +
            Quote(profile.split ? L"split" : L"merge") + L",\"folder\":" +
            Quote(profile.folder) + L",\"pattern\":" + Quote(profile.pattern) +
            L",\"links\":" + Quote(profile.keepLinks ? L"strict" : L"relative") + L'}';
    }
    return document + L"\n]}\n";
}

struct Output
{
    size_t section = 0;
    std::wstring path;
    bool overwrite = false;
};

struct SourceRevision
{
    BY_HANDLE_FILE_INFORMATION file = {};

    bool operator==(const SourceRevision& other) const
    {
        return file.dwVolumeSerialNumber == other.file.dwVolumeSerialNumber
            && file.nFileIndexHigh == other.file.nFileIndexHigh
            && file.nFileIndexLow == other.file.nFileIndexLow
            && file.nFileSizeHigh == other.file.nFileSizeHigh
            && file.nFileSizeLow == other.file.nFileSizeLow
            && ::CompareFileTime(&file.ftLastWriteTime, &other.file.ftLastWriteTime) == 0;
    }
};

struct SourceGuard
{
    CHandle handle;
    SourceRevision revision;

    explicit SourceGuard(const Source& source)
    {
        if (!source.xml.empty()) return;
        const HANDLE opened = ::CreateFileW(source.path.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ,
            nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (opened == INVALID_HANDLE_VALUE)
            throw _com_error(HRESULT_FROM_WIN32(::GetLastError()));
        handle.Attach(opened);
        if (!::GetFileInformationByHandle(handle, &revision.file))
            throw _com_error(HRESULT_FROM_WIN32(::GetLastError()));
    }
};

struct Summary
{
    std::vector<std::wstring> files, warnings;
    std::vector<std::pair<std::wstring, std::wstring>> idChanges;
    std::wstring error;
    size_t sections = 0, notes = 0, images = 0, renamed = 0, auxiliaryBodies = 0, plannedFiles = 0;

    void Saved(Result& result, std::wstring path)
    {
        files.push_back(std::move(path));
        sections += result.sectionCount;
        notes += result.noteCount;
        images += result.imageCount;
        renamed += result.renamedIds;
        auxiliaryBodies += result.auxiliaryBodyCount;
        if (!result.idChanges.empty()) idChanges = std::move(result.idChanges);
    }
};

class Dialog
{
    HWND window = nullptr;
    HFONT font = nullptr;
    bool split;
    Source current;
    std::wstring schema, settings;
    std::vector<Source> sources;
    std::vector<BookInfo> books;
    std::vector<SourceRevision> revisions;
    std::vector<Profile> profiles;
    size_t metadata = 0;
    std::wstring profileRevision, mergeFolder, opened, report;
    bool profilesValid = true, ready = false, initializing = false;
    std::vector<std::wstring> published;

    enum class Job { None, Analysis, PrepareExport, Export };
    Job job = Job::None;
    std::thread worker;
    std::atomic<bool> cancelled = false, done = false;
    std::atomic<size_t> step = 0;
    std::atomic<Phase> phase = Phase::Analyze;
    std::vector<std::wstring> progressNames;
    std::vector<BookInfo> analyzed;
    std::vector<SourceRevision> analyzedRevisions;
    std::vector<Output> targets;
    Summary summary;
    std::vector<HWND> widgets;
    std::vector<RECT> controlRects;
    UINT dpi = 0;

    void CreateControl(LPCWSTR type, const std::wstring& title, DWORD style,
        int id, int x, int y, int width, int height, DWORD extended = 0)
    {
        RECT rect = {x, y, x + width, y + height};
        ::MapDialogRect(window, &rect);
        HWND control = ::CreateWindowExW(extended, type, title.c_str(), style | WS_CHILD | WS_VISIBLE,
            rect.left, rect.top, rect.right - rect.left, rect.bottom - rect.top, window,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), _Module.GetResourceInstance(), nullptr);
        if (!control) throw _com_error(HRESULT_FROM_WIN32(::GetLastError()));
        widgets.push_back(control);
        controlRects.push_back(rect);
        if (font) ::SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
    }

    void Label(LPCWSTR suffix, LPCWSTR text, int x, int y, int width, int id = 0)
    {
        CreateControl(L"STATIC", Tr(suffix, text), SS_LEFT | SS_NOPREFIX, id, x, y, width, 11);
    }

    void Button(LPCWSTR suffix, LPCWSTR text, int id, int x, int y, int width)
    {
        CreateControl(L"BUTTON", Tr(suffix, text), WS_TABSTOP | BS_PUSHBUTTON, id, x, y, width, 15);
    }

    HWND ControlWindow(int id) const { return ::GetDlgItem(window, id); }

    std::wstring Text(int id) const
    {
        const HWND control = ControlWindow(id);
        const int length = ::GetWindowTextLengthW(control);
        std::wstring value(static_cast<size_t>(length) + 1, L'\0');
        const int copied = ::GetWindowTextW(control, value.data(), length + 1);
        value.resize(static_cast<size_t>(copied));
        return value;
    }

    void Text(int id, const std::wstring& text) const { ::SetDlgItemTextW(window, id, text.c_str()); }
    void Enable(int id, bool enabled) const { ::EnableWindow(ControlWindow(id), enabled); }
    void Notify(const std::wstring& message, UINT style = MB_OK | MB_ICONWARNING) const
    {
        ThemeManager::MessageBox(window, message.c_str(), Tr(L"caption", L"FB2 operations").c_str(), style);
    }

    void Initialize();
    void LayoutForDpi(WPARAM wParam, LPARAM lParam);
    void PopulateBooks(int selection);
    void PopulateSections();
    void UpdateDetails();
    void UpdatePreview();
    void UpdateButtons();
    void ResetAnalysis(int selection);
    void AddSources(bool fromCurrent);
    void MoveBook(int delta);
    void ChooseDestination();
    void StartAnalysis();
    void StartExport();
    void ConfirmExport();
    void StartJob(Job type, std::function<void(const Cancel&)> task);
    void Poll();
    void CancelOrClose();
    void SaveReport();
    void OpenResult();
    void RefillProfiles(const std::wstring& currentName = {});
    void LoadNamedProfile();
    void SaveNamedProfile();
    void OnCommand(WPARAM wParam);
    std::vector<Output> Plan() const;

    int SelectedBook() const
    {
        return static_cast<int>(::SendDlgItemMessageW(window, Books, LB_GETCURSEL, 0, 0));
    }

    std::wstring SourceName(const Source& source) const
    {
        return source.xml.empty() ? Leaf(source.path) : Tr(L"current", L"Current book (snapshot)");
    }

    std::wstring MakeReport() const;

public:
    Dialog(bool splitMode, Source snapshot, const std::wstring& schemaPath, const std::wstring& settingsDir)
        : split(splitMode), current(std::move(snapshot)), schema(schemaPath), settings(settingsDir) {}

    ~Dialog()
    {
        cancelled = true;
        if (worker.joinable()) worker.join();
        if (font) ::DeleteObject(font);
    }

    static INT_PTR CALLBACK Proc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
    {
        Dialog* self = reinterpret_cast<Dialog*>(::GetWindowLongPtrW(hwnd, DWLP_USER));
        if (message == WM_INITDIALOG)
        {
            self = reinterpret_cast<Dialog*>(lParam);
            self->window = hwnd;
            ::SetWindowLongPtrW(hwnd, DWLP_USER, reinterpret_cast<LONG_PTR>(self));
        }
        if (!self) return FALSE;
        try
        {
            switch (message)
            {
            case WM_INITDIALOG: self->Initialize(); return TRUE;
            case WM_COMMAND: self->OnCommand(wParam); return TRUE;
            case WM_TIMER: if (wParam == kPoll) { self->Poll(); return TRUE; } break;
            case WM_CLOSE: self->CancelOrClose(); return TRUE;
            case WM_DPICHANGED: self->LayoutForDpi(wParam, lParam); return TRUE;
            }
        }
        catch (const Error& error) { self->Notify(error.message); }
        catch (const _com_error& error) { self->Notify(ComError(error)); }
        catch (...) { self->Notify(Tr(L"failed", L"The operation could not be completed.")); }
        if (message == WM_INITDIALOG)
        {
            ::EndDialog(hwnd, IDCANCEL);
            return TRUE;
        }
        return FALSE;
    }

    std::wstring Show(HWND owner);
};

void Dialog::Initialize()
{
    initializing = true;
    const std::wstring caption = split ? Tr(L"split", L"Split FB2") : Tr(L"merge", L"Merge FB2");
    ::SetWindowTextW(window, caption.c_str());
    dpi = UiMetrics::DpiForWindow(window);
    font = UiMetrics::CreateDialogFontForDpi(dpi);
    Label(L"sources", L"Source books", 8, 7, 325);
    CreateControl(L"LISTBOX", L"", WS_TABSTOP | WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT,
        Books, 8, 20, 332, 64, WS_EX_CLIENTEDGE);
    Button(L"add", L"Browse FB2…", AddFiles, 345, 20, 105);
    Button(L"add_current", L"Use current book", AddCurrent, 345, 37, 105);
    if (!split)
    {
        Button(L"remove", L"Remove", Remove, 345, 54, 105);
        Button(L"up", L"Move up", Up, 8, 88, 83);
        Button(L"down", L"Move down", Down, 95, 88, 83);
        Button(L"metadata", L"Use this book’s metadata", UseMetadata, 184, 88, 156);
    }
    else
    {
        Label(L"pattern", L"File name pattern ({n}, {title})", 8, 89, 205);
        CreateControl(L"EDIT", kDefaultPattern, WS_TABSTOP | ES_AUTOHSCROLL, Template,
            215, 86, 235, 14, WS_EX_CLIENTEDGE);
        ::SendDlgItemMessageW(window, Template, EM_LIMITTEXT, kMaxPattern, 0);
    }
    CreateControl(L"EDIT", L"", ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | WS_VSCROLL | WS_TABSTOP,
        Details, 8, 106, 442, 40, WS_EX_CLIENTEDGE);
    Label(split ? L"parts" : L"contents", split ? L"Sections to export" : L"Sections in the selected book",
        8, 152, 218);
    Label(L"preview", L"Output preview / report", 230, 152, 220);
    const DWORD sectionStyle = split ? LBS_EXTENDEDSEL | WS_TABSTOP : WS_TABSTOP;
    CreateControl(L"LISTBOX", L"", sectionStyle | WS_VSCROLL | WS_HSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT,
        Sections, 8, 165, 215, 76, WS_EX_CLIENTEDGE);
    CreateControl(L"EDIT", L"", ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | WS_VSCROLL | WS_TABSTOP,
        Preview, 230, 165, 220, 76, WS_EX_CLIENTEDGE);
    if (split)
    {
        Label(L"keep_links", L"Links to other parts prevent splitting.", 8, 244, 442);
    }
    else
    {
        Label(L"result_title", L"Result title (optional)", 8, 244, 155);
        CreateControl(L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL, ResultTitle, 167, 242, 283, 14, WS_EX_CLIENTEDGE);
        ::SendDlgItemMessageW(window, ResultTitle, EM_LIMITTEXT, 512, 0);
    }
    Label(split ? L"directory" : L"output_file", split ? L"Destination folder" : L"Output file", 8, 260, 107);
    CreateControl(L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL, Destination, 112, 257, 255, 14, WS_EX_CLIENTEDGE);
    ::SendDlgItemMessageW(window, Destination, EM_LIMITTEXT, MAX_PATH - 1, 0);
    Button(L"browse", L"Browse…", Browse, 373, 257, 77);
    Label(L"profile", L"Profile name", 8, 280, 107);
    CreateControl(L"COMBOBOX", L"", WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWN | CBS_AUTOHSCROLL, ProfileName,
        112, 277, 174, 85);
    ::SendDlgItemMessageW(window, ProfileName, CB_LIMITTEXT, 80, 0);
    Button(L"load_profile", L"Apply profile", LoadProfile, 291, 277, 77);
    Button(L"save_profile", L"Save profile", SaveProfile, 373, 277, 77);
    Label(L"ready", L"Choose FB2 books to begin.", 8, 300, 442, Status);
    CreateControl(PROGRESS_CLASSW, L"", 0, Progress, 8, 314, 442, 7);
    Button(L"analyze", L"Analyze", AnalyzeButton, 8, 329, 66);
    Button(L"create", L"Create FB2", RunButton, 79, 329, 81);
    Button(L"save_report", L"Save report…", ReportButton, 165, 329, 84);
    Button(L"open_result", L"Open result", OpenButton, 254, 329, 105);
    Button(L"close", L"Close", IDCANCEL, 365, 329, 85);
    profilesValid = !settings.empty() && ReadProfiles(Join(settings, L"Fb2OperationsProfiles.json"), profiles, profileRevision);
    RefillProfiles();
    if (split && !current.xml.empty())
    {
        sources.push_back(current);
        PopulateBooks(0);
    }
    ThemeManager::ApplyToWindow(window);
    ::SendMessageW(window, DM_SETDEFID, AddFiles, 0);
    initializing = false;
    UpdateButtons();
    if (split && !sources.empty())
        StartAnalysis();
}

void Dialog::LayoutForDpi(WPARAM wParam, LPARAM lParam)
{
    const UINT nextDpi = HIWORD(wParam);
    if (!nextDpi || !dpi || !lParam) return;
    const auto* rect = reinterpret_cast<const RECT*>(lParam);
    ::SetWindowPos(window, nullptr, rect->left, rect->top, rect->right - rect->left, rect->bottom - rect->top,
        SWP_NOZORDER | SWP_NOACTIVATE);
    HFONT newFont = UiMetrics::CreateDialogFontForDpi(nextDpi);
    for (size_t i = 0; i < widgets.size(); ++i)
    {
        RECT& control = controlRects[i];
        control = {::MulDiv(control.left, nextDpi, dpi), ::MulDiv(control.top, nextDpi, dpi),
            ::MulDiv(control.right, nextDpi, dpi), ::MulDiv(control.bottom, nextDpi, dpi)};
        ::SetWindowPos(widgets[i], nullptr, control.left, control.top, control.right - control.left,
            control.bottom - control.top, SWP_NOZORDER | SWP_NOACTIVATE);
        if (newFont) ::SendMessageW(widgets[i], WM_SETFONT, reinterpret_cast<WPARAM>(newFont), TRUE);
    }
    if (newFont)
    {
        if (font) ::DeleteObject(font);
        font = newFont;
    }
    dpi = nextDpi;
}

void Dialog::PopulateBooks(int selection)
{
    ::SendDlgItemMessageW(window, Books, LB_RESETCONTENT, 0, 0);
    for (size_t i = 0; i < sources.size(); ++i)
    {
        std::wstring label = SourceName(sources[i]);
        if (ready && !books[i].title.empty()) label = books[i].title + L"  [" + label + L"]";
        if (!split && i == metadata) label = L"*  " + label;
        ::SendDlgItemMessageW(window, Books, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str()));
    }
    if (!sources.empty())
        ::SendDlgItemMessageW(window, Books, LB_SETCURSEL, static_cast<WPARAM>((std::max)(0, selection)), 0);
    UpdateDetails();
}

void Dialog::PopulateSections()
{
    ::SendDlgItemMessageW(window, Sections, LB_RESETCONTENT, 0, 0);
    const int index = SelectedBook();
    if (index < 0 || !ready) return;
    size_t scrollWidth = 0;
    const auto& sections = books[static_cast<size_t>(index)].sections;
    for (size_t i = 0; i < sections.size(); ++i)
    {
        const std::wstring heading = std::to_wstring(i + 1) + L". " + sections[i];
        ::SendDlgItemMessageW(window, Sections, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(heading.c_str()));
        scrollWidth = (std::max)(scrollWidth, heading.size());
    }
    const size_t width = (std::min)(scrollWidth, static_cast<size_t>(2000)) * static_cast<size_t>(::MulDiv(8, dpi, 96));
    ::SendDlgItemMessageW(window, Sections, LB_SETHORIZONTALEXTENT, static_cast<WPARAM>(width), 0);
    if (split && !sections.empty()) ::SendDlgItemMessageW(window, Sections, LB_SETSEL, TRUE, -1);
}

void Dialog::UpdateDetails()
{
    const int index = SelectedBook();
    if (index < 0 || !ready)
    {
        Text(Details, L"");
        return;
    }
    const auto& book = books[static_cast<size_t>(index)];
    std::wstring details = book.title + L"\r\n" + book.author + L"    " +
        Tr(L"language", L"Language") + L" " + book.language + L"\r\n" +
        Tr(L"section_count", L"Sections") + L" " + std::to_wstring(book.sections.size()) + L"    " +
        Tr(L"notes", L"Notes") + L" " + std::to_wstring(book.noteCount) + L"    " +
        Tr(L"images", L"Images") + L" " + std::to_wstring(book.imageCount) + L"    " +
        Tr(L"bytes", L"Bytes") + L" " + std::to_wstring(book.size);
    if (!split && static_cast<size_t>(index) == metadata)
        details += L"\r\n" + Tr(L"metadata_source", L"Metadata source");
    for (const auto& warning : book.warnings) details += L"\r\n" + warning;
    Text(Details, details);
}

void Dialog::UpdateButtons()
{
    const bool idle = job == Job::None;
    const int selected = SelectedBook();
    const bool haveSelection = selected >= 0;
    Enable(AddFiles, idle);
    Enable(AddCurrent, idle && !current.xml.empty());
    Enable(Books, idle && !sources.empty());
    Enable(Remove, idle && haveSelection);
    Enable(Up, idle && selected > 0);
    Enable(Down, idle && haveSelection && static_cast<size_t>(selected + 1) < sources.size());
    Enable(UseMetadata, idle && haveSelection && static_cast<size_t>(selected) != metadata);
    Enable(Sections, idle && ready);
    Enable(Template, idle);
    Enable(Destination, idle);
    Enable(ResultTitle, idle && !split);
    Enable(Browse, idle);
    Enable(ProfileName, idle && profilesValid);
    Enable(LoadProfile, idle && profilesValid);
    Enable(SaveProfile, idle && profilesValid);
    Enable(AnalyzeButton, idle && !sources.empty());
    const bool canExport = ready && (split ? ::SendDlgItemMessageW(window, Sections, LB_GETSELCOUNT, 0, 0) > 0 : sources.size() >= 2);
    Enable(RunButton, idle && canExport);
    Enable(ReportButton, idle && !report.empty());
    Enable(OpenButton, idle && !published.empty());
    Text(IDCANCEL, idle ? Tr(L"close", L"Close") : Tr(L"cancel", L"Cancel"));
    Enable(IDCANCEL, idle || !cancelled);
}

std::vector<Output> Dialog::Plan() const
{
    std::vector<Output> outputs;
    if (!ready) return outputs;
    const std::wstring destination = Text(Destination);
    if (!split)
    {
        if (!destination.empty()) outputs.push_back({0, destination});
        return outputs;
    }
    std::wstring pattern = Text(Template);
    if (pattern.empty()) pattern = kDefaultPattern;
    OutputNames names;
    for (size_t section = 0; section < books.front().sections.size(); ++section)
    {
        if (::SendDlgItemMessageW(window, Sections, LB_GETSEL, static_cast<WPARAM>(section), 0) <= 0) continue;
        const std::wstring stem = ExpandName(pattern, section, books.front().sections[section]);
        outputs.push_back({section, Join(destination, UniqueFileName(stem, names))});
    }
    return outputs;
}

void Dialog::UpdatePreview()
{
    std::wstring preview;
    for (const auto& output : Plan()) preview += Leaf(output.path) + L"\r\n";
    if (!report.empty())
    {
        if (!preview.empty()) preview += L"\r\n";
        preview += report;
    }
    Text(Preview, preview);
    UpdateButtons();
}

void Dialog::ResetAnalysis(int selection)
{
    ready = false;
    books.clear();
    revisions.clear();
    report.clear();
    published.clear();
    PopulateBooks(selection);
    PopulateSections();
    UpdatePreview();
    Text(Status, Tr(L"analyze_hint", L"Analyze the sources to check their contents."));
}

void Dialog::AddSources(bool fromCurrent)
{
    if (fromCurrent)
    {
        if (current.xml.empty()) return;
        for (size_t i = 0; i < sources.size(); ++i)
        {
            if (sources[i].xml.empty()) continue;
            ::SendDlgItemMessageW(window, Books, LB_SETCURSEL, static_cast<WPARAM>(i), 0);
            UpdateDetails();
            return;
        }
        if (split) sources.clear();
        sources.push_back(current);
    }
    else
    {
        const std::wstring label = Tr(L"fb2_filter", L"FictionBook book");
        const COMDLG_FILTERSPEC filters[] = {{label.c_str(), L"*.fb2"}};
        ModernFileDialog::Request request;
        request.allowMultiSelect = !split;
        request.fileMustExist = true;
        request.pathMustExist = true;
        request.filters = filters;
        request.filterCount = _countof(filters);
        request.filterIndex = 1;
        const auto result = ModernFileDialog::Show(window, request);
        if (result.outcome == ModernFileDialog::Outcome::Failed) throw _com_error(result.error);
        if (result.outcome != ModernFileDialog::Outcome::Accepted) return;
        if (split) sources.clear();
        for (const auto& path : result.paths)
        {
            const bool duplicate = std::any_of(sources.begin(), sources.end(), [&](const Source& source) {
                return source.xml.empty() && WindowsEqual(source.path, path);
            });
            if (!duplicate) sources.push_back({path, {}});
        }
    }
    ResetAnalysis(static_cast<int>(sources.size()) - 1);
    StartAnalysis();
}

void Dialog::MoveBook(int delta)
{
    const int from = SelectedBook();
    const int to = from + delta;
    if (from < 0 || to < 0 || static_cast<size_t>(to) >= sources.size()) return;
    const size_t oldIndex = static_cast<size_t>(from), nextIndex = static_cast<size_t>(to);
    std::swap(sources[oldIndex], sources[nextIndex]);
    if (ready)
    {
        std::swap(books[oldIndex], books[nextIndex]);
        std::swap(revisions[oldIndex], revisions[nextIndex]);
    }
    if (metadata == oldIndex) metadata = nextIndex;
    else if (metadata == nextIndex) metadata = oldIndex;
    PopulateBooks(to);
    PopulateSections();
    UpdatePreview();
}

void Dialog::ChooseDestination()
{
    const std::wstring label = Tr(L"fb2_filter", L"FictionBook book");
    const COMDLG_FILTERSPEC filters[] = {{label.c_str(), L"*.fb2"}};
    ModernFileDialog::Request request;
    request.pathMustExist = true;
    request.pickFolders = split;
    request.save = !split;
    const std::wstring currentDestination = Text(Destination);
    request.initialFolder = split ? currentDestination : Parent(currentDestination);
    if (!split)
    {
        request.customize = &DeferOverwritePrompt;
        if (request.initialFolder.empty()) request.initialFolder = mergeFolder;
        request.filters = filters;
        request.filterCount = _countof(filters);
        request.filterIndex = 1;
        request.defaultExtension = L"fb2";
        request.initialFileName = Leaf(currentDestination);
        if (request.initialFileName.empty() && ready && metadata < books.size())
            request.initialFileName = FileStem(books[metadata].title) + L".fb2";
    }
    const auto result = ModernFileDialog::Show(window, request);
    if (result.outcome == ModernFileDialog::Outcome::Failed) throw _com_error(result.error);
    if (result.outcome == ModernFileDialog::Outcome::Accepted)
        Text(Destination, result.paths.front());
}

void Dialog::StartJob(Job type, std::function<void(const Cancel&)> task)
{
    cancelled = false;
    done = false;
    step = 0;
    summary = {};
    analyzed.clear();
    analyzedRevisions.clear();
    job = type;
    auto work = [this, task = std::move(task), failed = Tr(L"failed", L"The operation could not be completed.")] {
        const HRESULT initialized = ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        try
        {
            if (FAILED(initialized)) throw _com_error(initialized);
            task([this] { return cancelled.load(); });
        }
        catch (const Error& error) { summary.error = error.message; }
        catch (const _com_error& error) { summary.error = ComError(error); }
        catch (...) { summary.error = failed; }
        if (SUCCEEDED(initialized)) ::CoUninitialize();
        done.store(true);
    };
    if (!::SetTimer(window, kPoll, 80, nullptr))
    {
        job = Job::None;
        throw _com_error(HRESULT_FROM_WIN32(::GetLastError()));
    }
    try
    {
        worker = std::thread(std::move(work));
    }
    catch (...)
    {
        ::KillTimer(window, kPoll);
        job = Job::None;
        throw;
    }
    ::SendDlgItemMessageW(window, Progress, PBM_SETRANGE32, 0,
        static_cast<LPARAM>(progressNames.empty() ? 1 : progressNames.size()));
    ::SendDlgItemMessageW(window, Progress, PBM_SETPOS, 0, 0);
    UpdateButtons();
    Poll();
}

void Dialog::StartAnalysis()
{
    if (sources.empty()) return;
    progressNames.clear();
    for (const auto& source : sources) progressNames.push_back(SourceName(source));
    phase = Phase::Analyze;
    StartJob(Job::Analysis, [this](const Cancel& cancel) {
        for (size_t i = 0; i < sources.size(); ++i)
        {
            step = i;
            if (cancel()) return;
            try
            {
                const SourceGuard source(sources[i]);
                analyzed.push_back(Analyze(sources[i], cancel));
                analyzedRevisions.push_back(source.revision);
            }
            catch (const Error& error)
            {
                throw Error{progressNames[i] + L"\r\n" + error.message};
            }
            catch (const _com_error& error)
            {
                throw Error{progressNames[i] + L"\r\n" + ComError(error)};
            }
        }
    });
}

void Dialog::StartExport()
{
    auto outputs = Plan();
    if (outputs.empty() || (split && Text(Destination).empty()))
    {
        ChooseDestination();
        outputs = Plan();
        if (outputs.empty() || Text(Destination).empty()) return;
    }
    progressNames.clear();
    for (auto& output : outputs)
    {
        const std::wstring name = Leaf(output.path);
        if (name.size() < 4 || !WindowsEqual(name.substr(name.size() - 4), L".fb2"))
            throw Error{Tr(L"fb2_extension", L"Choose an output file with the .fb2 extension.")};
        output.path = AbsolutePath(output.path);
        progressNames.push_back(name);
    }
    const std::wstring folder = split ? Text(Destination) : std::wstring();
    const std::wstring missingFolder = Tr(L"bad_folder", L"Choose an existing destination folder.");
    targets = std::move(outputs);
    phase = Phase::CheckTargets;
    StartJob(Job::PrepareExport, [this, folder, missingFolder](const Cancel& cancel) {
        if (!folder.empty())
        {
            const DWORD attributes = ::GetFileAttributesW(folder.c_str());
            if (attributes == INVALID_FILE_ATTRIBUTES || !(attributes & FILE_ATTRIBUTE_DIRECTORY))
                throw Error{missingFolder};
        }
        for (size_t i = 0; i < targets.size(); ++i)
        {
            step = i;
            if (cancel()) return;
            Output& output = targets[i];
            try
            {
                output.overwrite = ::GetFileAttributesW(output.path.c_str()) != INVALID_FILE_ATTRIBUTES;
                CheckOutputTarget(output.path, sources, output.overwrite);
            }
            catch (const Error& error)
            {
                throw Error{progressNames[i] + L"\r\n" + error.message};
            }
            catch (const _com_error& error)
            {
                throw Error{progressNames[i] + L"\r\n" + ComError(error)};
            }
        }
    });
}

void Dialog::ConfirmExport()
{
    std::wstring existing;
    for (const auto& output : targets)
        if (output.overwrite) existing += L"\r\n" + Leaf(output.path);
    if (!existing.empty())
    {
        const std::wstring message = Tr(L"replace", L"Replace these existing files?") + existing;
        if (ThemeManager::MessageBox(window, message.c_str(), Tr(L"caption", L"FB2 operations").c_str(),
            MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES)
        {
            Text(Status, Tr(L"cancelled", L"Operation cancelled."));
            return;
        }
    }
    report.clear();
    published.clear();
    const std::wstring changed = Tr(L"source_changed", L"The source changed after analysis. Analyze it again.");
    const std::wstring titleOverride = split ? std::wstring{} : Text(ResultTitle);
    phase = Phase::Build;
    StartJob(Job::Export, [this, outputs = std::move(targets), changed, titleOverride](const Cancel& cancel) mutable {
        summary.plannedFiles = outputs.size();
        std::vector<std::unique_ptr<SourceGuard>> inputGuards;
        inputGuards.reserve(sources.size());
        for (size_t i = 0; i < sources.size(); ++i)
        {
            if (cancel()) return;
            const std::wstring name = Leaf(sources[i].path);
            try
            {
                auto guard = std::make_unique<SourceGuard>(sources[i]);
                if (!(guard->revision == revisions[i])) throw Error{name + L"\r\n" + changed};
                inputGuards.push_back(std::move(guard));
            }
            catch (const _com_error& error)
            {
                throw Error{name + L"\r\n" + ComError(error)};
            }
        }
        struct Part
        {
            Result stats;
            std::unique_ptr<StagedOutput> stage;
        };
        std::vector<Part> parts;
        parts.reserve(outputs.size());
        summary.files.reserve(outputs.size());
        for (size_t i = 0; i < outputs.size(); ++i)
        {
            step = i;
            if (cancel()) return;
            try
            {
                const auto& output = outputs[i];
                Result part;
                if (!split) part = Merge(sources, metadata, cancel, titleOverride);
                else part = Split(sources.front(), output.section, cancel);
                auto stage = std::make_unique<StagedOutput>(part, output.path, sources, schema,
                    output.overwrite, cancel, &summary.warnings, &cancelled);
                summary.warnings.insert(summary.warnings.end(), part.warnings.begin(), part.warnings.end());
                part.document = nullptr;
                parts.push_back({std::move(part), std::move(stage)});
            }
            catch (const Error& error)
            {
                throw Error{progressNames[i] + L"\r\n" + error.message};
            }
            catch (const _com_error& error)
            {
                throw Error{progressNames[i] + L"\r\n" + ComError(error)};
            }
        }
        phase = Phase::Write;
        for (size_t i = 0; i < outputs.size(); ++i)
        {
            step = i;
            if (cancel()) return;
            auto& output = outputs[i];
            try
            {
                parts[i].stage->Commit(cancel);
                summary.Saved(parts[i].stats, std::move(output.path));
            }
            catch (const Error& error)
            {
                throw Error{progressNames[i] + L"\r\n" + error.message};
            }
            catch (const _com_error& error)
            {
                throw Error{progressNames[i] + L"\r\n" + ComError(error)};
            }
        }
    });
}

std::wstring Dialog::MakeReport() const
{
    const auto line = [](const std::wstring& label, size_t count) {
        return label + L" " + std::to_wstring(count) + L"\r\n";
    };
    std::wstring result = line(Tr(L"source_count", L"Source books"), sources.size());
    result += line(Tr(L"result_count", L"Created files"), summary.files.size());
    result += line(Tr(L"planned_count", L"Planned files"), summary.plannedFiles);
    result += line(Tr(L"section_count", L"Sections"), summary.sections);
    result += line(Tr(L"notes", L"Notes"), summary.notes);
    result += line(Tr(L"auxiliary_body_count", L"Additional bodies"), summary.auxiliaryBodies);
    result += line(Tr(L"images", L"Images"), summary.images);
    result += line(Tr(L"renamed", L"Renamed IDs"), summary.renamed);
    for (const auto& [before, after] : summary.idChanges) result += before + L" → " + after + L"\r\n";
    for (const auto& file : summary.files) result += Leaf(file) + L"\r\n";
    if (cancelled) result += L"\r\n" + Tr(L"cancelled", L"Operation cancelled.") + L"\r\n";
    for (const auto& book : books)
        for (const auto& warning : book.warnings)
            result += L"\r\n" + Tr(L"warning", L"Warning") + L" — " + warning + L"\r\n";
    for (const auto& warning : summary.warnings)
        result += L"\r\n" + Tr(L"warning", L"Warning") + L" — " + warning + L"\r\n";
    if (!summary.error.empty())
        result += L"\r\n" + Tr(L"error", L"Error") + L" — " + summary.error + L"\r\n";
    return result;
}

void Dialog::Poll()
{
    if (job == Job::None) return;
    const size_t index = step.load();
    if (!done.load())
    {
        std::wstring status;
        if (cancelled) status = Tr(L"cancelling", L"Cancelling…");
        else
        {
            const Phase stage = phase.load();
            switch (stage)
            {
            case Phase::Analyze: status = Tr(L"analyzing", L"Analyzing"); break;
            case Phase::CheckTargets: status = Tr(L"checking_targets", L"Checking destinations"); break;
            case Phase::Build: status = Tr(L"checking", L"Building and checking"); break;
            case Phase::Write: status = Tr(L"writing", L"Writing"); break;
            }
            if (index < progressNames.size())
                status += L" [" + std::to_wstring(index + 1) + L"/" + std::to_wstring(progressNames.size()) +
                    L"] " + progressNames[index];
        }
        Text(Status, status);
        ::SendDlgItemMessageW(window, Progress, PBM_SETPOS, index, 0);
        return;
    }
    ::KillTimer(window, kPoll);
    if (worker.joinable()) worker.join();
    const Job finished = job;
    job = Job::None;
    const bool success = !cancelled && summary.error.empty();
    if (finished == Job::PrepareExport && success)
    {
        UpdateButtons();
        ConfirmExport();
        return;
    }
    if (finished == Job::Analysis)
    {
        ready = !cancelled && summary.error.empty() && analyzed.size() == sources.size()
            && analyzedRevisions.size() == sources.size();
        if (ready)
        {
            books = std::move(analyzed);
            revisions = std::move(analyzedRevisions);
        }
        else
        {
            books.clear();
            revisions.clear();
        }
        PopulateBooks(SelectedBook());
        PopulateSections();
        if (!cancelled && !summary.error.empty()) Text(Details, summary.error);
    }
    else
    {
        report = MakeReport();
        published = std::move(summary.files);
        if (!split && !published.empty())
        {
            Enable(OpenButton, true);
            ::SendMessageW(window, DM_SETDEFID, OpenButton, 0);
            ::SetFocus(ControlWindow(OpenButton));
        }
    }
    const std::wstring status = cancelled ? Tr(L"cancelled", L"Operation cancelled.") :
        !success ? Tr(L"failed", L"The operation could not be completed.") :
        finished == Job::Analysis ? Tr(L"analysis_done", L"Analysis complete.") : Tr(L"finished", L"FB2 files created.");
    Text(Status, status);
    if (success) ::SendDlgItemMessageW(window, Progress, PBM_SETPOS, progressNames.size(), 0);
    UpdatePreview();
}

void Dialog::CancelOrClose()
{
    if (job != Job::None)
    {
        cancelled = true;
        Enable(IDCANCEL, false);
        Text(Status, Tr(L"cancelling", L"Cancelling…"));
        return;
    }
    ::EndDialog(window, IDCANCEL);
}

void Dialog::SaveReport()
{
    if (report.empty()) return;
    const std::wstring label = Tr(L"text_filter", L"Text report");
    const COMDLG_FILTERSPEC filters[] = {{label.c_str(), L"*.txt"}};
    ModernFileDialog::Request request;
    request.save = true;
    request.customize = &DeferOverwritePrompt;
    request.pathMustExist = true;
    request.filters = filters;
    request.filterCount = _countof(filters);
    request.filterIndex = 1;
    request.defaultExtension = L"txt";
    request.initialFileName = L"FB2 report.txt";
    const auto selected = ModernFileDialog::Show(window, request);
    if (selected.outcome == ModernFileDialog::Outcome::Failed) throw _com_error(selected.error);
    if (selected.outcome != ModernFileDialog::Outcome::Accepted) return;
    const std::wstring& path = selected.paths.front();
    CheckOutputTarget(path, {}, false);
    WriteText(path, report, false);
}

void Dialog::OpenResult()
{
    if (published.empty()) return;
    size_t index = 0;
    if (published.size() > 1)
    {
        CMenu menu(::CreatePopupMenu());
        if (!menu.m_hMenu) throw _com_error(HRESULT_FROM_WIN32(::GetLastError()));
        for (size_t i = 0; i < published.size(); ++i)
        {
            CString label(Leaf(published[i]).c_str());
            label.Replace(L"&", L"&&");
            ::AppendMenuW(menu, MF_STRING, static_cast<UINT_PTR>(i + 1), label);
        }
        RECT button = {};
        ::GetWindowRect(ControlWindow(OpenButton), &button);
        const UINT selected = ThemeManager::TrackPopupMenu(menu,
            TPM_RETURNCMD | TPM_NONOTIFY | TPM_LEFTALIGN, button.left, button.bottom, window);
        if (!selected || selected > published.size()) return;
        index = selected - 1;
    }
    opened = published[index];
    ::EndDialog(window, IDOK);
}

void Dialog::RefillProfiles(const std::wstring& currentName)
{
    ::SendDlgItemMessageW(window, ProfileName, CB_RESETCONTENT, 0, 0);
    for (const auto& profile : profiles)
        if (profile.split == split)
            ::SendDlgItemMessageW(window, ProfileName, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(profile.name.c_str()));
    Text(ProfileName, currentName);
    if (!profilesValid)
        Text(ProfileName, Tr(L"profiles_invalid", L"Profiles unavailable"));
}

void Dialog::LoadNamedProfile()
{
    const std::wstring name = Text(ProfileName);
    for (const auto& profile : profiles)
    {
        if (profile.split != split || !WindowsEqual(profile.name, name)) continue;
        if (split)
        {
            Text(Template, profile.pattern.empty() ? std::wstring(kDefaultPattern) : profile.pattern);
            Text(Destination, profile.folder);
        }
        else
        {
            mergeFolder = profile.folder;
            const std::wstring existing = Text(Destination);
            Text(Destination, existing.empty() || profile.folder.empty() ? L"" : Join(profile.folder, Leaf(existing)));
            if (Text(Destination).empty() && ready && metadata < books.size() && !mergeFolder.empty())
                Text(Destination, Join(mergeFolder, FileStem(books[metadata].title) + L".fb2"));
        }
        UpdatePreview();
        Text(Status, Tr(L"profile_applied", L"Profile applied."));
        return;
    }
    throw Error{Tr(L"choose_profile", L"Choose a saved profile.")};
}

void Dialog::SaveNamedProfile()
{
    const std::wstring name = Text(ProfileName);
    if (name.find_first_not_of(L" \t\r\n") == std::wstring::npos)
        throw Error{Tr(L"profile_required", L"Enter a name for the profile.")};
    const std::wstring path = Join(settings, L"Fb2OperationsProfiles.json");
    // Different editor windows can save the same profile store concurrently.
    DWORD hash = 2166136261u;
    for (wchar_t ch : path) { hash ^= static_cast<DWORD>(towlower(ch)); hash *= 16777619u; }
    const std::wstring mutexName = L"Local\\FBE.Fb2OperationsProfiles." + std::to_wstring(hash);
    struct ProfileLock
    {
        CHandle mutex;
        bool locked = false;
        explicit ProfileLock(LPCWSTR name) : mutex(::CreateMutexW(nullptr, FALSE, name))
        {
            const DWORD wait = mutex ? ::WaitForSingleObject(mutex, 0) : WAIT_FAILED;
            locked = wait == WAIT_OBJECT_0 || wait == WAIT_ABANDONED;
        }
        ~ProfileLock() { if (locked) ::ReleaseMutex(mutex); }
    } lock(mutexName.c_str());
    if (!lock.locked) throw Error{Tr(L"profile_busy", L"The profile store is in use. Try again.")};
    std::vector<Profile> updated;
    std::wstring revision;
    if (!ReadProfiles(path, updated, revision))
        throw Error{Tr(L"profile_corrupt", L"The profile store is unreadable or damaged.")};
    if (revision != profileRevision)
        throw Error{Tr(L"profile_changed", L"Another window changed the profiles. Reopen this dialog to reload them.")};
    Profile profile;
    profile.name = name;
    profile.split = split;
    profile.folder = split ? Text(Destination) : Parent(Text(Destination));
    if (!split && profile.folder.empty()) profile.folder = mergeFolder;
    profile.pattern = split ? Text(Template) : L"";
    profile.keepLinks = true;
    auto existing = std::find_if(updated.begin(), updated.end(), [&](const Profile& entry) {
        return entry.split == split && WindowsEqual(entry.name, name);
    });
    if (existing == updated.end())
    {
        if (updated.size() >= kMaxProfiles)
            throw Error{Tr(L"profile_limit", L"The profile store is full.")};
        updated.push_back(profile);
    }
    else *existing = profile;
    const int result = ::SHCreateDirectoryExW(nullptr, settings.c_str(), nullptr);
    if (result != ERROR_SUCCESS && result != ERROR_ALREADY_EXISTS && result != ERROR_FILE_EXISTS)
        throw _com_error(HRESULT_FROM_WIN32(result));
    const std::wstring document = SerializeProfiles(updated);
    WriteText(path, document, !revision.empty());
    profileRevision = document;
    profiles = std::move(updated);
    RefillProfiles(name);
    Text(Status, Tr(L"profile_saved", L"Profile saved."));
}

void Dialog::OnCommand(WPARAM wParam)
{
    const int id = LOWORD(wParam);
    const int notification = HIWORD(wParam);
    if (initializing) return;
    if (id == IDCANCEL) { CancelOrClose(); return; }
    if (job != Job::None) return;
    switch (id)
    {
    case AddFiles: AddSources(false); break;
    case AddCurrent: AddSources(true); break;
    case Remove:
    {
        const int selected = SelectedBook();
        if (selected < 0) break;
        const size_t index = static_cast<size_t>(selected);
        sources.erase(sources.begin() + selected);
        if (index == metadata) metadata = 0;
        else if (index < metadata) --metadata;
        const int newSelection = (std::min)(selected, static_cast<int>(sources.size()) - 1);
        if (ready)
        {
            books.erase(books.begin() + selected);
            revisions.erase(revisions.begin() + selected);
            ready = !books.empty();
            PopulateBooks(newSelection);
            PopulateSections();
            UpdatePreview();
        }
        else ResetAnalysis(newSelection);
        break;
    }
    case Up: MoveBook(-1); break;
    case Down: MoveBook(1); break;
    case UseMetadata:
        if (SelectedBook() >= 0)
        {
            metadata = static_cast<size_t>(SelectedBook());
            PopulateBooks(SelectedBook());
            UpdateButtons();
        }
        break;
    case Books:
        if (notification == LBN_SELCHANGE)
        {
            UpdateDetails();
            if (!split) PopulateSections();
            UpdateButtons();
        }
        break;
    case Sections:
        if (notification == LBN_SELCHANGE && split) UpdatePreview();
        break;
    case Template: case Destination:
        if (notification == EN_CHANGE) UpdatePreview();
        break;
    case Browse: ChooseDestination(); break;
    case AnalyzeButton: StartAnalysis(); break;
    case RunButton: StartExport(); break;
    case ReportButton: SaveReport(); break;
    case OpenButton: OpenResult(); break;
    case LoadProfile: LoadNamedProfile(); break;
    case SaveProfile: SaveNamedProfile(); break;
    }
}

std::wstring Dialog::Show(HWND owner)
{
#pragma pack(push, 2)
    struct TemplateData
    {
        DLGTEMPLATE dialog;
        WORD menu = 0;
        WORD windowClass = 0;
        WORD caption = 0;
        WORD fontSize = 9;
        wchar_t fontName[13] = L"MS Shell Dlg";
    };
#pragma pack(pop)
    alignas(DWORD) TemplateData data = {};
    data.dialog.style = WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_SETFONT | DS_CENTER | DS_MODALFRAME;
    data.dialog.cx = 458;
    data.dialog.cy = 352;
    const INT_PTR result = ::DialogBoxIndirectParamW(_Module.GetResourceInstance(), &data.dialog,
        owner, &Proc, reinterpret_cast<LPARAM>(this));
    if (result == -1) throw _com_error(HRESULT_FROM_WIN32(::GetLastError()));
    return opened;
}
}

std::wstring ShowDialog(HWND owner, bool split, const std::wstring& snapshotXml,
    const std::wstring& snapshotPath, const std::wstring& schemaPath,
    const std::wstring& settingsDir)
{
    Dialog dialog(split, {snapshotPath, snapshotXml}, schemaPath, settingsDir);
    return dialog.Show(owner);
}

bool TestDialogHelpers()
{
    const std::wstring title = L"\u041C\u0438\u0440";
    if (ExpandName(L"{n} - {title}.FB2", 1, title + L": /?") != L"2 - " + title + L"_ __" ||
        FileStem(L"CON.txt") != L"_CON.txt" ||
        FileStem(L"lpt\u00B9.fb2") != L"_lpt\u00B9.fb2" ||
        FileStem(L" . . ") != L"FB2" ||
        FileStem(std::wstring(139, L'a') + L"\U0001F4DA").size() != 139)
        return false;
    OutputNames names;
    if (UniqueFileName(title, names) != title + L".fb2" ||
        UniqueFileName(L"\u043C\u0438\u0440", names) != L"\u043C\u0438\u0440 (2).fb2" ||
        UniqueFileName(title + L" (2)", names) != title + L" (2) (2).fb2" ||
        UniqueFileName(title, names) != title + L" (3).fb2")
        return false;
    const std::vector<Profile> input = {
        {title, L"{n} \"{title}\"", L"C:\\Books", true, false},
        {title, L"", L"D:\\Saved", false, true}
    };
    const std::wstring json = SerializeProfiles(input);
    std::vector<Profile> output;
    return ParseProfiles(json, output) && output.size() == input.size() &&
        SerializeProfiles(output) == json && !ParseProfiles(json + L"x", output) &&
        !ParseProfiles(L"{\"schemaVersion\":2,\"profiles\":[]}", output) &&
        !ParseProfiles(SerializeProfiles({input.front(), input.front()}), output);
}
}
