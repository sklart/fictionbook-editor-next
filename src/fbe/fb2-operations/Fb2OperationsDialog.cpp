#include "stdafx.h"
#include "Fb2OperationsDialog.h"
#include "Fb2Operations.h"
#include "Fb2OperationOutput.h"
#include "BackupFileCommit.h"
#include "RuntimeLocalization.h"
#include "ThemeManager.h"
#include "UiMetrics.h"
#include "apputils.h"
#include "../../common/ExportFileTransaction.h"
#include "../../common/ModernFileDialog.h"
#include "../../common/RuntimeLocalizationCommon.h"

#include <algorithm>
#include <atomic>
#include <climits>
#include <filesystem>
#include <map>
#include <memory>
#include <numeric>
#include <set>
#include <shellapi.h>
#include <string_view>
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
    ProfileName, LoadProfile, SaveProfile, AddFolder, Recursive, ClearBooks, SortField, SortBooks,
    ToggleOutline, OutlineUp, OutlineDown, RenameWrapper, MergeLayoutField, EditMetadata,
    SplitModeField, SplitDepthField, SplitContextField
};

enum class Phase : unsigned { Scan, Analyze, CheckTargets, Build, Write };
enum class BookSort { FileName, Title, Author, Series, SeriesNumber };
enum class SplitPickMode { Top, Depth, Manual, Groups };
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

bool IsFb2Path(std::wstring_view path)
{
    return path.size() >= 4 && ::CompareStringOrdinal(path.data() + path.size() - 4, 4, L".fb2", 4, TRUE) == CSTR_EQUAL;
}

bool BookTextLess(const std::wstring& left, const std::wstring& right)
{
    if (left.empty() || right.empty()) return !left.empty() && right.empty();
    return ::CompareStringEx(LOCALE_NAME_USER_DEFAULT, NORM_IGNORECASE, left.c_str(), -1,
        right.c_str(), -1, nullptr, nullptr, 0) == CSTR_LESS_THAN;
}

struct SeriesInteger
{
    int sign = 0;
    std::wstring_view digits;
    bool valid = false;

    explicit SeriesInteger(std::wstring_view text)
    {
        if (text.empty()) return;
        sign = text.front() == L'-' ? -1 : 1;
        if (text.front() == L'+' || text.front() == L'-') text.remove_prefix(1);
        if (text.empty() || text.find_first_not_of(L"0123456789") != std::wstring_view::npos) return;
        valid = true;
        const size_t nonzero = text.find_first_not_of(L'0');
        if (nonzero == std::wstring_view::npos) sign = 0;
        else digits = text.substr(nonzero);
    }

    bool operator<(const SeriesInteger& other) const
    {
        if (valid != other.valid) return valid;
        if (!valid) return false;
        if (sign != other.sign) return sign < other.sign;
        if (digits.size() != other.digits.size())
            return sign < 0 ? digits.size() > other.digits.size() : digits.size() < other.digits.size();
        return sign < 0 ? digits > other.digits : digits < other.digits;
    }
};

void DiscoverFb2Files(const std::wstring& folder, bool recursive, const Cancel& cancel,
    std::vector<std::wstring>& paths, std::vector<std::wstring>& unreadable)
{
    namespace fs = std::filesystem;
    std::vector<fs::path> pending{folder};
    while (!pending.empty() && !cancel())
    {
        const fs::path directory = std::move(pending.back());
        pending.pop_back();
        std::error_code error;
        for (fs::directory_iterator item(directory, error), end; item != end && !cancel(); item.increment(error))
        {
            const auto& path = item->path();
            const DWORD attrs = ::GetFileAttributesW(path.c_str());
            if (attrs == INVALID_FILE_ATTRIBUTES)
                unreadable.push_back(path.native());
            else if (attrs & FILE_ATTRIBUTE_DIRECTORY)
            {
                if (recursive && !(attrs & FILE_ATTRIBUTE_REPARSE_POINT)) pending.push_back(path);
            }
            else if (IsFb2Path(path.native()))
                paths.push_back(path.native());
        }
        if (error) unreadable.push_back(directory.native());
    }
    // Directory enumeration order depends on the filesystem. Sort only the
    // incoming batch so that an existing manual order remains intact.
    std::sort(paths.begin(), paths.end(), [](const auto& left, const auto& right) {
        return ::CompareStringOrdinal(left.c_str(), -1, right.c_str(), -1, TRUE) == CSTR_LESS_THAN;
    });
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
    std::wstring path;
    bool overwrite = false;
    SplitSelection splitSelection;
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

struct MergeDraft
{
    SourceRevision revision;
    bool included = true;
    std::wstring title;
    std::vector<bool> selected;
    std::vector<std::vector<size_t>> siblings;
    std::map<size_t, std::vector<std::wstring>> groups;
};

struct OutlineRef
{
    size_t book = NoSection;
    size_t section = NoSection;
};

struct MetadataLinks
{
    SourceRevision revision;
    std::optional<std::wstring> annotation, cover;
};

struct MergeEditorOptions
{
    MergeMetadataOptions metadata;
    MergeCoverOptions cover;
    MergeStylesheetOptions styles;
    bool deduplicate = false;
};

class MetadataEditor
{
    enum : int { Field = 100, Annotation, Value, Hint, ResetField, MainCover, OtherCovers, CoverFile, CoverStatus,
        Deduplicate, StylePolicy, StyleWarning };
    HWND window = nullptr;
    HFONT font = nullptr;
    size_t selected = 0;
    MetadataValues defaults;
    MergeMetadataOptions options;
    MergeCoverOptions cover;
    MergeStylesheetOptions styles;
    bool deduplicate;
    std::vector<std::pair<size_t, std::wstring>> coverBooks;
    std::vector<std::pair<size_t, std::wstring>> styleBooks;
    std::function<MetadataValues(AnnotationMode)> preview;
    std::function<void(MetadataEditor&)> testProbe;

    HWND Control(int id) const { return ::GetDlgItem(window, id); }

    void Add(LPCWSTR type, const std::wstring& text, DWORD style, int id, RECT rect, DWORD extended = 0)
    {
        ::MapDialogRect(window, &rect);
        const auto child = ::CreateWindowExW(extended, type, text.c_str(), style | WS_CHILD | WS_VISIBLE,
            rect.left, rect.top, rect.right - rect.left, rect.bottom - rect.top, window,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), _Module.GetResourceInstance(), nullptr);
        if (!child) throw _com_error(HRESULT_FROM_WIN32(::GetLastError()));
        if (font) ::SendMessageW(child, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
    }

    void AddChoices(int id, const std::initializer_list<std::wstring>& choices, size_t initial)
    {
        for (const auto& value : choices)
            ::SendDlgItemMessageW(window, id, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(value.c_str()));
        ::SendDlgItemMessageW(window, id, CB_SETCURSEL, initial, 0);
    }

    bool ReadOnly() const
    {
        return (selected == static_cast<size_t>(MetadataField::Annotation) && options.annotation != AnnotationMode::Primary) ||
            (selected == static_cast<size_t>(MetadataField::Cover) && cover.mode != CoverMode::Primary);
    }

    std::wstring CoverDescription() const
    {
        switch (cover.mode)
        {
        case CoverMode::Primary: return Tr(L"cover_primary", L"Cover of the primary book");
        case CoverMode::None: return Tr(L"cover_none", L"No cover");
        case CoverMode::External:
            return cover.external ? cover.external->path : Tr(L"engine_cover_external_missing", L"Choose an external cover image.");
        case CoverMode::OtherBook:
            for (const auto& [index, title] : coverBooks)
                if (index == cover.source) return title;
            break;
        }
        return {};
    }

    size_t CoverRow() const
    {
        if (cover.mode == CoverMode::None) return 1;
        if (cover.mode == CoverMode::External) return 2;
        if (cover.mode == CoverMode::OtherBook)
            for (size_t index = 0; index < coverBooks.size(); ++index)
                if (coverBooks[index].first == cover.source) return index + 3;
        return 0;
    }

    size_t StyleRow() const
    {
        if (styles.policy == StylesheetPolicy::Primary) return 1;
        if (styles.policy == StylesheetPolicy::Compatible) return 2;
        if (styles.policy == StylesheetPolicy::OtherBook)
            for (size_t index = 0; index < styleBooks.size(); ++index)
                if (styleBooks[index].first == styles.source) return index + 3;
        return 0;
    }

    void ChooseCover()
    {
        const auto filter = Tr(L"cover_file_filter", L"Cover images (JPEG, PNG, GIF)");
        const COMDLG_FILTERSPEC filters[] = {{filter.c_str(), L"*.jpg;*.jpeg;*.png;*.gif"}};
        ModernFileDialog::Request request;
        request.fileMustExist = true;
        request.pathMustExist = true;
        request.filters = filters;
        request.filterCount = _countof(filters);
        request.filterIndex = 1;
        const auto result = ModernFileDialog::Show(window, request);
        if (result.outcome == ModernFileDialog::Outcome::Failed) throw _com_error(result.error);
        if (result.outcome != ModernFileDialog::Outcome::Accepted) return;
        SaveField();
        auto image = std::make_shared<CoverImage>(LoadCoverImage(result.paths.front()));
        cover.mode = CoverMode::External;
        cover.external = std::move(image);
        ::SendDlgItemMessageW(window, MainCover, CB_SETCURSEL, 2, 0);
        ShowField();
    }

    void ShowField()
    {
        const bool readonly = ReadOnly();
        const auto& edit = options.edits[selected];
        const auto field = static_cast<MetadataField>(selected);
        if (field == MetadataField::Cover && readonly) ::SetDlgItemTextW(window, Value, CoverDescription().c_str());
        else ::SetDlgItemTextW(window, Value, (!readonly && edit ? *edit : defaults[selected]).c_str());
        ::SetDlgItemTextW(window, CoverStatus, cover.mode == CoverMode::External ? CoverDescription().c_str() : L"");
        const bool chosenStyles = styles.policy == StylesheetPolicy::Primary || styles.policy == StylesheetPolicy::OtherBook;
        const auto styleWarning = chosenStyles ? Tr(L"style_policy_warning", L"The appearance of other books may change.") : L"";
        ::SetDlgItemTextW(window, StyleWarning, styleWarning.c_str());
        ::SendDlgItemMessageW(window, Value, EM_SETMODIFY, FALSE, 0);
        ::SendDlgItemMessageW(window, Value, EM_SETREADONLY, readonly, 0);
        ::EnableWindow(Control(ResetField), !readonly);
        std::wstring hint;
        if (readonly && field == MetadataField::Annotation)
            hint = Tr(L"metadata_generated", L"This annotation is generated by the selected mode.");
        else if (field != MetadataField::Title && field != MetadataField::Language && field != MetadataField::Keywords)
            hint = Tr(L"metadata_xml_hint", L"Edit FB2 XML elements. Use empty content to remove an optional field.");
        ::SetDlgItemTextW(window, Hint, hint.c_str());
    }

    void SaveField()
    {
        if (ReadOnly() || !::SendDlgItemMessageW(window, Value, EM_GETMODIFY, 0, 0)) return;
        const auto control = Control(Value);
        const int length = ::GetWindowTextLengthW(control);
        std::wstring value(static_cast<size_t>(length) + 1, L'\0');
        value.resize(static_cast<size_t>(::GetWindowTextW(control, value.data(), length + 1)));
        CheckMetadataEdit(static_cast<MetadataField>(selected), value);
        if (value == defaults[selected]) options.edits[selected].reset();
        else options.edits[selected] = std::move(value);
        ::SendDlgItemMessageW(window, Value, EM_SETMODIFY, FALSE, 0);
    }

    void Init()
    {
        font = UiMetrics::CreateDialogFontForDpi(UiMetrics::DpiForWindow(window));
        ::SetWindowTextW(window, Tr(L"metadata_editor", L"Result metadata").c_str());
        constexpr DWORD choice = WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST;
        Add(L"COMBOBOX", L"", choice, Field, {8, 8, 169, 130});
        Add(L"COMBOBOX", L"", choice, Annotation, {175, 8, 347, 110});
        AddChoices(Field, {Tr(L"sort_title", L"Book title"), Tr(L"metadata_authors", L"Authors"),
            Tr(L"metadata_genres", L"Genres"), Tr(L"language", L"Language"), Tr(L"metadata_keywords", L"Keywords"),
            Tr(L"metadata_series", L"Series and number"), Tr(L"metadata_annotation", L"Annotation"),
            Tr(L"metadata_cover", L"Cover"), Tr(L"metadata_publication", L"Publication")}, selected);
        AddChoices(Annotation, {Tr(L"annotation_primary", L"Primary annotation"),
            Tr(L"annotation_combined", L"Combine annotations"), Tr(L"annotation_contents", L"List included works"),
            Tr(L"annotation_empty", L"Empty annotation")}, static_cast<size_t>(options.annotation));
        Add(L"STATIC", Tr(L"metadata_cover", L"Cover"), SS_NOPREFIX, 0, {8, 28, 169, 39});
        Add(L"STATIC", Tr(L"other_covers", L"Other covers"), SS_NOPREFIX, 0, {175, 28, 347, 39});
        Add(L"COMBOBOX", L"", choice, MainCover, {8, 40, 169, 146});
        Add(L"COMBOBOX", L"", choice, OtherCovers, {175, 40, 347, 128});
        RECT coverDropdown{0, 0, 338, 0};
        ::MapDialogRect(window, &coverDropdown);
        ::SendDlgItemMessageW(window, MainCover, CB_SETDROPPEDWIDTH, coverDropdown.right, 0);
        AddChoices(MainCover, {Tr(L"cover_primary", L"Cover of the primary book"), Tr(L"cover_none", L"No cover"),
            Tr(L"cover_external", L"External image")}, 0);
        for (const auto& choiceEntry : coverBooks)
        {
            const auto label = Tr(L"metadata_cover", L"Cover") + L" — " + choiceEntry.second;
            ::SendDlgItemMessageW(window, MainCover, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str()));
        }
        const size_t coverRow = CoverRow();
        if (cover.mode == CoverMode::OtherBook && coverRow == 0) cover.mode = CoverMode::Primary;
        ::SendDlgItemMessageW(window, MainCover, CB_SETCURSEL, coverRow, 0);
        AddChoices(OtherCovers, {Tr(L"covers_insert", L"Insert before each work"), Tr(L"covers_binary", L"Keep as attachments"),
            Tr(L"covers_drop", L"Drop unused cover images")}, static_cast<size_t>(cover.otherCovers));
        Add(L"STATIC", L"", SS_NOPREFIX | SS_PATHELLIPSIS, CoverStatus, {8, 62, 247, 75});
        Add(L"BUTTON", Tr(L"cover_choose_file", L"Choose image…"), WS_TABSTOP | BS_PUSHBUTTON,
            CoverFile, {252, 59, 347, 76});
        Add(L"BUTTON", Tr(L"deduplicate_binary", L"Merge identical attachments"), WS_TABSTOP | BS_AUTOCHECKBOX,
            Deduplicate, {8, 81, 347, 94});
        ::CheckDlgButton(window, Deduplicate, deduplicate ? BST_CHECKED : BST_UNCHECKED);
        Add(L"STATIC", Tr(L"style_policy", L"Styles"), SS_NOPREFIX, 0, {8, 99, 118, 112});
        Add(L"COMBOBOX", L"", choice, StylePolicy, {124, 96, 347, 190});
        AddChoices(StylePolicy, {Tr(L"style_policy_stop", L"Stop on conflict"), Tr(L"style_policy_primary", L"Use primary book styles"),
            Tr(L"style_policy_compatible", L"Keep compatible styles")}, 0);
        for (const auto& entry : styleBooks)
        {
            const auto label = Tr(L"style_policy", L"Styles") + L" — " + entry.second;
            ::SendDlgItemMessageW(window, StylePolicy, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str()));
        }
        const size_t styleRow = StyleRow();
        if (styles.policy == StylesheetPolicy::OtherBook && styleRow == 0) styles.policy = StylesheetPolicy::StopOnConflict;
        ::SendDlgItemMessageW(window, StylePolicy, CB_SETCURSEL, styleRow, 0);
        Add(L"STATIC", L"", SS_NOPREFIX, StyleWarning, {8, 117, 347, 133});
        Add(L"STATIC", L"", SS_NOPREFIX, Hint, {8, 133, 347, 155});
        Add(L"EDIT", L"", WS_TABSTOP | WS_HSCROLL | WS_VSCROLL | ES_AUTOHSCROLL | ES_AUTOVSCROLL |
            ES_MULTILINE | ES_WANTRETURN, Value, {8, 156, 347, 263}, WS_EX_CLIENTEDGE);
        ::SendDlgItemMessageW(window, Value, EM_LIMITTEXT, 0x7ffffff0, 0);
        Add(L"BUTTON", Tr(L"metadata_reset_field", L"Reset field"), WS_TABSTOP | BS_PUSHBUTTON, ResetField, {8, 269, 106, 285});
        Add(L"BUTTON", FbeLoadRuntimeStringByKey(L"fbe.messagebox.ok", L"OK").GetString(),
            WS_TABSTOP | BS_DEFPUSHBUTTON, IDOK, {211, 269, 277, 285});
        Add(L"BUTTON", Tr(L"cancel", L"Cancel"), WS_TABSTOP | BS_PUSHBUTTON, IDCANCEL, {281, 269, 347, 285});
        std::wstring warning;
        try { defaults = preview(options.annotation); }
        catch (const Error& error)
        {
            if (options.annotation == AnnotationMode::Primary) throw;
            warning = error.message;
            defaults = preview(AnnotationMode::Primary);
            options.annotation = AnnotationMode::Primary;
            ::SendDlgItemMessageW(window, Annotation, CB_SETCURSEL, 0, 0);
        }
        ShowField();
        if (!warning.empty()) ::SetDlgItemTextW(window, Hint, warning.c_str());
        ThemeManager::ApplyToWindow(window);
        if (testProbe) testProbe(*this);
    }

    void Command(WPARAM wParam)
    {
        const int id = LOWORD(wParam);
        if (id == IDCANCEL) { ::EndDialog(window, IDCANCEL); return; }
        if (id == IDOK)
        {
            if (cover.mode == CoverMode::External && !cover.external)
                throw Error{Tr(L"engine_cover_external_missing", L"Choose an external cover image.")};
            SaveField();
            deduplicate = ::IsDlgButtonChecked(window, Deduplicate) == BST_CHECKED;
            ::EndDialog(window, IDOK);
            return;
        }
        if (id == CoverFile) { ChooseCover(); return; }
        if (id == ResetField) { options.edits[selected].reset(); ShowField(); return; }
        if (HIWORD(wParam) != CBN_SELCHANGE ||
            (id != Field && id != Annotation && id != MainCover && id != OtherCovers && id != StylePolicy)) return;
        const auto value = ::SendDlgItemMessageW(window, id, CB_GETCURSEL, 0, 0);
        if (value < 0) return;
        try
        {
            SaveField();
            if (id == Field) selected = static_cast<size_t>(value);
            else if (id == Annotation)
            {
                const auto mode = static_cast<AnnotationMode>(value);
                defaults = preview(mode);
                options.annotation = mode;
            }
            else if (id == StylePolicy)
            {
                if (value >= 3)
                {
                    styles.policy = StylesheetPolicy::OtherBook;
                    styles.source = styleBooks[static_cast<size_t>(value) - 3].first;
                }
                else styles.policy = value == 1 ? StylesheetPolicy::Primary : value == 2 ?
                    StylesheetPolicy::Compatible : StylesheetPolicy::StopOnConflict;
            }
            else if (id == OtherCovers) cover.otherCovers = static_cast<OtherCoverMode>(value);
            else if (value >= 3)
            {
                cover.mode = CoverMode::OtherBook;
                cover.source = coverBooks[static_cast<size_t>(value) - 3].first;
            }
            else cover.mode = value == 1 ? CoverMode::None : value == 2 ? CoverMode::External : CoverMode::Primary;
            ShowField();
        }
        catch (...)
        {
            ::SendDlgItemMessageW(window, Field, CB_SETCURSEL, selected, 0);
            ::SendDlgItemMessageW(window, Annotation, CB_SETCURSEL, static_cast<WPARAM>(options.annotation), 0);
            ::SendDlgItemMessageW(window, MainCover, CB_SETCURSEL, CoverRow(), 0);
            ::SendDlgItemMessageW(window, OtherCovers, CB_SETCURSEL, static_cast<WPARAM>(cover.otherCovers), 0);
            ::SendDlgItemMessageW(window, StylePolicy, CB_SETCURSEL, StyleRow(), 0);
            throw;
        }
    }

    static INT_PTR CALLBACK Proc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
    {
        auto* self = reinterpret_cast<MetadataEditor*>(::GetWindowLongPtrW(hwnd, DWLP_USER));
        if (message == WM_INITDIALOG)
        {
            self = reinterpret_cast<MetadataEditor*>(lParam);
            self->window = hwnd;
            ::SetWindowLongPtrW(hwnd, DWLP_USER, reinterpret_cast<LONG_PTR>(self));
        }
        if (!self) return FALSE;
        try
        {
            if (message == WM_INITDIALOG) { self->Init(); return TRUE; }
            if (message == WM_COMMAND) { self->Command(wParam); return TRUE; }
            if (message == WM_CLOSE) { ::EndDialog(hwnd, IDCANCEL); return TRUE; }
        }
        catch (...)
        {
            std::wstring error;
            try { throw; }
            catch (const Error& details) { error = details.message; }
            catch (const _com_error& details) { error = ComError(details); }
            catch (...) { error = Tr(L"failed", L"The operation could not be completed."); }
            ThemeManager::MessageBox(hwnd, error.c_str(), Tr(L"metadata_editor", L"Result metadata").c_str(), MB_OK | MB_ICONWARNING);
            if (message == WM_INITDIALOG) ::EndDialog(hwnd, IDCANCEL);
        }
        return FALSE;
    }

public:
    MetadataEditor(MergeEditorOptions initial, std::vector<std::pair<size_t, std::wstring>> covers,
        std::vector<std::pair<size_t, std::wstring>> styleSources, std::function<MetadataValues(AnnotationMode)> getPreview)
        : options(std::move(initial.metadata)), cover(std::move(initial.cover)), styles(initial.styles),
          deduplicate(initial.deduplicate), coverBooks(std::move(covers)), styleBooks(std::move(styleSources)),
          preview(std::move(getPreview)) {}

    ~MetadataEditor() { if (font) ::DeleteObject(font); }

    bool Show(HWND owner, MergeEditorOptions& result)
    {
#pragma pack(push, 2)
        struct TemplateData
        {
            DLGTEMPLATE dialog;
            WORD menu = 0, windowClass = 0, caption = 0;
            WORD fontSize = 9;
            wchar_t fontName[13] = L"MS Shell Dlg";
        };
#pragma pack(pop)
        alignas(DWORD) TemplateData data = {};
        data.dialog.style = WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_SETFONT | DS_CENTER | DS_MODALFRAME;
        data.dialog.cx = 355;
        data.dialog.cy = 293;
        const auto response = ::DialogBoxIndirectParamW(_Module.GetResourceInstance(), &data.dialog, owner, Proc,
            reinterpret_cast<LPARAM>(this));
        if (response == -1) throw _com_error(HRESULT_FROM_WIN32(::GetLastError()));
        if (response != IDOK) return false;
        result = {std::move(options), std::move(cover), styles, deduplicate};
        return true;
    }

    static bool Test(HWND owner, const std::vector<const BookInfo*>& included)
    {
        MetadataEditor editor({}, {{1, L"Other book"}}, {{1, L"Other book"}}, [&](AnnotationMode mode) {
            return PreviewMergeMetadata(included, 0, mode);
        });
        bool readOnly = false, deduplicationDefaultOff = false, styleWarningShown = false;
        editor.testProbe = [&](MetadataEditor& probe) {
            ::SetDlgItemTextW(probe.window, Value, L"Dialog result");
            ::SendDlgItemMessageW(probe.window, Value, EM_SETMODIFY, TRUE, 0);
            ::SendDlgItemMessageW(probe.window, Field, CB_SETCURSEL, static_cast<WPARAM>(MetadataField::Annotation), 0);
            probe.Command(MAKEWPARAM(Field, CBN_SELCHANGE));
            ::SendDlgItemMessageW(probe.window, Annotation, CB_SETCURSEL, static_cast<WPARAM>(AnnotationMode::Contents), 0);
            probe.Command(MAKEWPARAM(Annotation, CBN_SELCHANGE));
            readOnly = (::GetWindowLongPtrW(probe.Control(Value), GWL_STYLE) & ES_READONLY) != 0 &&
                !::IsWindowEnabled(probe.Control(ResetField));
            ::SendDlgItemMessageW(probe.window, MainCover, CB_SETCURSEL, 3, 0);
            probe.Command(MAKEWPARAM(MainCover, CBN_SELCHANGE));
            ::SendDlgItemMessageW(probe.window, OtherCovers, CB_SETCURSEL, 1, 0);
            probe.Command(MAKEWPARAM(OtherCovers, CBN_SELCHANGE));
            deduplicationDefaultOff = ::IsDlgButtonChecked(probe.window, Deduplicate) == BST_UNCHECKED;
            ::CheckDlgButton(probe.window, Deduplicate, BST_CHECKED);
            ::SendDlgItemMessageW(probe.window, StylePolicy, CB_SETCURSEL, 3, 0);
            probe.Command(MAKEWPARAM(StylePolicy, CBN_SELCHANGE));
            styleWarningShown = ::GetWindowTextLengthW(probe.Control(StyleWarning)) > 0;
            probe.Command(IDOK);
        };
        MergeEditorOptions saved;
        return editor.Show(owner, saved) && deduplicationDefaultOff && saved.deduplicate && styleWarningShown &&
            saved.styles.policy == StylesheetPolicy::OtherBook && saved.styles.source == 1 &&
            readOnly && saved.metadata.annotation == AnnotationMode::Contents &&
            saved.cover.mode == CoverMode::OtherBook && saved.cover.source == 1 && saved.cover.otherCovers == OtherCoverMode::KeepBinary &&
            saved.metadata.edits[static_cast<size_t>(MetadataField::Title)] == L"Dialog result";
    }
};

struct Summary
{
    std::vector<std::wstring> files, warnings;
    std::vector<std::pair<std::wstring, std::wstring>> idChanges;
    std::wstring error;
    BinaryDeduplication deduplication;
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
        if (result.deduplication.requested) deduplication = std::move(result.deduplication);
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

    enum class Job { None, FolderScan, Analysis, PrepareExport, Export };
    Job job = Job::None;
    std::thread worker;
    std::atomic<bool> cancelled = false, done = false;
    std::atomic<size_t> step = 0;
    std::atomic<Phase> phase = Phase::Analyze;
    std::vector<std::wstring> progressNames;
    std::vector<BookInfo> analyzed;
    std::vector<SourceRevision> analyzedRevisions;
    std::vector<std::wstring> discovered, unreadable;
    std::vector<std::wstring> sourceScanWarnings;
    std::vector<Output> targets;
    Summary summary;
    std::vector<HWND> widgets;
    std::vector<RECT> controlRects;
    UINT dpi = 0;
    std::function<void(Dialog&)> sourceListProbe;
    MergeMetadataOptions metadataOptions;
    MergeCoverOptions coverOptions;
    MergeStylesheetOptions stylesheetOptions;
    bool deduplicateBinaries = false;
    std::pair<std::wstring, bool> coverSource;
    std::pair<std::wstring, bool> stylesheetSource;
    std::map<std::pair<std::wstring, bool>, MetadataLinks> metadataLinks;
    std::map<std::pair<std::wstring, bool>, MergeDraft> drafts;
    std::vector<OutlineRef> outlineRefs;
    std::vector<HTREEITEM> outlineBooks;
    std::vector<bool> omittedSplitSections, pickedSplitSections;
    std::map<size_t, std::wstring> splitGroups;
    bool rebuildingOutline = false;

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
    void PopulateSplitOutline(size_t preferred = NoSection);
    void EditSplitOutline();
    SplitPickMode CurrentSplitMode() const;
    size_t CurrentSplitDepth() const;
    bool IsSplitPicked(size_t section, SplitPickMode mode, size_t depth) const;
    bool SetSplitGroup(size_t section, const std::wstring& name);
    std::vector<SplitSelection> BuildSplitSelections() const;
    HTREEITEM InsertOutlineItem(HTREEITEM parent, std::wstring label, OutlineRef ref);
    void PopulateOutline(OutlineRef preferred);
    void SyncMergeDrafts();
    void SelectMetadata();
    OutlineRef SelectedOutline() const;
    void OutlineNotify(const NMHDR& notification);
    void EditOutline(int command);
    bool SetMergeGroup(OutlineRef ref, const std::wstring& input);
    bool CanMerge() const;
    bool CanEditMetadata() const;
    void EditResultMetadata();
    MergeMetadataOptions ResultMetadataOptions() const;
    MergeCoverOptions ResultCoverOptions() const;
    MergeStylesheetOptions ResultStylesheetOptions() const;
    size_t FindDraftSource(const std::pair<std::wstring, bool>& key) const;
    MergeLayout CurrentMergeLayout() const;
    MergePlan BuildMergePlan() const;
    std::wstring ChapterLayoutPreview() const;
    std::pair<std::wstring, bool> DraftKey(size_t index) const;
    MergeDraft& Draft(size_t index) { return drafts.at(DraftKey(index)); }
    const MergeDraft& Draft(size_t index) const { return drafts.at(DraftKey(index)); }
    void UpdateDetails();
    void UpdatePreview();
    void UpdateButtons();
    void ResetAnalysis(int selection);
    void AddSources(bool fromCurrent);
    bool AddPaths(const std::vector<std::wstring>& paths);
    void ChooseSourceFolder();
    void ScanSourceFolder(const std::wstring& root, bool recursive);
    void AddDroppedFiles(HDROP drop);
    void MoveBook(int delta);
    void SortSourceBooks();
    bool HaveSourceErrors() const;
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
        if (source.xml.empty()) return Leaf(source.path);
        const auto snapshot = Tr(L"current", L"Current book (snapshot)");
        return source.path.empty() ? snapshot : Leaf(source.path) + L" (" + snapshot + L")";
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
            case WM_NOTIFY:
                if (lParam) self->OutlineNotify(*reinterpret_cast<const NMHDR*>(lParam));
                break;
            case WM_TIMER: if (wParam == kPoll) { self->Poll(); return TRUE; } break;
            case WM_CLOSE: self->CancelOrClose(); return TRUE;
            case WM_DROPFILES: self->AddDroppedFiles(reinterpret_cast<HDROP>(wParam)); return TRUE;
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
    static bool TestSourceList(HWND owner, const std::wstring& folder, const std::wstring& invalid);
    static bool TestSplitSelection(HWND owner, const std::wstring& sourceXml);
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
    Button(L"add", L"Browse FB2…", AddFiles, 345, 20, split ? 105 : 54);
    Button(L"add_current", L"Use current book", AddCurrent, 345, 37, 105);
    if (!split)
    {
        Button(L"add_folder", L"Folder…", AddFolder, 401, 20, 49);
        Button(L"remove", L"Remove", Remove, 345, 54, 52);
        Button(L"clear_sources", L"Clear list", ClearBooks, 399, 54, 51);
        CreateControl(L"BUTTON", Tr(L"include_subfolders", L"Include subfolders"), WS_TABSTOP | BS_AUTOCHECKBOX,
            Recursive, 345, 71, 105, 13);
        Button(L"up", L"Move up", Up, 8, 88, 58);
        Button(L"down", L"Move down", Down, 69, 88, 65);
        Button(L"metadata", L"Use this book’s metadata", UseMetadata, 137, 88, 118);
        CreateControl(L"COMBOBOX", L"", WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST,
            SortField, 259, 88, 131, 90);
        for (const auto& label : {Tr(L"sort_filename", L"File name"), Tr(L"sort_title", L"Book title"),
            Tr(L"sort_author", L"Author"), Tr(L"sort_series", L"Series title"), Tr(L"sort_series_number", L"Series number")})
            ::SendDlgItemMessageW(window, SortField, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str()));
        ::SendDlgItemMessageW(window, SortField, CB_SETCURSEL, 0, 0);
        Button(L"sort_sources", L"Sort", SortBooks, 394, 88, 56);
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
    Label(split ? L"parts" : L"merge_outline", split ? L"Sections to export" : L"Merge structure",
        8, 152, 218);
    Label(L"preview", L"Output preview / report", 230, 152, 220);
    CreateControl(WC_TREEVIEWW, L"", WS_TABSTOP | TVS_HASBUTTONS | TVS_HASLINES | TVS_LINESATROOT | TVS_SHOWSELALWAYS,
        Sections, 8, 165, 215, 57, WS_EX_CLIENTEDGE);
    if (split)
    {
        constexpr DWORD choice = WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST;
        CreateControl(L"COMBOBOX", L"", choice, SplitModeField, 8, 225, 105, 88);
        for (const auto& label : {Tr(L"split_top", L"Top-level sections"), Tr(L"split_depth", L"By depth"),
            Tr(L"split_manual", L"Selected sections"), Tr(L"split_groups", L"Groups")})
            ::SendDlgItemMessageW(window, SplitModeField, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str()));
        ::SendDlgItemMessageW(window, SplitModeField, CB_SETCURSEL, 0, 0);
        CreateControl(L"COMBOBOX", L"", choice, SplitDepthField, 116, 225, 40, 90);
        Button(L"split_pick", L"Toggle", ToggleOutline, 159, 225, 64);
        CreateControl(L"COMBOBOX", L"", choice, SplitContextField, 230, 225, 220, 93);
        for (const auto& label : {Tr(L"split_parents", L"Keep parent context"), Tr(L"split_shells", L"Minimal parent sections"),
            Tr(L"split_parent_names", L"Parent titles in part name"), Tr(L"split_standalone", L"Standalone section")})
            ::SendDlgItemMessageW(window, SplitContextField, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str()));
        ::SendDlgItemMessageW(window, SplitContextField, CB_SETCURSEL, 0, 0);
    }
    else
    {
        Button(L"toggle_outline", L"Include / exclude", ToggleOutline, 8, 225, 76);
        Button(L"up", L"Move up", OutlineUp, 86, 225, 40);
        Button(L"down", L"Move down", OutlineDown, 128, 225, 41);
        Button(L"rename_wrapper", L"Rename…", RenameWrapper, 171, 225, 52);
        CreateControl(L"COMBOBOX", L"", WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST,
            MergeLayoutField, 230, 225, 220, 74);
        for (const auto& label : {Tr(L"layout_wrappers", L"One section per book"), Tr(L"layout_direct", L"Direct sections"),
            Tr(L"layout_custom", L"Custom groups")})
            ::SendDlgItemMessageW(window, MergeLayoutField, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str()));
        ::SendDlgItemMessageW(window, MergeLayoutField, CB_SETCURSEL, 0, 0);
    }
    CreateControl(L"EDIT", L"", ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | WS_VSCROLL | WS_TABSTOP,
        Preview, 230, 165, 220, 57, WS_EX_CLIENTEDGE);
    if (split)
    {
        Label(L"keep_links", L"Links to other parts prevent splitting.", 8, 244, 442);
    }
    else
    {
        Label(L"result_title", L"Result title (optional)", 8, 244, 155);
        CreateControl(L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL, ResultTitle, 167, 242, 180, 14, WS_EX_CLIENTEDGE);
        ::SendDlgItemMessageW(window, ResultTitle, EM_LIMITTEXT, 512, 0);
        Button(L"metadata_button", L"Metadata…", EditMetadata, 351, 241, 99);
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
    if (sourceListProbe)
    {
        sourceListProbe(*this);
        ::EndDialog(window, IDCANCEL);
    }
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
        if (i < books.size())
        {
            if (!books[i].title.empty()) label = books[i].title + L"  [" + label + L"]";
            if (!books[i].error.empty()) label = Tr(L"error", L"Error") + L" — " + label;
            else if (!books[i].warnings.empty()) label = Tr(L"warning", L"Warning") + L" — " + label;
        }
        if (!split && i == metadata) label = L"*  " + label;
        ::SendDlgItemMessageW(window, Books, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str()));
    }
    if (!sources.empty())
        ::SendDlgItemMessageW(window, Books, LB_SETCURSEL, static_cast<WPARAM>((std::max)(0, selection)), 0);
    UpdateDetails();
}

void Dialog::PopulateSections()
{
    if (!split)
    {
        const int selected = SelectedBook();
        PopulateOutline({selected < 0 ? NoSection : static_cast<size_t>(selected), NoSection});
        return;
    }
    const size_t count = ready ? books.front().outline.size() : 0;
    omittedSplitSections.assign(count, false);
    pickedSplitSections.assign(count, false);
    splitGroups.clear();
    const auto depth = CurrentSplitDepth();
    ::SendDlgItemMessageW(window, SplitDepthField, CB_RESETCONTENT, 0, 0);
    size_t deepest = 1;
    if (count)
    {
        for (const auto& section : books.front().outline) deepest = (std::max)(deepest, section.depth);
        for (size_t level = 1; level <= deepest; ++level)
        {
            const auto number = std::to_wstring(level);
            ::SendDlgItemMessageW(window, SplitDepthField, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(number.c_str()));
        }
        ::SendDlgItemMessageW(window, SplitDepthField, CB_SETCURSEL, (std::min)(depth, deepest) - 1, 0);
    }
    PopulateSplitOutline();
}

SplitPickMode Dialog::CurrentSplitMode() const
{
    const auto value = ::SendDlgItemMessageW(window, SplitModeField, CB_GETCURSEL, 0, 0);
    return value >= 0 ? static_cast<SplitPickMode>(value) : SplitPickMode::Top;
}

size_t Dialog::CurrentSplitDepth() const
{
    const auto value = ::SendDlgItemMessageW(window, SplitDepthField, CB_GETCURSEL, 0, 0);
    return value < 0 ? 1 : static_cast<size_t>(value) + 1;
}

bool Dialog::IsSplitPicked(size_t section, SplitPickMode mode, size_t depth) const
{
    if (mode == SplitPickMode::Manual) return pickedSplitSections[section];
    if (mode == SplitPickMode::Groups) return splitGroups.count(section) != 0;
    return books.front().outline[section].depth == depth && !omittedSplitSections[section];
}

HTREEITEM Dialog::InsertOutlineItem(HTREEITEM parent, std::wstring label, OutlineRef ref)
{
    outlineRefs.push_back(ref);
    TVINSERTSTRUCTW item{};
    item.hParent = parent;
    item.hInsertAfter = TVI_LAST;
    item.item.mask = TVIF_TEXT | TVIF_PARAM;
    item.item.pszText = label.data();
    item.item.lParam = static_cast<LPARAM>(outlineRefs.size());
    return TreeView_InsertItem(ControlWindow(Sections), &item);
}

void Dialog::PopulateSplitOutline(size_t preferred)
{
    const HWND tree = ControlWindow(Sections);
    rebuildingOutline = true;
    TreeView_DeleteAllItems(tree);
    outlineRefs.clear();
    if (!ready)
    {
        rebuildingOutline = false;
        return;
    }
    ::SendMessageW(tree, WM_SETREDRAW, FALSE, 0);
    const auto& book = books.front();
    const auto root = InsertOutlineItem(TVI_ROOT, book.title.empty() ? SourceName(sources.front()) : book.title, {});
    std::vector<HTREEITEM> nodes;
    nodes.reserve(book.outline.size());
    const auto mode = CurrentSplitMode();
    const size_t depth = mode == SplitPickMode::Top ? 1 : CurrentSplitDepth();
    const bool groups = mode == SplitPickMode::Groups;
    for (size_t index = 0; index < book.outline.size(); ++index)
    {
        const auto& section = book.outline[index];
        auto label = (IsSplitPicked(index, mode, depth) ? L"✓ " : L"– ") + section.title;
        if (groups)
        {
            const auto group = splitGroups.find(index);
            if (group != splitGroups.end()) label += L"  [" + group->second + L"]";
        }
        const auto parent = section.parent == NoSection ? root : nodes[section.parent];
        nodes.push_back(InsertOutlineItem(parent, std::move(label), {0, index}));
    }
    TreeView_Expand(tree, root, TVE_EXPAND);
    if (preferred < nodes.size())
    {
        TreeView_SelectItem(tree, nodes[preferred]);
        TreeView_EnsureVisible(tree, nodes[preferred]);
    }
    ::SendMessageW(tree, WM_SETREDRAW, TRUE, 0);
    ::InvalidateRect(tree, nullptr, TRUE);
    rebuildingOutline = false;
    UpdateDetails();
}

bool SplitSelectionsOverlap(const std::vector<SectionInfo>& outline, size_t left, size_t right)
{
    const auto descendant = [&](size_t child, size_t ancestor) {
        for (size_t current = outline[child].parent; current != NoSection; current = outline[current].parent)
            if (current == ancestor) return true;
        return false;
    };
    return descendant(left, right) || descendant(right, left);
}

bool Dialog::SetSplitGroup(size_t section, const std::wstring& name)
{
    if (name.empty()) {
        splitGroups.erase(section);
        return true;
    }
    for (const auto& entry : splitGroups)
        if (SplitSelectionsOverlap(books.front().outline, section, entry.first)) return false;
    splitGroups[section] = name;
    return true;
}

void Dialog::EditSplitOutline()
{
    const auto ref = SelectedOutline();
    if (ref.section == NoSection) return;
    const auto section = ref.section;
    const auto mode = CurrentSplitMode();
    const auto& outline = books.front().outline;
    if (mode == SplitPickMode::Groups)
    {
        const auto existing = splitGroups.find(section);
        CString name(existing == splitGroups.end() ? L"" : existing->second.c_str());
        const auto caption = Tr(L"split_groups", L"Groups");
        const auto prompt = Tr(L"split_group_prompt", L"Enter a group name. Leave empty to remove this section from its group.");
        if (AU::InputBoxOwned(name, caption.c_str(), prompt.c_str(), window) != IDYES) return;
        name.Trim();
        if (!SetSplitGroup(section, name.GetString()))
        {
            Notify(Tr(L"engine_split_overlap", L"Select each section once and avoid selecting a section with one of its descendants."));
            return;
        }
    }
    else if (mode == SplitPickMode::Manual)
    {
        const bool selected = !pickedSplitSections[section];
        if (selected)
            for (size_t other = 0; other < outline.size(); ++other)
                if (pickedSplitSections[other] && SplitSelectionsOverlap(outline, section, other)) pickedSplitSections[other] = false;
        pickedSplitSections[section] = selected;
    }
    else
    {
        const size_t depth = mode == SplitPickMode::Top ? 1 : CurrentSplitDepth();
        if (outline[section].depth != depth) return;
        omittedSplitSections[section] = !omittedSplitSections[section];
    }
    PopulateSplitOutline(section);
    UpdatePreview();
}

std::vector<SplitSelection> Dialog::BuildSplitSelections() const
{
    std::vector<SplitSelection> parts;
    if (!ready || HaveSourceErrors()) return parts;
    const auto mode = CurrentSplitMode();
    const size_t depth = mode == SplitPickMode::Top ? 1 : CurrentSplitDepth();
    const auto value = ::SendDlgItemMessageW(window, SplitContextField, CB_GETCURSEL, 0, 0);
    const auto context = value < 0 ? SplitContext::Parents : static_cast<SplitContext>(value);
    std::map<std::wstring, size_t> groupIndices;
    for (size_t section = 0; section < books.front().outline.size(); ++section)
    {
        if (!IsSplitPicked(section, mode, depth)) continue;
        if (mode == SplitPickMode::Groups)
        {
            const auto& name = splitGroups.at(section);
            auto [entry, inserted] = groupIndices.try_emplace(name, parts.size());
            if (inserted) parts.push_back({{}, context, name});
            parts[entry->second].sections.push_back(section);
        }
        else parts.push_back({{section}, context, {}});
    }
    return parts;
}

std::pair<std::wstring, bool> Dialog::DraftKey(size_t index) const
{
    return {sources[index].path, !sources[index].xml.empty()};
}

void Dialog::SyncMergeDrafts()
{
    if (split) return;
    for (size_t index = 0; index < books.size(); ++index)
    {
        auto [entry, inserted] = drafts.try_emplace(DraftKey(index));
        auto& draft = entry->second;
        const auto& sections = books[index].outline;
        if (!books[index].error.empty() ||
            (!inserted && draft.revision == revisions[index] && draft.selected.size() == sections.size()))
            continue;
        draft.revision = revisions[index];
        draft.selected.assign(sections.size(), true);
        draft.siblings.assign(sections.size() + 1, {});
        draft.groups.clear();
        for (size_t section = 0; section < sections.size(); ++section)
        {
            const auto parent = sections[section].parent;
            draft.siblings[parent == NoSection ? 0 : parent + 1].push_back(section);
        }
    }
    SelectMetadata();
}

void Dialog::SelectMetadata()
{
    if (metadata < books.size() && Draft(metadata).included && books[metadata].error.empty()) return;
    for (size_t index = 0; index < books.size(); ++index)
    {
        if (Draft(index).included && books[index].error.empty())
        {
            metadata = index;
            return;
        }
    }
}

OutlineRef Dialog::SelectedOutline() const
{
    if (!ready || rebuildingOutline) return {};
    const HWND tree = ControlWindow(Sections);
    TVITEMW item{};
    item.mask = TVIF_PARAM;
    item.hItem = TreeView_GetSelection(tree);
    if (!item.hItem || !TreeView_GetItem(tree, &item) || item.lParam <= 0 ||
        static_cast<size_t>(item.lParam) > outlineRefs.size()) return {};
    return outlineRefs[static_cast<size_t>(item.lParam) - 1];
}

void Dialog::PopulateOutline(OutlineRef preferred)
{
    const HWND tree = ControlWindow(Sections);
    rebuildingOutline = true;
    TreeView_DeleteAllItems(tree);
    outlineRefs.clear();
    outlineBooks.clear();
    if (!ready)
    {
        rebuildingOutline = false;
        return;
    }
    ::SendMessageW(tree, WM_SETREDRAW, FALSE, 0);
    const auto root = InsertOutlineItem(TVI_ROOT, Tr(L"merged_book", L"Merged book"), {});
    HTREEITEM target = root;
    size_t notes = 0;
    for (size_t index = 0; index < books.size(); ++index)
    {
        const auto& book = books[index];
        const auto& draft = Draft(index);
        const auto name = !draft.title.empty() ? draft.title : book.title.empty() ? SourceName(sources[index]) : book.title;
        const auto bookNode = InsertOutlineItem(root, (draft.included ? L"✓ " : L"– ") + name, {index, NoSection});
        outlineBooks.push_back(bookNode);
        if (preferred.book == index) target = bookNode;
        if (draft.included && book.error.empty()) notes += book.noteCount;
        if (!book.error.empty() || draft.siblings.empty()) continue;
        struct Entry { size_t section; HTREEITEM parent; bool ancestorsIncluded; };
        std::vector<Entry> pending;
        const auto enqueue = [&](size_t group, HTREEITEM parent, bool included) {
            const auto& children = draft.siblings[group];
            for (auto child = children.rbegin(); child != children.rend(); ++child)
                pending.push_back({*child, parent, included});
        };
        enqueue(0, bookNode, draft.included);
        while (!pending.empty())
        {
            const auto [section, parent, ancestorsIncluded] = pending.back();
            pending.pop_back();
            const bool enabled = ancestorsIncluded && draft.selected[section];
            const auto sectionNode = InsertOutlineItem(parent, (enabled ? L"✓ " : L"– ") + book.outline[section].title,
                {index, section});
            if (preferred.book == index && preferred.section == section) target = sectionNode;
            enqueue(section + 1, sectionNode, enabled);
        }
    }
    if (notes != 0)
        InsertOutlineItem(root, Tr(L"notes", L"Notes") + L" (" + std::to_wstring(notes) + L")", {});
    TreeView_Expand(tree, root, TVE_EXPAND);
    if (preferred.book < outlineBooks.size())
        TreeView_Expand(tree, outlineBooks[preferred.book], TVE_EXPAND);
    if (target) TreeView_SelectItem(tree, target);
    ::SendMessageW(tree, WM_SETREDRAW, TRUE, 0);
    ::InvalidateRect(tree, nullptr, TRUE);
    rebuildingOutline = false;
    UpdateDetails();
}

void Dialog::OutlineNotify(const NMHDR& notification)
{
    if (rebuildingOutline || job != Job::None || notification.idFrom != Sections) return;
    if (notification.code == TVN_SELCHANGEDW)
    {
        const auto ref = SelectedOutline();
        if (ref.book != NoSection)
            ::SendDlgItemMessageW(window, Books, LB_SETCURSEL, ref.book, 0);
        UpdateDetails();
        UpdateButtons();
    }
    else if (notification.code == TVN_KEYDOWN &&
        reinterpret_cast<const NMTVKEYDOWN&>(notification).wVKey == VK_SPACE)
    {
        ::PostMessageW(window, WM_COMMAND, ToggleOutline, 0);
    }
}

void Dialog::EditOutline(int command)
{
    const auto ref = SelectedOutline();
    if (ref.book == NoSection) return;
    auto& draft = Draft(ref.book);
    if (command == ToggleOutline)
    {
        if (ref.section == NoSection)
            draft.included = !draft.included;
        else
        {
            const auto& outline = books[ref.book].outline;
            bool effective = draft.included;
            for (size_t section = ref.section; effective && section != NoSection; section = outline[section].parent)
                effective = draft.selected[section];
            if (effective) draft.selected[ref.section] = false;
            else
            {
                draft.included = true;
                for (size_t section = ref.section; section != NoSection; section = outline[section].parent)
                    draft.selected[section] = true;
            }
        }
        SelectMetadata();
        PopulateBooks(static_cast<int>(ref.book));
    }
    else if (command == RenameWrapper)
    {
        if (!books[ref.book].error.empty()) return;
        const auto layout = CurrentMergeLayout();
        CString value;
        std::wstring caption, prompt;
        if (layout == MergeLayout::CustomGroups)
        {
            if (ref.section != NoSection && books[ref.book].outline[ref.section].parent != NoSection) return;
            const auto assigned = draft.groups.find(ref.section);
            if (assigned != draft.groups.end())
                for (const auto& level : assigned->second) {
                    if (!value.IsEmpty()) value += L" / ";
                    value += level.c_str();
                }
            caption = Tr(L"group_chapters", L"Group…");
            prompt = Tr(L"group_prompt", L"Enter a group path such as Part / Volume. Leave empty for the main body.");
        }
        else if (layout == MergeLayout::BookSections && ref.section == NoSection)
        {
            value = draft.title.empty() ? books[ref.book].title.c_str() : draft.title.c_str();
            caption = Tr(L"rename_wrapper", L"Rename…");
            prompt = Tr(L"wrapper_title", L"Title of this book’s section");
        }
        else return;
        if (AU::InputBoxOwned(value, caption.c_str(), prompt.c_str(), window) != IDYES) return;
        value.Trim();
        if (layout == MergeLayout::BookSections) draft.title = value.GetString();
        else if (!SetMergeGroup(ref, value.GetString())) { Notify(prompt); return; }
    }
    else if (ref.section == NoSection)
    {
        MoveBook(command == OutlineUp ? -1 : 1);
        return;
    }
    else
    {
        const auto parent = books[ref.book].outline[ref.section].parent;
        auto& siblings = draft.siblings[parent == NoSection ? 0 : parent + 1];
        const auto currentSection = std::find(siblings.begin(), siblings.end(), ref.section);
        if (currentSection == siblings.end()) return;
        const auto next = currentSection - siblings.begin() + (command == OutlineUp ? -1 : 1);
        if (next >= 0 && static_cast<size_t>(next) < siblings.size())
            std::iter_swap(currentSection, siblings.begin() + next);
    }
    PopulateOutline(ref);
    UpdatePreview();
}

bool Dialog::SetMergeGroup(OutlineRef ref, const std::wstring& input)
{
    std::vector<std::wstring> path;
    if (!input.empty())
    {
        size_t start = 0;
        for (;;)
        {
            const auto separator = input.find(L'/', start);
            CString level(input.substr(start, separator == std::wstring::npos ? separator : separator - start).c_str());
            level.Trim();
            if (level.IsEmpty()) return false;
            path.emplace_back(level.GetString());
            if (separator == std::wstring::npos) break;
            start = separator + 1;
        }
    }
    auto& draft = Draft(ref.book);
    const auto assign = [&](size_t section) {
        if (path.empty()) draft.groups.erase(section);
        else draft.groups[section] = path;
    };
    if (ref.section != NoSection) assign(ref.section);
    else for (const auto section : draft.siblings.front()) assign(section);
    return true;
}

bool Dialog::CanMerge() const
{
    if (!ready || books.size() < 2 || HaveSourceErrors()) return false;
    size_t included = 0;
    for (size_t index = 0; index < books.size(); ++index)
    {
        const auto& draft = Draft(index);
        if (!draft.included) continue;
        if (draft.siblings.empty() ||
            std::none_of(draft.siblings.front().begin(), draft.siblings.front().end(),
                [&](size_t section) { return draft.selected[section]; })) return false;
        ++included;
    }
    return included >= 2 && metadata < books.size() && Draft(metadata).included;
}

bool Dialog::CanEditMetadata() const
{
    return !split && ready && metadata < books.size() && Draft(metadata).included && !HaveSourceErrors();
}

void Dialog::EditResultMetadata()
{
    if (!CanEditMetadata()) return;
    std::vector<const BookInfo*> included;
    std::vector<std::pair<size_t, std::wstring>> coverBooks, styleBooks;
    size_t primary = 0;
    for (size_t index = 0; index < books.size(); ++index)
    {
        if (!Draft(index).included) continue;
        if (index == metadata) primary = included.size();
        included.push_back(&books[index]);
        if (index != metadata)
        {
            const auto file = SourceName(sources[index]);
            const auto label = books[index].title.empty() ? file : books[index].title + L" [" + file + L"]";
            styleBooks.emplace_back(index, label);
            if (books[index].hasCover) coverBooks.emplace_back(index, label);
        }
    }
    MergeEditorOptions initial{ResultMetadataOptions(), ResultCoverOptions(), ResultStylesheetOptions(), deduplicateBinaries};
    if (initial.styles.policy == StylesheetPolicy::OtherBook && initial.styles.source == metadata)
        initial.styles.policy = StylesheetPolicy::Primary;
    const auto titleField = static_cast<size_t>(MetadataField::Title);
    if (const auto title = Text(ResultTitle); !title.empty()) initial.metadata.edits[titleField] = title;
    else initial.metadata.edits[titleField].reset();
    MetadataEditor editor(std::move(initial), std::move(coverBooks), std::move(styleBooks), [&](AnnotationMode mode) {
        return PreviewMergeMetadata(included, primary, mode);
    });
    MergeEditorOptions saved;
    if (!editor.Show(window, saved)) return;
    coverOptions = std::move(saved.cover);
    stylesheetOptions = saved.styles;
    deduplicateBinaries = saved.deduplicate;
    if (coverOptions.mode == CoverMode::OtherBook) coverSource = DraftKey(coverOptions.source);
    if (stylesheetOptions.policy == StylesheetPolicy::OtherBook) stylesheetSource = DraftKey(stylesheetOptions.source);
    auto& annotation = saved.metadata.edits[static_cast<size_t>(MetadataField::Annotation)];
    auto& cover = saved.metadata.edits[static_cast<size_t>(MetadataField::Cover)];
    metadataLinks[DraftKey(metadata)] = {revisions[metadata], std::move(annotation), std::move(cover)};
    annotation.reset();
    cover.reset();
    metadataOptions = std::move(saved.metadata);
    Text(ResultTitle, metadataOptions.edits[titleField].value_or(L""));
    UpdatePreview();
}

MergeMetadataOptions Dialog::ResultMetadataOptions() const
{
    auto options = metadataOptions;
    if (metadata < books.size())
    {
        const auto source = metadataLinks.find(DraftKey(metadata));
        if (source != metadataLinks.end() && source->second.revision == revisions[metadata])
        {
            options.edits[static_cast<size_t>(MetadataField::Annotation)] = source->second.annotation;
            options.edits[static_cast<size_t>(MetadataField::Cover)] = source->second.cover;
        }
    }
    return options;
}

MergeCoverOptions Dialog::ResultCoverOptions() const
{
    auto options = coverOptions;
    if (options.mode == CoverMode::OtherBook) options.source = FindDraftSource(coverSource);
    return options;
}

MergeStylesheetOptions Dialog::ResultStylesheetOptions() const
{
    auto options = stylesheetOptions;
    if (options.policy == StylesheetPolicy::OtherBook) options.source = FindDraftSource(stylesheetSource);
    return options;
}

size_t Dialog::FindDraftSource(const std::pair<std::wstring, bool>& key) const
{
    for (size_t index = 0; index < sources.size(); ++index)
        if (DraftKey(index) == key) return index;
    return NoSection;
}

MergeLayout Dialog::CurrentMergeLayout() const
{
    const auto value = ::SendDlgItemMessageW(window, MergeLayoutField, CB_GETCURSEL, 0, 0);
    return value == 2 ? MergeLayout::CustomGroups : value == 1 ? MergeLayout::DirectSections : MergeLayout::BookSections;
}

MergePlan Dialog::BuildMergePlan() const
{
    MergePlan plan;
    plan.layout = CurrentMergeLayout();
    for (size_t index = 0; index < books.size(); ++index)
    {
        const auto& draft = Draft(index);
        if (!draft.included) continue;
        MergeBookSelection selected{index, draft.title, {}, {}};
        std::vector<size_t> pending;
        const auto enqueue = [&](size_t group) {
            const auto& children = draft.siblings[group];
            pending.insert(pending.end(), children.rbegin(), children.rend());
        };
        enqueue(0);
        while (!pending.empty())
        {
            const size_t section = pending.back();
            pending.pop_back();
            if (!draft.selected[section]) continue;
            selected.sections.push_back(section);
            if (plan.layout == MergeLayout::CustomGroups)
            {
                const auto group = draft.groups.find(section);
                if (group != draft.groups.end()) selected.groups.push_back(*group);
            }
            enqueue(section + 1);
        }
        plan.books.push_back(std::move(selected));
    }
    return plan;
}

std::wstring Dialog::ChapterLayoutPreview() const
{
    if (split || !CanMerge() || CurrentMergeLayout() == MergeLayout::BookSections) return {};
    struct Entry { std::wstring title; std::vector<size_t> children; };
    std::vector<Entry> entries(1);
    std::map<std::vector<std::wstring>, size_t> groups;
    const auto add = [&](size_t parent, const std::wstring& label) {
        const auto node = entries.size();
        entries[parent].children.push_back(node);
        entries.push_back({label, {}});
        return node;
    };
    for (const auto& book : BuildMergePlan().books)
    {
        const auto& outline = books[book.source].outline;
        std::map<size_t, size_t> positions;
        size_t group = 0;
        for (const auto section : book.sections)
        {
            size_t parent = 0;
            if (outline[section].parent != NoSection) parent = positions.at(outline[section].parent);
            else if (group < book.groups.size() && book.groups[group].first == section)
            {
                std::vector<std::wstring> prefix;
                const auto& path = book.groups[group].second;
                ++group;
                for (const auto& label : path)
                {
                    prefix.push_back(label);
                    auto [existing, inserted] = groups.try_emplace(prefix, 0);
                    if (inserted) existing->second = add(parent, label);
                    parent = existing->second;
                }
            }
            positions.emplace(section, add(parent, outline[section].title));
        }
    }
    std::wstring result = Tr(L"layout_front_matter", L"Original body headers are kept in separate sections.") + L"\r\n";
    std::vector<std::pair<size_t, size_t>> pending;
    const auto pushChildren = [&](size_t parent, size_t depth) {
        for (auto it = entries[parent].children.rbegin(); it != entries[parent].children.rend(); ++it)
            pending.emplace_back(*it, depth);
    };
    pushChildren(0, 0);
    while (!pending.empty())
    {
        const auto [node, depth] = pending.back();
        pending.pop_back();
        result += std::wstring(depth * 2, L' ') + entries[node].title + L"\r\n";
        pushChildren(node, depth + 1);
    }
    return result;
}

void Dialog::UpdateDetails()
{
    const int index = SelectedBook();
    if (index < 0)
    {
        Text(Details, L"");
        return;
    }
    const size_t selected = static_cast<size_t>(index);
    std::wstring details = SourceName(sources[selected]);
    if (selected >= books.size())
    {
        Text(Details, details);
        return;
    }
    const auto& book = books[selected];
    if (!book.error.empty())
    {
        Text(Details, details + L"\r\n" + Tr(L"error", L"Error") + L" — " + book.error);
        return;
    }
    details += L"\r\n" + book.title + L"\r\n" + book.author + L"    " +
        Tr(L"language", L"Language") + L" " + book.language + L"\r\n";
    if (!book.series.empty())
        details += Tr(L"sort_series", L"Series title") + L" " + book.series +
            (book.seriesNumber.empty() ? L"" : L" · " + book.seriesNumber) + L"\r\n";
    details += Tr(L"section_count", L"Sections") + L" " + std::to_wstring(book.sectionCount) + L"    " +
        Tr(L"notes", L"Notes") + L" " + std::to_wstring(book.noteCount) + L"    " +
        Tr(L"images", L"Images") + L" " + std::to_wstring(book.imageCount) + L"    " +
        Tr(L"bytes", L"Bytes") + L" " + std::to_wstring(book.size);
    if (!split && static_cast<size_t>(index) == metadata)
        details += L"\r\n" + Tr(L"metadata_source", L"Metadata source");
    const auto outline = SelectedOutline();
    if (outline.book == selected && outline.section < book.outline.size())
    {
        const auto& entry = book.outline[outline.section];
        details += L"\r\n\r\n" + entry.title;
        if (!entry.id.empty()) details += L" (#" + entry.id + L")";
        const auto appendLinks = [&](const std::wstring& label, const std::vector<std::wstring>& targets) {
            if (targets.empty()) return;
            details += L"\r\n" + label;
            for (const auto& target : targets) details += L" #" + target;
        };
        appendLinks(Tr(L"notes", L"Notes"), entry.notes);
        appendLinks(Tr(L"images", L"Images"), entry.images);
        for (const auto& warning : entry.warnings) details += L"\r\n" + warning;
        if (!split)
        {
            const auto& draft = Draft(selected);
            for (const auto target : entry.linkedSections)
            {
                size_t ancestor = target;
                while (ancestor != NoSection && draft.selected[ancestor])
                    ancestor = book.outline[ancestor].parent;
                if (ancestor != NoSection)
                    details += L"\r\n" + Tr(L"excluded_outline_target", L"Link to an excluded section") +
                        L" — " + book.outline[target].title;
            }
        }
    }
    else
        for (const auto& warning : book.warnings) details += L"\r\n" + warning;
    Text(Details, details);
}

void Dialog::UpdateButtons()
{
    const bool idle = job == Job::None;
    ::DragAcceptFiles(window, idle);
    const int selected = SelectedBook();
    const bool haveSelection = selected >= 0;
    Enable(AddFiles, idle);
    Enable(AddFolder, idle);
    Enable(Recursive, idle);
    Enable(ClearBooks, idle && !sources.empty());
    Enable(SortField, idle && sources.size() > 1);
    Enable(SortBooks, idle && sources.size() > 1 &&
        (ready || ::SendDlgItemMessageW(window, SortField, CB_GETCURSEL, 0, 0) == 0));
    Enable(AddCurrent, idle && !current.xml.empty());
    Enable(Books, idle && !sources.empty());
    Enable(Remove, idle && haveSelection);
    Enable(Up, idle && selected > 0);
    Enable(Down, idle && haveSelection && static_cast<size_t>(selected + 1) < sources.size());
    Enable(UseMetadata, idle && haveSelection && static_cast<size_t>(selected) != metadata &&
        (!ready || (!split && Draft(static_cast<size_t>(selected)).included && books[static_cast<size_t>(selected)].error.empty())));
    Enable(Sections, idle && ready);
    const auto outline = SelectedOutline();
    const bool haveOutline = idle && outline.book != NoSection;
    const auto splitMode = CurrentSplitMode();
    if (split)
    {
        const size_t depth = splitMode == SplitPickMode::Top ? 1 : CurrentSplitDepth();
        const bool eligible = haveOutline && outline.section != NoSection &&
            (splitMode == SplitPickMode::Groups || splitMode == SplitPickMode::Manual ||
             books.front().outline[outline.section].depth == depth);
        Text(ToggleOutline, splitMode == SplitPickMode::Groups ? Tr(L"group_chapters", L"Group…") : Tr(L"split_pick", L"Toggle"));
        Enable(ToggleOutline, eligible);
        Enable(SplitModeField, idle && ready);
        Enable(SplitDepthField, idle && ready && splitMode == SplitPickMode::Depth);
        Enable(SplitContextField, idle && ready);
    }
    else Enable(ToggleOutline, haveOutline);
    Enable(OutlineUp, haveOutline && !split);
    Enable(OutlineDown, haveOutline && !split);
    Enable(MergeLayoutField, idle && !split);
    const auto layout = CurrentMergeLayout();
    const bool custom = layout == MergeLayout::CustomGroups;
    if (!split) Text(RenameWrapper, custom ? Tr(L"group_chapters", L"Group…") : Tr(L"rename_wrapper", L"Rename…"));
    Enable(RenameWrapper, haveOutline && books[outline.book].error.empty() &&
        ((layout == MergeLayout::BookSections && outline.section == NoSection) ||
         (custom && (outline.section == NoSection || books[outline.book].outline[outline.section].parent == NoSection))));
    Enable(Template, idle);
    Enable(Destination, idle);
    Enable(ResultTitle, idle && !split);
    Enable(EditMetadata, idle && CanEditMetadata());
    Enable(Browse, idle);
    Enable(ProfileName, idle && profilesValid);
    Enable(LoadProfile, idle && profilesValid);
    Enable(SaveProfile, idle && profilesValid);
    Enable(AnalyzeButton, idle && !sources.empty());
    const bool canExport = split ? !BuildSplitSelections().empty() : CanMerge();
    Enable(RunButton, idle && canExport);
    Enable(ReportButton, idle && !report.empty());
    Enable(OpenButton, idle && !published.empty());
    Text(IDCANCEL, idle ? Tr(L"close", L"Close") : Tr(L"cancel", L"Cancel"));
    Enable(IDCANCEL, idle || !cancelled);
}

std::vector<Output> Dialog::Plan() const
{
    std::vector<Output> outputs;
    if (!ready || (split ? HaveSourceErrors() : !CanMerge())) return outputs;
    const std::wstring destination = Text(Destination);
    if (!split)
    {
        if (!destination.empty()) outputs.push_back({destination, false, {}});
        return outputs;
    }
    std::wstring pattern = Text(Template);
    if (pattern.empty()) pattern = kDefaultPattern;
    OutputNames names;
    const auto mode = CurrentSplitMode();
    size_t originalOrdinal = 0, cursor = 0;
    for (auto& part : BuildSplitSelections())
    {
        size_t number = outputs.size();
        if (mode == SplitPickMode::Top || mode == SplitPickMode::Depth)
        {
            const size_t depth = mode == SplitPickMode::Top ? 1 : CurrentSplitDepth();
            while (cursor <= part.sections.front())
                if (books.front().outline[cursor++].depth == depth) ++originalOrdinal;
            number = originalOrdinal - 1;
        }
        const auto stem = ExpandName(pattern, number, SplitTitle(books.front(), part));
        outputs.push_back({Join(destination, UniqueFileName(stem, names)), false, std::move(part)});
    }
    return outputs;
}

void Dialog::UpdatePreview()
{
    std::wstring preview;
    for (const auto& output : Plan())
    {
        preview += Leaf(output.path) + L"\r\n";
        if (split && CurrentSplitMode() == SplitPickMode::Groups)
            for (const auto section : output.splitSelection.sections)
                preview += L"  " + books.front().outline[section].title + L"\r\n";
    }
    preview += ChapterLayoutPreview();
    for (const auto& warning : sourceScanWarnings) preview += warning + L"\r\n";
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
        AddPaths(result.paths);
        return;
    }
    ResetAnalysis(static_cast<int>(sources.size()) - 1);
    StartAnalysis();
}

bool Dialog::AddPaths(const std::vector<std::wstring>& paths)
{
    std::set<std::wstring, FileNameLess> known;
    if (!split)
        for (const auto& source : sources)
            if (source.xml.empty()) known.insert(source.path);
    std::vector<Source> incoming;
    for (const auto& path : paths)
    {
        if (!IsFb2Path(path)) continue;
        const auto attributes = ::GetFileAttributesW(path.c_str());
        if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
        if (known.insert(path).second) incoming.push_back({path, {}});
        if (split && !incoming.empty()) break;
    }
    if (incoming.empty()) return false;
    sources.reserve((split ? 0 : sources.size()) + incoming.size());
    if (split) sources.clear();
    for (auto& source : incoming) sources.push_back(std::move(source));
    ResetAnalysis(static_cast<int>(sources.size()) - 1);
    StartAnalysis();
    return true;
}

void Dialog::ChooseSourceFolder()
{
    ModernFileDialog::Request request;
    request.pathMustExist = true;
    request.pickFolders = true;
    const auto selected = ModernFileDialog::Show(window, request);
    if (selected.outcome == ModernFileDialog::Outcome::Failed) throw _com_error(selected.error);
    if (selected.outcome != ModernFileDialog::Outcome::Accepted) return;
    ScanSourceFolder(selected.paths.front(), ::IsDlgButtonChecked(window, Recursive) == BST_CHECKED);
}

void Dialog::ScanSourceFolder(const std::wstring& root, bool recursive)
{
    discovered.clear();
    unreadable.clear();
    progressNames = {root};
    phase = Phase::Scan;
    StartJob(Job::FolderScan, [this, root, recursive](const Cancel& cancel) {
        DiscoverFb2Files(root, recursive, cancel, discovered, unreadable);
    });
}

void Dialog::AddDroppedFiles(HDROP drop)
{
    std::unique_ptr<std::remove_pointer_t<HDROP>, decltype(&::DragFinish)> owned(drop, &::DragFinish);
    if (job != Job::None) return;
    const UINT count = ::DragQueryFileW(drop, UINT_MAX, nullptr, 0);
    std::vector<std::wstring> paths;
    for (UINT index = 0; index < count; ++index)
    {
        const UINT length = ::DragQueryFileW(drop, index, nullptr, 0);
        if (!length) continue;
        std::wstring path(static_cast<size_t>(length) + 1, L'\0');
        if (::DragQueryFileW(drop, index, path.data(), length + 1) != length) continue;
        path.resize(length);
        paths.push_back(std::move(path));
    }
    if (!AddPaths(paths)) Text(Status, Tr(L"no_new_sources", L"No new FB2 files were found."));
}

bool Dialog::HaveSourceErrors() const
{
    for (size_t index = 0; index < books.size(); ++index)
        if (!books[index].error.empty() && (split || Draft(index).included)) return true;
    return false;
}

void Dialog::SortSourceBooks()
{
    if (sources.size() < 2) return;
    const auto selection = ::SendDlgItemMessageW(window, SortField, CB_GETCURSEL, 0, 0);
    if (selection < 0 || (!ready && selection != 0)) return;
    const auto by = static_cast<BookSort>(selection);
    std::vector<std::wstring> keys;
    keys.reserve(sources.size());
    for (size_t index = 0; index < sources.size(); ++index)
    {
        switch (by)
        {
        case BookSort::FileName: keys.push_back(sources[index].path.empty() ? SourceName(sources[index]) : Leaf(sources[index].path)); break;
        case BookSort::Title: keys.push_back(books[index].title); break;
        case BookSort::Author: keys.push_back(books[index].author); break;
        case BookSort::Series: keys.push_back(books[index].series); break;
        case BookSort::SeriesNumber: keys.push_back(books[index].seriesNumber); break;
        }
    }
    std::vector<size_t> order(sources.size());
    std::iota(order.begin(), order.end(), size_t{0});
    std::stable_sort(order.begin(), order.end(), [&](size_t left, size_t right) {
        if (by == BookSort::SeriesNumber) return SeriesInteger(keys[left]) < SeriesInteger(keys[right]);
        return BookTextLess(keys[left], keys[right]);
    });
    const int selected = SelectedBook();
    int nextSelection = -1;
    for (size_t index = 0; index < order.size(); ++index)
        if (static_cast<int>(order[index]) == selected) nextSelection = static_cast<int>(index);
    std::vector<size_t> positions(order.size());
    for (size_t index = 0; index < order.size(); ++index) positions[order[index]] = index;
    metadata = positions[metadata];
    for (size_t index = 0; index < positions.size(); ++index)
    {
        while (positions[index] != index)
        {
            const size_t target = positions[index];
            std::swap(sources[index], sources[target]);
            if (ready)
            {
                std::swap(books[index], books[target]);
                std::swap(revisions[index], revisions[target]);
            }
            std::swap(positions[index], positions[target]);
        }
    }
    PopulateBooks(nextSelection);
    PopulateSections();
    UpdatePreview();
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
            BookInfo book;
            SourceRevision revision;
            try
            {
                const SourceGuard source(sources[i]);
                book = Analyze(sources[i], cancel);
                revision = source.revision;
            }
            catch (const Error& error)
            {
                book.error = error.message;
            }
            catch (const _com_error& error)
            {
                book.error = ComError(error);
            }
            if (cancel()) return;
            analyzed.push_back(std::move(book));
            analyzedRevisions.push_back(revision);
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
    const auto chosenCover = ResultCoverOptions();
    const std::wstring coverPath = !split && chosenCover.mode == CoverMode::External && chosenCover.external ?
        chosenCover.external->path : L"";
    targets = std::move(outputs);
    phase = Phase::CheckTargets;
    StartJob(Job::PrepareExport, [this, folder, missingFolder, coverPath](const Cancel& cancel) {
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
                CheckOutputTarget(output.path, sources, output.overwrite, coverPath);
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
    auto mergePlan = split ? MergePlan{} : BuildMergePlan();
    if (!split)
    {
        mergePlan.metadata = ResultMetadataOptions();
        mergePlan.cover = ResultCoverOptions();
        mergePlan.styles = ResultStylesheetOptions();
        mergePlan.deduplicateBinaries = deduplicateBinaries;
        mergePlan.metadata.edits[static_cast<size_t>(MetadataField::Title)].reset();
    }
    phase = Phase::Build;
    StartJob(Job::Export, [this, outputs = std::move(targets), changed, titleOverride, mergePlan = std::move(mergePlan)](const Cancel& cancel) mutable {
        summary.plannedFiles = outputs.size();
        std::vector<std::unique_ptr<SourceGuard>> inputGuards;
        inputGuards.reserve(sources.size());
        for (size_t index = 0; index < (split ? sources.size() : mergePlan.books.size()); ++index)
        {
            const size_t i = split ? index : mergePlan.books[index].source;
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
                if (!split) part = Merge(sources, metadata, cancel, titleOverride, &mergePlan);
                else part = Split(sources.front(), output.splitSelection, cancel);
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
    const auto line = [](const std::wstring& label, uint64_t count) {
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
    if (summary.deduplication.requested)
    {
        result += line(Tr(L"dedup_count", L"Duplicate attachments removed"), summary.deduplication.removed);
        result += line(Tr(L"dedup_bytes", L"Base64 payload bytes saved"), summary.deduplication.base64Bytes);
        for (const auto& [before, after] : summary.deduplication.aliases) result += before + L" → " + after + L"\r\n";
    }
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
            case Phase::Scan: status = Tr(L"scanning_folder", L"Scanning folder"); break;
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
    if (finished == Job::FolderScan)
    {
        if (success)
        {
            const auto message = Tr(L"source_unreadable", L"Could not read");
            sourceScanWarnings.clear();
            for (const auto& path : unreadable) sourceScanWarnings.push_back(message + L" — " + path);
            if (AddPaths(discovered)) return;
        }
        Text(Status, cancelled ? Tr(L"cancelled", L"Operation cancelled.") :
            !success ? summary.error : Tr(L"no_new_sources", L"No new FB2 files were found."));
        UpdatePreview();
        return;
    }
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
            SyncMergeDrafts();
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
        finished == Job::Analysis ? (HaveSourceErrors() ?
            Tr(L"analysis_source_errors", L"Analysis complete. Review the sources marked with errors.") :
            Tr(L"analysis_done", L"Analysis complete.")) : Tr(L"finished", L"FB2 files created.");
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
    case AddFolder: ChooseSourceFolder(); break;
    case AddCurrent: AddSources(true); break;
    case ClearBooks:
        sources.clear();
        drafts.clear();
        metadataLinks.clear();
        sourceScanWarnings.clear();
        metadata = 0;
        ResetAnalysis(-1);
        break;
    case SortField: if (notification == CBN_SELCHANGE) UpdateButtons(); break;
    case SortBooks: SortSourceBooks(); break;
    case MergeLayoutField: if (notification == CBN_SELCHANGE) UpdatePreview(); break;
    case EditMetadata: EditResultMetadata(); break;
    case ToggleOutline: case OutlineUp: case OutlineDown: case RenameWrapper:
        if (split && id == ToggleOutline) EditSplitOutline();
        else if (!split) EditOutline(id);
        break;
    case Remove:
    {
        const int selected = SelectedBook();
        if (selected < 0) break;
        const size_t index = static_cast<size_t>(selected);
        drafts.erase(DraftKey(index));
        metadataLinks.erase(DraftKey(index));
        sources.erase(sources.begin() + selected);
        if (index == metadata) metadata = 0;
        else if (index < metadata) --metadata;
        const int newSelection = (std::min)(selected, static_cast<int>(sources.size()) - 1);
        if (ready)
        {
            books.erase(books.begin() + selected);
            revisions.erase(revisions.begin() + selected);
            ready = !books.empty();
            if (ready && !split) SelectMetadata();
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
        if (SelectedBook() >= 0 && ::IsWindowEnabled(ControlWindow(UseMetadata)))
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
            const int selected = SelectedBook();
            if (!split && ready && selected >= 0 && static_cast<size_t>(selected) < outlineBooks.size())
                TreeView_SelectItem(ControlWindow(Sections), outlineBooks[static_cast<size_t>(selected)]);
            UpdateButtons();
        }
        break;
    case SplitModeField: case SplitDepthField: case SplitContextField:
        if (split && notification == CBN_SELCHANGE)
        {
            PopulateSplitOutline(SelectedOutline().section);
            UpdatePreview();
        }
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

bool Dialog::TestSourceList(HWND owner, const std::wstring& folder, const std::wstring& invalid)
{
    bool passed = false;
    Dialog dialog(false, {}, {}, {});
    dialog.sourceListProbe = [&](Dialog& probe) {
        const auto settle = [&] {
            const auto deadline = ::GetTickCount64() + 15000;
            while (probe.job != Job::None && ::GetTickCount64() < deadline)
            {
                probe.Poll();
                ::Sleep(10);
            }
            return probe.job == Job::None && probe.ready;
        };
        probe.ScanSourceFolder(folder, false);
        if (!settle() || probe.books.size() != 1 || probe.books.front().title != L"Second") return;
        probe.ScanSourceFolder(folder, true);
        if (!settle() || probe.books.size() != 2 || probe.books.back().title != L"First" ||
            probe.books.back().series != L"Example" || probe.books.back().seriesNumber != L"2") return;

        ::SendDlgItemMessageW(probe.window, SortField, CB_SETCURSEL, static_cast<WPARAM>(BookSort::SeriesNumber), 0);
        if (probe.books.front().title != L"Second") return;
        probe.OnCommand(SortBooks);
        if (probe.books.front().title != L"First" || probe.metadata != 1 || probe.SelectedBook() != 0) return;
        probe.OnCommand(Down);
        if (probe.books.front().title != L"Second" || probe.metadata != 0 || probe.SelectedBook() != 1) return;
        for (const auto field : {BookSort::FileName, BookSort::Title, BookSort::Author, BookSort::Series})
        {
            ::SendDlgItemMessageW(probe.window, SortField, CB_SETCURSEL, static_cast<WPARAM>(field), 0);
            probe.OnCommand(SortBooks);
            const bool firstIsMetadata = field == BookSort::Series;
            if (probe.books.front().title != (firstIsMetadata ? L"Second" : L"First") ||
                probe.metadata != (firstIsMetadata ? 0u : 1u)) return;
        }

        const HGLOBAL payload = ::GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT,
            sizeof(DROPFILES) + (invalid.size() + 2) * sizeof(wchar_t));
        if (!payload) return;
        auto* drop = static_cast<DROPFILES*>(::GlobalLock(payload));
        if (!drop)
        {
            ::GlobalFree(payload);
            return;
        }
        drop->pFiles = sizeof(DROPFILES);
        drop->fWide = TRUE;
        std::copy(invalid.begin(), invalid.end(), reinterpret_cast<wchar_t*>(drop + 1));
        ::GlobalUnlock(payload);
        ::SendMessageW(probe.window, WM_DROPFILES, reinterpret_cast<WPARAM>(payload), 0);
        if (!settle() || probe.books.size() != 3 || probe.books.front().title != L"Second" ||
            probe.books[1].title != L"First" || probe.books.back().error.empty() ||
            ::IsWindowEnabled(probe.ControlWindow(RunButton))) return;
        const auto tree = probe.ControlWindow(Sections);
        TreeView_SelectItem(tree, probe.outlineBooks[2]);
        probe.OnCommand(ToggleOutline);
        if (!::IsWindowEnabled(probe.ControlWindow(RunButton)) || probe.BuildMergePlan().books.size() != 2) return;
        probe.OnCommand(ToggleOutline);
        if (::IsWindowEnabled(probe.ControlWindow(RunButton))) return;
        probe.OnCommand(Remove);
        if (probe.books.size() != 2 || !::IsWindowEnabled(probe.ControlWindow(RunButton))) return;
        const auto firstChapter = TreeView_GetChild(tree, probe.outlineBooks[1]);
        const auto secondChapter = TreeView_GetNextSibling(tree, firstChapter);
        const auto nested = TreeView_GetChild(tree, secondChapter);
        const auto lastNested = TreeView_GetNextSibling(tree, nested);
        if (!lastNested) return;
        TreeView_SelectItem(tree, lastNested);
        probe.OnCommand(OutlineUp);
        const auto reordered = probe.BuildMergePlan();
        if (reordered.books[1].sections != std::vector<size_t>{0, 1, 3, 2}) return;
        probe.OnCommand(ToggleOutline);
        if (probe.BuildMergePlan().books[1].sections != std::vector<size_t>{0, 1, 2}) return;
        ::SendDlgItemMessageW(probe.window, MergeLayoutField, CB_SETCURSEL, 1, 0);
        if (probe.BuildMergePlan().layout != MergeLayout::DirectSections ||
            probe.ChapterLayoutPreview().find(L"Chapter two") == std::wstring::npos) return;
        ::SendDlgItemMessageW(probe.window, MergeLayoutField, CB_SETCURSEL, 2, 0);
        if (!probe.SetMergeGroup({1, 1}, L" Part / Volume ") || probe.SetMergeGroup({1, 1}, L"Part//Volume")) return;
        const auto grouped = probe.BuildMergePlan();
        if (grouped.layout != MergeLayout::CustomGroups || grouped.books[1].groups.size() != 1 ||
            grouped.books[1].groups.front().second != std::vector<std::wstring>{L"Part", L"Volume"} ||
            probe.ChapterLayoutPreview().find(L"Part\r\n  Volume\r\n    Chapter two") == std::wstring::npos) return;
        if (!probe.SetMergeGroup({1, NoSection}, L"") || !probe.BuildMergePlan().books[1].groups.empty()) return;
        if (!probe.CanEditMetadata() || !MetadataEditor::Test(probe.window, {&probe.books[0], &probe.books[1]})) return;
        probe.OnCommand(ClearBooks);
        passed = probe.sources.empty() && probe.books.empty() &&
            ::SendDlgItemMessageW(probe.window, Books, LB_GETCOUNT, 0, 0) == 0;
    };
    dialog.Show(owner);
    return passed;
}

bool Dialog::TestSplitSelection(HWND owner, const std::wstring& sourceXml)
{
    bool passed = false;
    Dialog dialog(true, {{}, sourceXml}, {}, {});
    dialog.sourceListProbe = [&](Dialog& probe) {
        const auto deadline = ::GetTickCount64() + 15000;
        while (probe.job != Job::None && ::GetTickCount64() < deadline)
        {
            probe.Poll();
            ::Sleep(10);
        }
        if (!probe.ready || probe.books.front().outline.size() != 4 || probe.Plan().size() != 2) return;
        const auto choose = [&](int control, WPARAM value) {
            ::SendDlgItemMessageW(probe.window, control, CB_SETCURSEL, value, 0);
            probe.OnCommand(MAKEWPARAM(control, CBN_SELCHANGE));
        };
        choose(SplitModeField, static_cast<WPARAM>(SplitPickMode::Depth));
        choose(SplitDepthField, 1);
        choose(SplitContextField, static_cast<WPARAM>(SplitContext::NamesOnly));
        const auto byDepth = probe.Plan();
        if (byDepth.size() != 2 || byDepth[0].splitSelection.sections != std::vector<size_t>{2} ||
            byDepth[1].splitSelection.sections != std::vector<size_t>{3} ||
            byDepth[0].path.find(L"Chapter two") == std::wstring::npos) return;

        choose(SplitModeField, static_cast<WPARAM>(SplitPickMode::Manual));
        const auto tree = probe.ControlWindow(Sections);
        const auto first = TreeView_GetChild(tree, TreeView_GetRoot(tree));
        const auto parent = TreeView_GetNextSibling(tree, first);
        const auto child = TreeView_GetChild(tree, parent);
        if (!child) return;
        TreeView_Expand(tree, parent, TVE_EXPAND);
        TreeView_SelectItem(tree, child);
        probe.OnCommand(ToggleOutline);
        const auto manual = probe.Plan();
        if (manual.size() != 1 || manual.front().splitSelection.sections != std::vector<size_t>{2}) return;

        choose(SplitModeField, static_cast<WPARAM>(SplitPickMode::Groups));
        if (!probe.SetSplitGroup(2, L"Nested group") || !probe.SetSplitGroup(3, L"Nested group") ||
            probe.SetSplitGroup(1, L"Overlap")) return;
        const auto group = probe.Plan();
        passed = group.size() == 1 && group.front().splitSelection.sections == std::vector<size_t>{2, 3} &&
            group.front().splitSelection.title == L"Nested group";
    };
    dialog.Show(owner);
    return passed;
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
    if (!(SeriesInteger(L"-12") < SeriesInteger(L"-2")) || !(SeriesInteger(L"+0") < SeriesInteger(L"02")) ||
        !(SeriesInteger(L"12") < SeriesInteger(L"1000000000000000000000")) ||
        !(SeriesInteger(L"10") < SeriesInteger(L"")) || SeriesInteger(L"+02") < SeriesInteger(L"2") ||
        SeriesInteger(L"2") < SeriesInteger(L"+02"))
        return false;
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

bool TestSourceListDialog(HWND owner, const std::wstring& folder, const std::wstring& invalid)
{
    return Dialog::TestSourceList(owner, folder, invalid);
}

bool TestSplitDialog(HWND owner, const std::wstring& sourceXml)
{
    return Dialog::TestSplitSelection(owner, sourceXml);
}
}
