#include "stdafx.h"
#include "Fb2OperationsDialog.h"
#include "Fb2Operations.h"
#include "Fb2OperationOutput.h"
#include "../ArchiveEntryPicker.h"
#include "../extras/SHA256.h"
#include "BackupFileCommit.h"
#include "RuntimeLocalization.h"
#include "ThemeManager.h"
#include "UiMetrics.h"
#include "apputils.h"
#include "utils.h"
#include "../../common/ExportFileTransaction.h"
#include "../../common/ModernFileDialog.h"
#include "../../common/RuntimeLocalizationCommon.h"

#include <algorithm>
#include <atomic>
#include <climits>
#include <exception>
#include <filesystem>
#include <initializer_list>
#include <iterator>
#include <map>
#include <memory>
#include <numeric>
#include <set>
#include <shellapi.h>
#include <shlwapi.h>
#include <string_view>
#include <thread>
#include <type_traits>
#include <variant>

namespace Fb2Operations
{
namespace
{
enum Control : int
{
    AddFiles = 101, AddCurrent, Books, Remove, Up, Down, UseMetadata, Details,
    Sections, Template, ResultTitle, Destination, Browse, Preview, Status,
    Progress, AnalyzeButton, RunButton,
    ProfileName, LoadProfile, SaveProfile, AddFolder, Recursive, ClearBooks, SortField, SortBooks,
    ToggleOutline, OutlineUp, OutlineDown, RenameWrapper, MergeLayoutField, EditMetadata,
    SplitModeField, SplitDepthField, SplitContextField, CheckParts, SplitSizeLabel, SplitSizeField, SplitLinks,
    SplitTitlePattern, SplitCoverField, ManageProfiles, MergeLinks, RenumberNotes,
    Advanced, AdvancedTabs, BooksLabel, SelectionSummary, ResultTitleLabel, DestinationLabel,
    OutlineLabel, PreviewLabel, SplitModeLabel, FixIssues, SaveResultReport, FilePatternLabel, BookPatternLabel, DeduplicateBooks,
    OpenResultBook, RevealResult, ShowDiagnostics, RetryNotes, ToggleBooks, LinkHeading, LinkStatus,
    LinkStrict, LinkCombine, LinkExclude, LinkUnlink, LinkGroups, LinkConfirm
};

using Phase = OperationPhase;
enum class BookSort { FileName, Title, Author, Series, SeriesNumber };
enum class SplitPickMode { Top, Depth, Manual, Groups, BySize };
enum class ProfileLinks { Strict, Combine, Exclude, ReviewRemovals };
std::wstring SplitLinkPolicyName(ProfileLinks policy);
enum SplitGroupCommand : UINT { AddGroup = 1, RenameGroup, DeleteGroup, AssignGroup, UnassignGroup,
    GroupUp, GroupDown, CombineGroups, DivideGroup, FirstGroupTarget = 100 };
constexpr UINT_PTR kPoll = 1;
constexpr UINT_PTR kDragScroll = 2;
constexpr size_t kMaxProfiles = 64;
constexpr size_t kMaxPattern = 200;
constexpr wchar_t kDefaultPattern[] = L"{n} - {title}";
constexpr int kDialogWidth = 458;
constexpr int kDialogHeight = 400;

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

bool IsFb2Path(const std::wstring& path)
{
    return IsFb2Zip(path) ||
        (path.size() >= 4 && ::CompareStringOrdinal(path.data() + path.size() - 4, 4, L".fb2", 4, TRUE) == CSTR_EQUAL);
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

struct BatchDirectoryError : Error {};

class BatchDirectory
{
    // FileIdInfo is hidden by the Windows 7 SDK target. The existing API
    // rejects this information class on systems that do not support it.
    static constexpr auto kFileIdInfo = static_cast<FILE_INFO_BY_HANDLE_CLASS>(18);
    struct FileId { ULONGLONG volume; BYTE identifier[16]; };
    static_assert(sizeof(FileId) == 24);
    std::unique_ptr<void, decltype(&::CloseHandle)> handle{nullptr, ::CloseHandle};
    static std::wstring IdentityError()
    {
        return Tr(L"batch_directory_identity",
            L"Could not verify the folder identity. Choose accessible source and output folders.");
    }

public:
    struct Identity
    {
        FileId id{};
        BY_HANDLE_FILE_INFORMATION legacy{};
        bool hasId = false;

        bool HasLegacyIdentity() const
        {
            return legacy.dwVolumeSerialNumber && (legacy.nFileIndexHigh || legacy.nFileIndexLow);
        }

        bool SameAs(const Identity& other) const
        {
            if (hasId && other.hasId)
                return id.volume == other.id.volume &&
                    std::equal(std::begin(id.identifier), std::end(id.identifier), std::begin(other.id.identifier));
            if (!HasLegacyIdentity() || !other.HasLegacyIdentity())
                throw BatchDirectoryError{{IdentityError()}};
            return legacy.dwVolumeSerialNumber == other.legacy.dwVolumeSerialNumber &&
                legacy.nFileIndexHigh == other.legacy.nFileIndexHigh && legacy.nFileIndexLow == other.legacy.nFileIndexLow;
        }
    };

private:
    Identity identity;

public:
    explicit BatchDirectory(const std::wstring& path, bool physical = false)
    {
        const DWORD share = physical ? FILE_SHARE_READ : FILE_SHARE_READ | FILE_SHARE_WRITE;
        const auto opened = ::CreateFileW(path.c_str(), FILE_READ_ATTRIBUTES, share,
            nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | (physical ? FILE_FLAG_OPEN_REPARSE_POINT : 0), nullptr);
        if (opened != INVALID_HANDLE_VALUE) {
            handle.reset(opened);
            if (::GetFileInformationByHandle(opened, &identity.legacy) &&
                (identity.legacy.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) &&
                (!physical || !(identity.legacy.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT))) {
                auto& id = identity.id;
                identity.hasId = ::GetFileInformationByHandleEx(opened, kFileIdInfo, &id, sizeof(id)) && id.volume &&
                    std::any_of(std::begin(id.identifier), std::end(id.identifier),
                        [](BYTE byte) { return byte != 0; });
                if (identity.hasId || identity.HasLegacyIdentity()) return;
            }
        }
        throw BatchDirectoryError{{IdentityError() + L"\r\n" + path}};
    }

    const Identity& Snapshot() const { return identity; }
    bool SameAs(const BatchDirectory& other) const { return identity.SameAs(other.identity); }

    std::wstring PhysicalPath() const
    {
        wchar_t path[MAX_PATH + 8]{};
        const auto length = ::GetFinalPathNameByHandleW(handle.get(), path, _countof(path), FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
        if (!length || length >= _countof(path))
            throw BatchDirectoryError{{IdentityError()}};
        constexpr std::wstring_view unc = LR"(\\?\UNC\)";
        constexpr std::wstring_view dos = LR"(\\?\)";
        const std::wstring_view resolved(path, length);
        if (resolved.substr(0, unc.size()) == unc) return L"\\\\" + std::wstring(resolved.substr(unc.size()));
        if (resolved.substr(0, dos.size()) == dos && resolved.size() > dos.size() + 2 &&
            resolved[dos.size() + 1] == L':' && resolved[dos.size() + 2] == L'\\')
            return std::wstring(resolved.substr(dos.size()));
        throw BatchDirectoryError{{IdentityError()}};
    }
};

struct BatchRoots
{
    std::wstring source, output;
    BatchDirectory::Identity sourceId, outputId;
};

class BatchExecution
{
    static BatchDirectory Verify(const std::wstring& path, const BatchDirectory::Identity& expected, bool physical = false)
    {
        try {
            BatchDirectory current(path, physical);
            if (expected.SameAs(current.Snapshot())) return current;
        } catch (const BatchDirectoryError&) {}
        throw BatchDirectoryError{{Tr(L"batch_directory_changed",
            L"A batch folder changed after analysis. Analyze the batch again.") + L" — " + path}};
    }

    const BatchRoots& roots;
    const BatchDirectory source, output;
    const std::wstring physicalOutput;
    // The resolved ancestry stays open without write or delete sharing, and no
    // component may be a reparse point. Staging and cleanup use this path.
    std::vector<BatchDirectory> physicalDirectories;

public:
    explicit BatchExecution(const BatchRoots& paths)
        : roots(paths), source(Verify(roots.source, roots.sourceId)), output(Verify(roots.output, roots.outputId)),
          physicalOutput(output.PhysicalPath())
    {
        if (source.SameAs(output))
            throw BatchDirectoryError{{Tr(L"batch_same_directory",
                L"The source and output folders are the same. Choose a separate output folder.")}};
        std::vector<std::filesystem::path> stack;
        for (std::filesystem::path path(physicalOutput); path.has_relative_path(); path = path.parent_path())
            stack.push_back(path);
        for (auto entry = stack.rbegin(); entry != stack.rend(); ++entry)
            physicalDirectories.emplace_back(entry->native(), true);
        CheckOutput();
    }

    void CheckOutput() const
    {
        Verify(roots.output, roots.outputId);
        Verify(physicalOutput, roots.outputId, true);
    }

    std::wstring Target(const std::wstring& path) const { return Join(physicalOutput, Leaf(path)); }
};

void DiscoverFb2Files(const std::wstring& folder, bool recursive, const Cancel& cancel,
    std::vector<std::wstring>& paths, std::vector<std::wstring>& unreadable, const BatchDirectory* excluded = nullptr)
{
    namespace fs = std::filesystem;
    std::vector<fs::path> pending{folder};
    while (!pending.empty() && !cancel())
    {
        const fs::path directory = std::move(pending.back());
        pending.pop_back();
        const auto opened = excluded ? std::optional<BatchDirectory>(std::in_place, directory.native()) : std::nullopt;
        if (opened && opened->SameAs(*excluded)) continue;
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

constexpr size_t kMaxFileStem = 140;
constexpr std::wstring_view kFb2Extension = L".fb2";

std::wstring_view Fb2Extension(const std::wstring& name)
{
    return IsFb2Zip(name) ? L".fb2.zip" : L".fb2";
}

std::wstring WithFb2Extension(std::wstring name, bool zip)
{
    if (IsFb2Path(name)) name.resize(name.size() - Fb2Extension(name).size());
    else if (zip && name.size() >= 4 && WindowsEqual(name.substr(name.size() - 4), L".zip"))
        name.resize(name.size() - 4);
    return name + (zip ? L".fb2.zip" : L".fb2");
}

std::wstring FileStem(std::wstring_view value, size_t capacity = kMaxFileStem)
{
    if (!capacity) return {};
    std::wstring result;
    const std::wstring invalid = L"<>:\"/\\|?*";
    for (wchar_t ch : value)
    {
        if (result.size() == capacity) break;
        result += ch < 32 || invalid.find(ch) != std::wstring::npos ? L'_' : ch;
    }
    // Truncation can land between the two UTF-16 code units of a character.
    if (!result.empty() && result.back() >= 0xD800 && result.back() <= 0xDBFF) result.pop_back();
    while (!result.empty() && (result.back() == L'.' || result.back() == L' ')) result.pop_back();
    const size_t start = result.find_first_not_of(L' ');
    if (start != std::wstring::npos && start > 0) result.erase(0, start);
    if (result.empty()) result.assign(std::wstring_view(L"FB2").substr(0, capacity));
    if (IsReserved(result)) {
        if (result.size() == capacity) result.pop_back();
        result.insert(result.begin(), L'_');
    }
    return result;
}

struct SplitNames
{
    const BookInfo& book;
    std::wstring_view sectionTitle, title;
    size_t originalNumber, partNumber;
};

std::wstring ExpandSplitTemplate(std::wstring_view pattern, const SplitNames& values)
{
    std::wstring name;
    for (size_t position = 0; position < pattern.size();)
    {
        if (pattern[position] != L'{')
        {
            name += pattern[position++];
            continue;
        }
        const auto end = pattern.find(L'}', position + 1);
        if (end == std::wstring_view::npos) {
            name.append(pattern.substr(position));
            break;
        }
        const auto token = pattern.substr(position + 1, end - position - 1);
        if (token == L"n") name += std::to_wstring(values.originalNumber);
        else if (token == L"part" || token == L"number") name += std::to_wstring(values.partNumber);
        else if (token == L"title") name += values.title;
        else if (token == L"section-title") name += values.sectionTitle;
        else if (token == L"book-title") name += values.book.title;
        else if (token == L"author") name += values.book.author;
        else if (token == L"series") name += values.book.series;
        else if (token == L"series-number") name += values.book.seriesNumber;
        else if (token.size() == 9 && token.substr(0, 8) == L"number:0" && token.back() >= L'1' && token.back() <= L'9')
        {
            const auto number = std::to_wstring(values.partNumber);
            const auto width = static_cast<size_t>(token.back() - L'0');
            if (width > number.size()) name.append(width - number.size(), L'0');
            name += number;
        }
        else name.append(pattern.substr(position, end - position + 1));
        position = end + 1;
    }
    return name;
}

std::wstring ExpandName(std::wstring pattern, const SplitNames& values)
{
    if (IsFb2Path(pattern)) pattern.resize(pattern.size() - Fb2Extension(pattern).size());
    return ExpandSplitTemplate(pattern, values);
}

size_t OutputNameCapacity(const std::wstring& directory)
{
    if (directory.empty()) return MAX_PATH - 1;
    wchar_t absolute[MAX_PATH]{};
    const DWORD length = ::GetFullPathNameW(Join(directory, L"a").c_str(), _countof(absolute), absolute, nullptr);
    // Publication also needs a temporary filename in the same directory.
    constexpr size_t maxStagingDirectory = MAX_PATH - 14;
    return length && length - 1 <= maxStagingDirectory ? _countof(absolute) - length : 0;
}

std::wstring UniqueFileName(const std::wstring& stem, OutputNames& names, size_t capacity = MAX_PATH - 1,
    std::wstring_view extension = kFb2Extension)
{
    if (capacity <= extension.size()) return {};
    const size_t stemCapacity = capacity - extension.size();
    const auto limitedStem = FileStem(stem, (std::min)(kMaxFileStem, stemCapacity));
    auto name = limitedStem;
    name.append(extension);
    const auto first = names.emplace(name, 2);
    if (first.second) return name;
    auto& suffix = first.first->second;
    for (;;)
    {
        const auto ending = L" (" + std::to_wstring(suffix++) + L")";
        if (ending.size() >= stemCapacity) return {};
        name = FileStem(stem, (std::min)(kMaxFileStem, stemCapacity - ending.size())) + ending;
        name.append(extension);
        if (names.emplace(name, 2).second) return name;
    }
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
    const _bstr_t description = error.Description();
    const wchar_t* detail = description;
    wchar_t code[11]{};
    swprintf_s(code, L"0x%08lX", static_cast<unsigned long>(error.Error()));
    return std::wstring(detail && *detail ? detail : message ? message : L"COM error") +
        L" (" + code + L")";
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
    std::wstring name, pattern, folder, titlePattern;
    bool split = false;
    std::optional<BookSort> sort;
    MergeLayout mergeLayout = MergeLayout::BookSections;
    MergeMetadataOptions metadata;
    CoverMode mergeCover = CoverMode::Primary;
    OtherCoverMode otherCovers = OtherCoverMode::Insert;
    StylesheetPolicy styles = StylesheetPolicy::StopOnConflict;
    bool deduplicate = false, renumberNotes = false;
    SplitPickMode splitMode = SplitPickMode::Top;
    SplitContext splitContext = SplitContext::Parents;
    SplitCoverMode splitCover = SplitCoverMode::EveryPart;
    unsigned depth = 1, sizeMiB = 10;
    ProfileLinks links = ProfileLinks::Strict;
    bool confirmOverwrite = true;
};

constexpr size_t kProfileStoreLimit = 256 * 1024;
constexpr std::array<LPCWSTR, MetadataFieldCount> kProfileMetadataKeys = {
    L"title", L"authors", L"genres", L"language", L"keywords", L"series", nullptr, nullptr, L"publication",
    L"documentAuthors", L"sourceUrls", L"sourceOcr", L"programUsed"
};

bool Take(const std::wstring& json, size_t& start, wchar_t token)
{
    FbeRuntimeLocalization::JsonSkipWhitespace(json, start);
    if (start == json.size() || json[start] != token) return false;
    ++start;
    return true;
}

bool ProfileNumber(const std::wstring& json, size_t& start, unsigned& number)
{
    FbeRuntimeLocalization::JsonSkipWhitespace(json, start);
    const auto first = start;
    number = 0;
    while (start < json.size() && json[start] >= L'0' && json[start] <= L'9') {
        if (start - first == 6 || (start > first && json[first] == L'0')) return false;
        number = number * 10 + static_cast<unsigned>(json[start++] - L'0');
    }
    return start != first;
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

using ProfileFields = std::map<std::wstring, std::variant<std::wstring, unsigned>>;

bool ReadProfileFields(const std::wstring& json, size_t& cursor, ProfileFields& fields)
{
    if (!Take(json, cursor, L'{')) return false;
    do
    {
        std::wstring key, value;
        if (!FbeRuntimeLocalization::JsonParseString(json, cursor, key) || !Take(json, cursor, L':')) return false;
        FbeRuntimeLocalization::JsonSkipWhitespace(json, cursor);
        if (cursor < json.size() && json[cursor] == L'"') {
            if (!FbeRuntimeLocalization::JsonParseString(json, cursor, value) || value.find(L'\0') != std::wstring::npos ||
                !fields.emplace(key, std::move(value)).second) return false;
        } else {
            unsigned number = 0;
            if (!ProfileNumber(json, cursor, number) || !fields.emplace(key, number).second) return false;
        }
    } while (Take(json, cursor, L','));
    return Take(json, cursor, L'}');
}

bool DecodeProfile(const ProfileFields& fields, unsigned version, Profile& profile)
{
    const auto string = [&](LPCWSTR key, std::wstring& result, size_t limit, bool required = true) {
        const auto pos = fields.find(key);
        if (pos == fields.end()) return !required;
        const auto* value = std::get_if<std::wstring>(&pos->second);
        if (!value || value->size() > limit) return false;
        result = *value;
        return true;
    };
    const auto option = [&](LPCWSTR key, auto& result, unsigned max) {
        const auto pos = fields.find(key);
        if (pos == fields.end()) return false;
        const auto* value = std::get_if<unsigned>(&pos->second);
        if (!value || *value > max) return false;
        result = static_cast<std::decay_t<decltype(result)>>(*value);
        return true;
    };
    std::wstring mode;
    if (!string(L"name", profile.name, 80) || profile.name.empty() ||
        !string(L"mode", mode, 5) || (mode != L"merge" && mode != L"split") ||
        !string(L"folder", profile.folder, MAX_PATH) || !string(L"pattern", profile.pattern, kMaxPattern)) return false;
    profile.split = mode == L"split";
    if (version == 1) {
        std::wstring links;
        return string(L"links", links, 8) && (links == L"strict" || links == L"relative");
    }
    unsigned sort = 0;
    if (!string(L"titlePattern", profile.titlePattern, kMaxPattern) || !option(L"sort", sort, 5) ||
        !option(L"mergeLayout", profile.mergeLayout, 2) || !option(L"annotation", profile.metadata.annotation, 3) ||
        !option(L"mergeCover", profile.mergeCover, 3) || !option(L"otherCovers", profile.otherCovers, 2) ||
        !option(L"styles", profile.styles, 3) || !option(L"deduplicate", profile.deduplicate, 1) ||
        !option(L"splitMode", profile.splitMode, 4) || !option(L"splitContext", profile.splitContext, 3) ||
        !option(L"splitCover", profile.splitCover, 1) || !option(L"depth", profile.depth, 999999) || !profile.depth ||
        !option(L"sizeMiB", profile.sizeMiB, 999999) || !profile.sizeMiB ||
        !option(L"links", profile.links, 3) || !option(L"confirmOverwrite", profile.confirmOverwrite, 1)) return false;
    if (sort) profile.sort = static_cast<BookSort>(sort - 1);
    if (fields.count(L"sourceBooks") && !option(L"sourceBooks", profile.metadata.sourceBooks, 2)) return false;
    if (fields.count(L"renumberNotes") && !option(L"renumberNotes", profile.renumberNotes, 1)) return false;
    for (size_t index = 0; index < kProfileMetadataKeys.size(); ++index) {
        const auto key = kProfileMetadataKeys[index];
        if (!key || !fields.count(key)) continue;
        std::wstring value;
        if (!string(key, value, kProfileStoreLimit)) return false;
        profile.metadata.edits[index] = std::move(value);
    }
    return true;
}

bool ParseProfiles(const std::wstring& revision, std::vector<Profile>& profiles)
{
    profiles.clear();
    if (revision.size() > kProfileStoreLimit) return false;
    size_t cursor = 0;
    unsigned version = 0;
    std::wstring field;
    if (!Take(revision, cursor, L'{') ||
        !FbeRuntimeLocalization::JsonParseString(revision, cursor, field) || field != L"schemaVersion" ||
        !Take(revision, cursor, L':') || !ProfileNumber(revision, cursor, version) || (version != 1 && version != 2) || !Take(revision, cursor, L',') ||
        !FbeRuntimeLocalization::JsonParseString(revision, cursor, field) || field != L"profiles" ||
        !Take(revision, cursor, L':') || !Take(revision, cursor, L'['))
        return false;
    std::vector<Profile> parsed;
    if (!Take(revision, cursor, L']'))
    {
        do
        {
            Profile profile;
            ProfileFields fields;
            if (parsed.size() == kMaxProfiles || !ReadProfileFields(revision, cursor, fields) || !DecodeProfile(fields, version, profile))
                return false;
            for (const auto& existing : parsed)
                if (existing.split == profile.split && WindowsEqual(existing.name, profile.name)) return false;
            parsed.push_back(std::move(profile));
        } while (Take(revision, cursor, L','));
        if (!Take(revision, cursor, L']')) return false;
    }
    if (!Take(revision, cursor, L'}')) return false;
    FbeRuntimeLocalization::JsonSkipWhitespace(revision, cursor);
    if (cursor != revision.size()) return false;
    profiles = std::move(parsed);
    return true;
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
    std::wstring document = L"{\"schemaVersion\":2,\"profiles\":[";
    bool first = true;
    for (const auto& profile : profiles)
    {
        if (!first) document += L',';
        first = false;
        document += L"\n{\"name\":" + Quote(profile.name) + L",\"mode\":" +
            Quote(profile.split ? L"split" : L"merge") + L",\"folder\":" +
            Quote(profile.folder) + L",\"pattern\":" + Quote(profile.pattern) +
            L",\"titlePattern\":" + Quote(profile.titlePattern);
        const auto option = [&](LPCWSTR key, auto value) {
            document += L"," + Quote(key) + L":" + std::to_wstring(static_cast<unsigned>(value));
        };
        option(L"sort", profile.sort ? static_cast<unsigned>(*profile.sort) + 1 : 0);
        option(L"mergeLayout", profile.mergeLayout);
        option(L"annotation", profile.metadata.annotation);
        option(L"sourceBooks", profile.metadata.sourceBooks);
        option(L"mergeCover", profile.mergeCover);
        option(L"otherCovers", profile.otherCovers);
        option(L"styles", profile.styles);
        option(L"deduplicate", profile.deduplicate);
        option(L"renumberNotes", profile.renumberNotes);
        option(L"splitMode", profile.splitMode);
        option(L"splitContext", profile.splitContext);
        option(L"splitCover", profile.splitCover);
        option(L"depth", profile.depth);
        option(L"sizeMiB", profile.sizeMiB);
        option(L"links", profile.links);
        option(L"confirmOverwrite", profile.confirmOverwrite);
        for (size_t index = 0; index < kProfileMetadataKeys.size(); ++index)
            if (kProfileMetadataKeys[index] && profile.metadata.edits[index])
                document += L"," + Quote(kProfileMetadataKeys[index]) + L":" + Quote(*profile.metadata.edits[index]);
        document += L'}';
    }
    return document + L"\n]}\n";
}

using SplitPatternHistory = std::array<std::vector<std::wstring>, 2>;
constexpr size_t kSplitHistorySize = 10;

void RememberPattern(std::vector<std::wstring>& entries, const std::wstring& pattern)
{
    if (pattern.empty() || pattern.size() > kMaxPattern || pattern.find(L'\0') != std::wstring::npos) return;
    entries.erase(std::remove(entries.begin(), entries.end(), pattern), entries.end());
    entries.insert(entries.begin(), pattern);
    if (entries.size() > kSplitHistorySize) entries.resize(kSplitHistorySize);
}

bool ReadSplitPatterns(const std::wstring& path, SplitPatternHistory& history, bool& existing)
{
    history = {};
    existing = ::GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
    if (!existing) {
        const auto error = ::GetLastError();
        return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND;
    }
    std::wstring text;
    if (!FbeRuntimeLocalization::ReadUtf8TextFile(path.c_str(), text) || text.size() > kProfileStoreLimit) return false;
    size_t cursor = 0;
    if (!Take(text, cursor, L'[')) return false;
    for (auto& entries : history) {
        if (&entries != &history.front() && !Take(text, cursor, L',')) return false;
        if (!Take(text, cursor, L'[')) return false;
        if (Take(text, cursor, L']')) continue;
        do {
            std::wstring value;
            if (!FbeRuntimeLocalization::JsonParseString(text, cursor, value) || value.empty() ||
                value.size() > kMaxPattern || value.find(L'\0') != std::wstring::npos ||
                entries.size() >= kSplitHistorySize ||
                std::find(entries.begin(), entries.end(), value) != entries.end()) return false;
            entries.push_back(std::move(value));
        } while (Take(text, cursor, L','));
        if (!Take(text, cursor, L']')) return false;
    }
    if (!Take(text, cursor, L']')) return false;
    FbeRuntimeLocalization::JsonSkipWhitespace(text, cursor);
    return cursor == text.size();
}

std::wstring SerializeSplitPatterns(const SplitPatternHistory& history)
{
    std::wstring text = L"[";
    for (const auto& entries : history) {
        if (&entries != &history.front()) text += L',';
        text += L'[';
        bool first = true;
        for (const auto& entry : entries) {
            if (!first) text += L',';
            first = false;
            text += Quote(entry);
        }
        text += L']';
    }
    return text + L"]\n";
}

class SettingsStoreLock
{
    CHandle mutex;
public:
    bool locked = false;

    explicit SettingsStoreLock(const std::wstring& path)
    {
        DWORD hash = 2166136261u;
        for (wchar_t ch : path) { hash ^= static_cast<DWORD>(towlower(ch)); hash *= 16777619u; }
        const auto name = L"Local\\FBE.Fb2OperationsProfiles." + std::to_wstring(hash);
        mutex.Attach(::CreateMutexW(nullptr, FALSE, name.c_str()));
        const DWORD wait = mutex ? ::WaitForSingleObject(mutex, 0) : WAIT_FAILED;
        locked = wait == WAIT_OBJECT_0 || wait == WAIT_ABANDONED;
    }
    ~SettingsStoreLock() { if (locked) ::ReleaseMutex(mutex); }
};

struct Output
{
    std::wstring path;
    bool overwrite = false;
    SplitSelection splitSelection;
    uint64_t estimatedBytes{};
    bool exceedsTarget{};
};

std::vector<SplitSelection> TakeSplitSelections(std::vector<Output>& outputs)
{
    std::vector<SplitSelection> selections;
    selections.reserve(outputs.size());
    for (auto& output : outputs) selections.push_back(std::move(output.splitSelection));
    return selections;
}

struct CheckedPart
{
    size_t sections{}, notes{}, images{};
    int bytes{};
    std::wstring error;
    std::vector<std::wstring> warnings;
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

enum class BatchGrouping { Folder, Series, Separate };
enum class BatchStatus { Ready, Blocked, Done, Failed, Cancelled, NotRun };

struct BatchJob
{
    std::wstring name, detail;
    std::vector<Source> inputs;
    std::vector<SourceRevision> revisions;
    MergePlan merge;
    std::vector<Output> outputs;
    std::vector<std::wstring> published, warnings;
    BatchStatus status = BatchStatus::Ready;
};

struct BatchInput
{
    Source source;
    SourceRevision revision;
    BookInfo book;
};

void ExecuteBatchJob(BatchJob& job, const std::wstring& schema, bool split, const Cancel& cancel,
    const std::atomic_bool& cancelled, const OperationProgress& progress, const BatchExecution* execution);

std::vector<Output> BatchSplitOutputs(const BatchInput& input, const Profile& profile, const std::wstring& folder,
    OutputNames& names, const Cancel& cancel)
{
    std::vector<SplitSelection> selections;
    std::vector<SizedSplitPart> sized;
    std::map<size_t, size_t> ordinals;
    if (profile.splitMode == SplitPickMode::BySize) {
        sized = PlanSplitBySize(input.source, uint64_t{profile.sizeMiB} * 1024 * 1024, cancel, profile.splitCover);
        for (const auto& part : sized) selections.push_back(part.selection);
    } else {
        if (profile.splitMode != SplitPickMode::Top && profile.splitMode != SplitPickMode::Depth)
            throw Error{Tr(L"batch_split_mode", L"Batch splitting needs top-level, depth or size settings.")};
        const size_t depth = profile.splitMode == SplitPickMode::Depth ? profile.depth : 1;
        for (size_t index = 0; index < input.book.outline.size(); ++index) {
            if (cancel()) throw _com_error(HRESULT_FROM_WIN32(ERROR_CANCELLED));
            if (input.book.outline[index].depth == depth) {
                ordinals.emplace(index, selections.size() + 1);
                selections.push_back({{index}, profile.splitContext, {}, {}, profile.splitCover == SplitCoverMode::EveryPart || selections.empty()});
            }
        }
        if (profile.links == ProfileLinks::Combine || profile.links == ProfileLinks::Exclude)
            selections = AdjustSplitLinks(input.source, std::move(selections),
                profile.links == ProfileLinks::Combine ? SplitLinkAction::Combine : SplitLinkAction::Exclude, cancel).parts;
    }
    if (selections.empty()) throw Error{Tr(L"batch_no_parts", L"The selected rules produced no parts.")};
    const auto capacity = OutputNameCapacity(folder);
    std::vector<Output> outputs;
    for (size_t index = 0; index < selections.size(); ++index) {
        auto& part = selections[index];
        const auto section = SplitTitle(input.book, part);
        const auto original = sized.empty() ? ordinals.at(part.sections.front()) : index + 1;
        SplitNames values{input.book, section, section, original, index + 1};
        CString title(ExpandSplitTemplate(profile.titlePattern, values).c_str());
        title.Trim();
        part.title = title.IsEmpty() ? section : std::wstring(title.GetString());
        part.keepCover = profile.splitCover == SplitCoverMode::EveryPart || index == 0;
        values.title = part.title;
        const auto name = UniqueFileName(ExpandName(profile.pattern.empty() ? kDefaultPattern : profile.pattern, values),
            names, capacity, Fb2Extension(profile.pattern));
        if (name.empty()) throw Error{Tr(L"destination_path", L"The destination path is invalid or too long.")};
        Output output{Join(folder, name), false, std::move(part)};
        if (!sized.empty()) {
            output.estimatedBytes = sized[index].estimatedBytes;
            output.exceedsTarget = sized[index].exceedsTarget;
        }
        outputs.push_back(std::move(output));
    }
    return outputs;
}

bool BatchInputLess(const BatchInput& left, const BatchInput& right, BookSort sort)
{
    switch (sort) {
    case BookSort::FileName: return BookTextLess(Leaf(left.source.path), Leaf(right.source.path));
    case BookSort::Title: return BookTextLess(left.book.title, right.book.title);
    case BookSort::Author: return BookTextLess(left.book.author, right.book.author);
    case BookSort::Series: return BookTextLess(left.book.series, right.book.series);
    case BookSort::SeriesNumber: return SeriesInteger(left.book.seriesNumber) < SeriesInteger(right.book.seriesNumber);
    }
    return false;
}

std::vector<BatchJob> PlanBatch(const std::wstring& sourceFolder, const std::wstring& destination, const std::wstring& schema,
    const Profile& profile, BatchGrouping grouping, const Cancel& cancel, const std::atomic_bool& cancelled,
    const OperationProgress& progress, BatchRoots* roots = nullptr)
{
    const auto normalized = [](const std::wstring& folder) {
        auto path = AbsolutePath(folder);
        const auto driveRoot = std::filesystem::path(path).root_path().native().size();
        while (path.size() > driveRoot && (path.back() == L'\\' || path.back() == L'/')) path.pop_back();
        return path;
    };
    const auto sourceRoot = normalized(sourceFolder);
    const auto outputRoot = normalized(destination);
    const BatchDirectory sourceDirectory(sourceRoot), outputDirectory(outputRoot);
    if (sourceDirectory.SameAs(outputDirectory))
        throw BatchDirectoryError{{Tr(L"batch_same_directory",
            L"The source and output folders are the same. Choose a separate output folder.")}};
    if (roots) *roots = {sourceRoot, outputRoot, sourceDirectory.Snapshot(), outputDirectory.Snapshot()};
    progress(Phase::Scan);
    std::vector<std::wstring> paths, unreadable;
    DiscoverFb2Files(sourceRoot, true, cancel, paths, unreadable, &outputDirectory);
    progress(Phase::Analyze);
    std::vector<BatchJob> jobs;
    for (const auto& path : unreadable) {
        BatchJob problem;
        problem.name = path;
        problem.status = BatchStatus::Blocked;
        problem.detail = Tr(L"source_unreadable", L"Could not read");
        jobs.push_back(std::move(problem));
    }
    std::map<std::wstring, std::vector<BatchInput>, FileNameLess> groups;
    std::vector<Source> sources;
    for (auto& path : paths) {
        if (cancel()) return {};
        if (IsFb2Zip(path)) {
            try {
                auto entries = ListZipSources(path, cancel);
                sources.insert(sources.end(), std::make_move_iterator(entries.begin()), std::make_move_iterator(entries.end()));
                continue;
            } catch (const Error&) {}
        }
        sources.push_back({std::move(path), {}});
    }
    for (auto& source : sources) {
        if (cancel()) return {};
        BatchInput input;
        input.source = std::move(source);
        try {
            const SourceGuard guard(input.source);
            input.revision = guard.revision;
            input.book = Analyze(input.source, cancel);
        } catch (const Error& error) { input.book.error = error.message; }
        catch (const _com_error& error) { input.book.error = ComError(error); }
        if (cancel()) return {};
        if (grouping == BatchGrouping::Series && input.book.series.empty()) {
            BatchJob problem;
            problem.name = Leaf(input.source.path);
            problem.inputs.push_back(std::move(input.source));
            problem.status = BatchStatus::Blocked;
            problem.detail = input.book.error.empty() ? Tr(L"batch_no_series", L"This book has no series.") : input.book.error;
            jobs.push_back(std::move(problem));
        } else {
            auto key = grouping == BatchGrouping::Series ? input.book.series :
                grouping == BatchGrouping::Folder ? std::filesystem::path(input.source.path).parent_path().native() :
                input.source.path;
            if (grouping == BatchGrouping::Separate && input.source.archiveEntry)
                key += L"\t" + std::to_wstring(input.source.archiveEntry->occurrence);
            groups[key].push_back(std::move(input));
        }
    }
    progress(Phase::Structure);
    OutputNames names;
    for (auto& [key, members] : groups) {
        if (cancel()) return {};
        BatchJob job;
        job.name = grouping == BatchGrouping::Series ? key :
            grouping == BatchGrouping::Separate ? Leaf(members.front().source.path) : Leaf(key);
        if (grouping == BatchGrouping::Separate && members.front().source.archiveEntry)
            job.name += L" [" + std::wstring(members.front().source.archiveEntry->path.GetString()) + L"]";
        if (job.name.empty()) job.name = key;
        if (profile.sort || grouping == BatchGrouping::Series) {
            const auto sort = profile.sort.value_or(BookSort::SeriesNumber);
            std::stable_sort(members.begin(), members.end(), [&](const auto& left, const auto& right) {
                return BatchInputLess(left, right, sort);
            });
        }
        try {
            for (const auto& input : members) {
                job.inputs.push_back(input.source);
                job.revisions.push_back(input.revision);
                for (const auto& warning : input.book.warnings) job.warnings.push_back(Leaf(input.source.path) + L" — " + warning);
                if (!input.book.error.empty()) {
                    if (!job.detail.empty()) job.detail += L"\r\n";
                    job.detail += Leaf(input.source.path) + L" — " + input.book.error;
                }
            }
            if (!job.detail.empty()) throw Error{job.detail};
            if (profile.split) job.outputs = BatchSplitOutputs(members.front(), profile, outputRoot, names, cancel);
            else {
                if (members.size() < 2) throw Error{Tr(L"batch_merge_count", L"Each merge job needs at least two books.")};
                auto& plan = job.merge;
                plan.layout = profile.mergeLayout;
                plan.metadata = profile.metadata;
                plan.cover.mode = profile.mergeCover;
                plan.cover.otherCovers = profile.otherCovers;
                plan.styles.policy = profile.styles;
                plan.deduplicateBinaries = profile.deduplicate;
                plan.renumberNotes = profile.renumberNotes;
                for (size_t index = 0; index < members.size(); ++index) {
                    MergeBookSelection selected{index, {}, {}, {}};
                    selected.sections.resize(members[index].book.outline.size());
                    std::iota(selected.sections.begin(), selected.sections.end(), size_t{0});
                    plan.books.push_back(std::move(selected));
                    if (index != 0 && members[index].book.hasCover && plan.cover.source == NoSection)
                        plan.cover.source = index;
                }
                plan.styles.source = 1;
                const auto& title = plan.metadata.edits[static_cast<size_t>(MetadataField::Title)];
                const auto name = UniqueFileName(title && !title->empty() ? *title : job.name, names,
                    OutputNameCapacity(outputRoot), Fb2Extension(profile.pattern));
                if (name.empty()) throw Error{Tr(L"destination_path", L"The destination path is invalid or too long.")};
                job.outputs.push_back({Join(outputRoot, name), false, {}});
            }
            for (const auto& output : job.outputs) CheckOutputTarget(output.path, job.inputs, false);
            ExecuteBatchJob(job, schema, profile.split, cancel, cancelled, progress, nullptr);
        } catch (const Error& error) {
            job.status = BatchStatus::Blocked;
            job.detail = error.message;
        } catch (const _com_error& error) {
            job.status = BatchStatus::Blocked;
            job.detail = ComError(error);
        }
        jobs.push_back(std::move(job));
    }
    return jobs;
}

std::wstring NoteNumberingText(const NoteNumbering& counts)
{
    const auto entry = [](LPCWSTR label, size_t count) { return std::wstring(label) + L": " + std::to_wstring(count); };
    return entry(Tr(L"number_notes_original", L"Original notes").c_str(), counts.original) + L" · " +
        entry(Tr(L"number_notes_applied", L"Renumbered").c_str(), counts.numbered) + L" · " +
        entry(Tr(L"number_notes_refs", L"Note links").c_str(), counts.references) + L" · " +
        entry(Tr(L"number_notes_repeat", L"Repeated links").c_str(), counts.repeated) + L" · " +
        entry(Tr(L"number_notes_unreferenced", L"Unreferenced notes left intact").c_str(), counts.unreferenced);
}

std::wstring SourceMetadataModeText(SourceMetadataMode mode)
{
    switch (mode) {
    case SourceMetadataMode::Brief: return Tr(L"metadata_source_brief", L"Brief bibliography");
    case SourceMetadataMode::Detailed: return Tr(L"metadata_source_detailed", L"Detailed bibliography");
    default: return Tr(L"metadata_source_none", L"Do not add extra information");
    }
}

std::wstring SourceMetadataText(const SourceMetadataSummary& summary)
{
    return Tr(L"metadata_source_books", L"Source book information") + L" — " + SourceMetadataModeText(summary.mode) +
        L" · " + Tr(L"metadata_books", L"Works") + L": " + std::to_wstring(summary.books) +
        L" · " + Tr(L"metadata_authors", L"Authors") + L": " + std::to_wstring(summary.authors) +
        L" · " + Tr(L"metadata_translators", L"Translators") + L": " + std::to_wstring(summary.translators);
}

void ExecuteBatchJob(BatchJob& job, const std::wstring& schema, bool split, const Cancel& cancel,
    const std::atomic_bool& cancelled, const OperationProgress& progress, const BatchExecution* execution)
{
    progress(Phase::Analyze);
    std::vector<std::unique_ptr<SourceGuard>> guards;
    for (size_t index = 0; index < job.inputs.size(); ++index) {
        if (cancel()) throw _com_error(HRESULT_FROM_WIN32(ERROR_CANCELLED));
        auto guard = std::make_unique<SourceGuard>(job.inputs[index]);
        if (!(guard->revision == job.revisions[index]))
            throw Error{Leaf(job.inputs[index].path) + L" — " + Tr(L"source_changed", L"The source changed after analysis. Analyze it again.")};
        guards.push_back(std::move(guard));
    }
    std::unique_ptr<SplitOperation> operation;
    if (split) {
        std::vector<SplitSelection> selections;
        for (const auto& output : job.outputs) selections.push_back(output.splitSelection);
        operation = std::make_unique<SplitOperation>(job.inputs.front(), std::move(selections), cancel);
    }
    std::vector<std::unique_ptr<StagedOutput>> staged;
    for (size_t index = 0; index < job.outputs.size(); ++index) {
        const auto& output = job.outputs[index];
        const auto part = split ? operation->BuildPart(index, cancel, progress) : Merge(job.inputs, 0, cancel, {}, &job.merge, progress);
        if (!execution) {
            progress(Phase::Validate);
            Validate(part.document, schema, cancel);
            std::vector<std::wstring> warnings;
            ValidateSemantics(part.document, cancel, warnings, &cancelled);
            continue;
        }
        if (part.noteNumbering) job.warnings.push_back(NoteNumberingText(*part.noteNumbering));
        if (part.sourceMetadata) job.warnings.push_back(SourceMetadataText(*part.sourceMetadata));
        job.warnings.insert(job.warnings.end(), part.warnings.begin(), part.warnings.end());
        if (output.exceedsTarget)
            job.warnings.push_back(Leaf(output.path) + L" — " + Tr(L"split_size_exceeded", L"This part exceeds the target size. Its sections and dependencies must stay together."));
        execution->CheckOutput();
        staged.push_back(std::make_unique<StagedOutput>(part, execution->Target(output.path), job.inputs, schema, false, cancel,
            &job.warnings, &cancelled, progress));
    }
    if (!execution) return;
    operation.reset();
    job.published.reserve(staged.size());
    for (size_t index = 0; index < staged.size(); ++index) {
        auto path = execution->Target(job.outputs[index].path);
        progress(Phase::Publish);
        execution->CheckOutput();
        staged[index]->Commit(cancel);
        job.published.push_back(std::move(path));
    }
    job.status = BatchStatus::Done;
}

std::wstring BatchReport(const std::vector<BatchJob>& jobs)
{
    std::wstring report;
    for (const auto& job : jobs) {
        if (!report.empty()) report += L"\r\n";
        std::wstring state;
        switch (job.status) {
        case BatchStatus::Ready: state = Tr(L"batch_ready", L"Ready"); break;
        case BatchStatus::Blocked: state = Tr(L"batch_blocked", L"Blocked in preview"); break;
        case BatchStatus::Done: state = Tr(L"batch_done", L"Completed"); break;
        case BatchStatus::Failed: state = Tr(L"failed", L"The operation could not be completed."); break;
        case BatchStatus::Cancelled: state = Tr(L"cancelled", L"Operation cancelled."); break;
        case BatchStatus::NotRun: state = Tr(L"batch_not_run", L"Not run"); break;
        }
        report += job.name + L" — " + state + L"\r\n";
        for (const auto& input : job.inputs) {
            report += L"  " + input.path;
            if (input.archiveEntry) report += L" [" + std::wstring(input.archiveEntry->path.GetString()) + L"]";
            report += L"\r\n";
        }
        for (size_t index = 0; index < job.outputs.size(); ++index) {
            const auto& output = job.outputs[index];
            const auto label = job.status == BatchStatus::Ready ? Tr(L"batch_output", L"Planned output") :
                index < job.published.size() ? Tr(L"published_files", L"Published files") :
                Tr(L"unpublished_files", L"Unpublished files");
            report += L"  " + label + L" — " + (index < job.published.size() ? job.published[index] : output.path);
            if (output.estimatedBytes)
                report += L" · " + Tr(L"split_size_estimate", L"Estimated size (UTF-8 bytes)") + L" " + std::to_wstring(output.estimatedBytes);
            if (output.exceedsTarget)
                report += L" — " + Tr(L"split_size_exceeded", L"This part exceeds the target size. Its sections and dependencies must stay together.");
            report += L"\r\n";
        }
        if (!job.detail.empty()) report += job.detail + L"\r\n";
        for (const auto& warning : job.warnings) report += warning + L"\r\n";
    }
    return report;
}

const Profile& BatchProfile(const std::vector<Profile>& profiles, const std::wstring& name, bool split)
{
    const auto selected = std::find_if(profiles.begin(), profiles.end(), [&](const Profile& profile) {
        return profile.split == split && WindowsEqual(profile.name, name);
    });
    if (selected == profiles.end()) throw Error{Tr(L"choose_profile", L"Choose a saved profile.")};
    if (!split && selected->mergeCover == CoverMode::External)
        throw Error{Tr(L"batch_external_cover", L"Choose a batch profile that uses a cover from the input books or omits the cover.")};
    if (split && (selected->splitMode == SplitPickMode::Manual || selected->splitMode == SplitPickMode::Groups))
        throw Error{Tr(L"batch_split_mode", L"Batch splitting needs top-level, depth or size settings.")};
    return *selected;
}

void RunBatchJobs(const BatchRoots& roots, std::vector<BatchJob>& jobs, const std::wstring& schema, bool split, const Cancel& cancel,
    const std::atomic_bool& cancelled, const OperationProgress& progress,
    const std::function<void(size_t)>& startStep, const std::function<void()>& finishStep)
{
    const BatchExecution execution(roots);
    for (size_t index = 0; index < jobs.size(); ++index) {
        startStep(index);
        auto& entry = jobs[index];
        if (entry.status == BatchStatus::Ready) {
            if (cancel()) {
                entry.status = BatchStatus::NotRun;
                continue;
            }
            try { ExecuteBatchJob(entry, schema, split, cancel, cancelled, progress, &execution); }
            catch (const BatchDirectoryError&) {
                entry.status = BatchStatus::Failed;
                for (size_t next = index + 1; next < jobs.size(); ++next)
                    if (jobs[next].status == BatchStatus::Ready) jobs[next].status = BatchStatus::NotRun;
                throw;
            } catch (const Error& error) {
                entry.status = BatchStatus::Failed;
                entry.detail = error.message;
            } catch (const _com_error& error) {
                if (error.Error() == HRESULT_FROM_WIN32(ERROR_CANCELLED)) entry.status = BatchStatus::Cancelled;
                else {
                    entry.status = BatchStatus::Failed;
                    entry.detail = ComError(error);
                }
            }
        }
        finishStep();
    }
}

int BatchDirectoryExitCode(const std::vector<BatchJob>& jobs)
{
    return std::any_of(jobs.begin(), jobs.end(), [](const BatchJob& entry) { return !entry.published.empty(); }) ? 1 : 2;
}

bool WriteBatchMessage(DWORD stream, const std::wstring& message)
{
    if (message.empty()) return true;
    if (message.size() > INT_MAX) return false;
    const int length = static_cast<int>(message.size());
    const int size = ::WideCharToMultiByte(CP_UTF8, 0, message.data(), length, nullptr, 0, nullptr, nullptr);
    if (!size) return false;
    std::string bytes(size, '\0');
    if (!::WideCharToMultiByte(CP_UTF8, 0, message.data(), length, bytes.data(), size, nullptr, nullptr))
        return false;
    const auto handle = ::GetStdHandle(stream);
    size_t offset = 0;
    while (offset < bytes.size()) {
        DWORD written = 0;
        const auto count = static_cast<DWORD>((std::min)(bytes.size() - offset, size_t{65536}));
        if (!::WriteFile(handle, bytes.data() + offset, count, &written, nullptr) || !written) return false;
        offset += written;
    }
    return true;
}

struct MergeDraft
{
    SourceRevision revision;
    bool included = true;
    std::wstring title;
    std::vector<bool> selected;
    std::vector<std::vector<size_t>> siblings;
    std::map<size_t, std::vector<std::wstring>> groups;
    std::vector<MergeLinkRepair> linkRepairs;
};

struct MergeReviewItem
{
    size_t book;
    MergeLinkIssue issue;
};

std::wstring MergeLinkKindLabel(InternalLinkKind kind)
{
    switch (kind)
    {
    case InternalLinkKind::Text: return Tr(L"link_type_text", L"Text link");
    case InternalLinkKind::Image: return Tr(L"link_type_image", L"Image link");
    case InternalLinkKind::Note: return Tr(L"link_type_note", L"Note link");
    default: return Tr(L"link_type_other", L"Internal link");
    }
}

class MergeLinkReviewDialog
{
    enum : int { Issues = 101, Description, Retarget, Unwrap };
    const std::vector<MergeReviewItem>& items;
    const std::vector<std::wstring>& labels;
    HWND window = nullptr;
    const DialogCapture& capture;

    void Control(LPCWSTR kind, const std::wstring& label, DWORD style, int id, RECT rect)
    {
        ::MapDialogRect(window, &rect);
        const auto control = ::CreateWindowExW(kind == std::wstring_view(L"BUTTON") ? 0 : WS_EX_CLIENTEDGE,
            kind, label.c_str(), style | WS_CHILD | WS_VISIBLE | WS_TABSTOP, rect.left, rect.top,
            rect.right - rect.left, rect.bottom - rect.top, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
            _Module.GetResourceInstance(), nullptr);
        if (!control) throw _com_error(HRESULT_FROM_WIN32(::GetLastError()));
        ::SendMessageW(control, WM_SETFONT, ::SendMessageW(window, WM_GETFONT, 0, 0), FALSE);
    }

    void Select()
    {
        const auto index = ::SendDlgItemMessageW(window, Issues, LB_GETCURSEL, 0, 0);
        if (index == LB_ERR) return;
        const auto& item = items[static_cast<size_t>(index)];
        const auto& issue = item.issue;
        const auto details = labels[item.book] + L"\r\n" + MergeLinkKindLabel(issue.kind) +
            L"  #" + issue.target + L"\r\n" + issue.section + L"\r\n" + issue.excerpt + L"\r\n\r\n" +
            issue.message + L"\r\n" + Tr(L"merge_link_output_only", L"Changes apply to the merged output only.");
        ::SetDlgItemTextW(window, Description, details.c_str());
        ::EnableWindow(::GetDlgItem(window, Unwrap), issue.canUnlink);
    }

    void Init()
    {
        ::SetWindowTextW(window, Tr(L"merge_link_check", L"Check links").c_str());
        Control(L"LISTBOX", {}, LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | WS_VSCROLL, Issues, {8, 8, 362, 96});
        Control(L"EDIT", {}, ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | WS_VSCROLL, Description, {8, 102, 362, 185});
        Control(L"BUTTON", Tr(L"merge_link_target", L"Choose new ID…"), BS_PUSHBUTTON, Retarget, {8, 193, 122, 209});
        Control(L"BUTTON", Tr(L"merge_link_unwrap", L"Convert to text…"), BS_PUSHBUTTON, Unwrap, {126, 193, 247, 209});
        Control(L"BUTTON", Tr(L"close", L"Close"), BS_DEFPUSHBUTTON, IDCANCEL, {262, 193, 362, 209});
        for (const auto& item : items) {
            const auto label = labels[item.book] + L" — #" + item.issue.target;
            ::SendDlgItemMessageW(window, Issues, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str()));
        }
        ::SendDlgItemMessageW(window, Issues, LB_SETCURSEL, 0, 0);
        ThemeManager::ApplyToWindow(window);
        Select();
        if (capture) {
            ::ShowWindow(window, SW_SHOWNORMAL);
            const bool saved = capture(window, L"merge-link-review");
            ::EndDialog(window, saved ? IDCANCEL : -1);
        }
    }

    static INT_PTR CALLBACK Proc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
    {
        auto* self = reinterpret_cast<MergeLinkReviewDialog*>(::GetWindowLongPtrW(hwnd, DWLP_USER));
        if (message == WM_INITDIALOG) {
            self = reinterpret_cast<MergeLinkReviewDialog*>(lParam);
            self->window = hwnd;
            ::SetWindowLongPtrW(hwnd, DWLP_USER, reinterpret_cast<LONG_PTR>(self));
        }
        if (!self) return FALSE;
        try {
            if (message == WM_INITDIALOG) { self->Init(); return TRUE; }
            if (message == WM_COMMAND && LOWORD(wParam) == IDYES) {
                ::EndDialog(hwnd, IDYES);
                return TRUE;
            }
            if (message == WM_CLOSE || (message == WM_COMMAND && LOWORD(wParam) == IDCANCEL)) {
                ::EndDialog(hwnd, IDCANCEL);
                return TRUE;
            }
            if (message == WM_COMMAND) {
                const int command = LOWORD(wParam);
                if (command == Issues && HIWORD(wParam) == LBN_SELCHANGE) self->Select();
                if (command == Retarget || command == Unwrap) {
                    const auto selected = ::SendDlgItemMessageW(hwnd, Issues, LB_GETCURSEL, 0, 0);
                    if (selected != LB_ERR && (command == Retarget ||
                        self->items[static_cast<size_t>(selected)].issue.canUnlink)) {
                        self->choice = static_cast<size_t>(selected);
                        self->unwrap = command == Unwrap;
                        ::EndDialog(hwnd, IDOK);
                    }
                }
                return TRUE;
            }
        } catch (...) {
            ::EndDialog(hwnd, -1);
        }
        return FALSE;
    }

public:
    size_t choice{};
    bool unwrap{};

    MergeLinkReviewDialog(const std::vector<MergeReviewItem>& issues, const std::vector<std::wstring>& names,
        const DialogCapture& captureDialog)
        : items(issues), labels(names), capture(captureDialog) {}

    bool Show(HWND owner)
    {
#pragma pack(push, 2)
        struct TemplateData {
            DLGTEMPLATE dialog;
            WORD menu = 0, windowClass = 0, caption = 0;
            WORD fontSize = 9;
            wchar_t fontName[13] = L"MS Shell Dlg";
        };
#pragma pack(pop)
        alignas(DWORD) TemplateData data = {};
        data.dialog.style = WS_POPUP | WS_CAPTION | WS_SYSMENU | DS_SETFONT | DS_CENTER | DS_MODALFRAME;
        data.dialog.cx = 370;
        data.dialog.cy = 217;
        const auto response = ::DialogBoxIndirectParamW(_Module.GetResourceInstance(), &data.dialog, owner, Proc,
            reinterpret_cast<LPARAM>(this));
        if (response == -1) throw _com_error(E_FAIL);
        return response == IDOK;
    }
};

struct OutlineRef
{
    size_t book = NoSection;
    size_t section = NoSection;
    size_t group = NoSection;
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
        StylePolicy, StyleWarning, FieldCaption, SourceBooks, SourceSummary,
        MoreFields, TitleLabel, BasicTitle, AuthorsLabel, BasicAuthors, CreatorLabel, BasicCreator, NamesHint };
    HWND window = nullptr;
    HFONT font = nullptr;
    struct AuthorValue {
        std::wstring name, xml;
    };
    static constexpr MetadataField basicFields[] = {
        MetadataField::Title, MetadataField::Authors, MetadataField::DocumentAuthors};
    static constexpr int basicControls[] = {BasicTitle, BasicAuthors, BasicCreator};
    bool detailed = false;
    size_t selected = 0;
    std::vector<AuthorValue> authors, creators;
    MetadataValues defaults;
    MergeMetadataOptions options;
    MergeCoverOptions cover;
    MergeStylesheetOptions styles;
    bool deduplicate;
    std::vector<std::pair<size_t, std::wstring>> coverBooks;
    std::vector<std::pair<size_t, std::wstring>> styleBooks;
    std::function<MetadataValues(AnnotationMode)> preview;
    std::function<SourceMetadataSummary(SourceMetadataMode)> sourcePreview;
    std::function<void(MetadataEditor&)> testProbe;
    std::map<int, std::wstring> tooltipText;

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

    void CreateTooltips()
    {
        const auto tips = ::CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr, WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX,
            0, 0, 0, 0, window, nullptr, _Module.GetResourceInstance(), nullptr);
        if (!tips) return;
        ::SendMessageW(tips, TTM_SETMAXTIPWIDTH, 0, UiMetrics::ScaleForDpi(320, UiMetrics::DpiForWindow(window)));
        const auto add = [&](int id, LPCWSTR suffix, LPCWSTR fallback) {
            auto& text = tooltipText.emplace(id, Tr(suffix, fallback)).first->second;
            TOOLINFOW info{};
            info.cbSize = sizeof(info);
            info.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
            info.hwnd = window;
            info.uId = reinterpret_cast<UINT_PTR>(Control(id));
            info.lpszText = text.data();
            ::SendMessageW(tips, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&info));
        };
        add(Annotation, L"tip_annotation", L"Use the primary annotation, combine annotations, generate contents, or omit it.");
        add(MainCover, L"tip_merge_cover", L"Choose a source cover, an external image, or no cover.");
        add(OtherCovers, L"tip_other_covers", L"Insert other covers before each book, keep them as attachments, or omit unreferenced covers.");
        add(StylePolicy, L"tip_styles", L"Choose what to do when CSS differs. Applying one book’s CSS may change the appearance of other books.");
        add(ResetField, L"tip_reset_field", L"Restore the generated value of the selected field only.");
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
        if (detailed) SaveField();
        auto image = std::make_shared<CoverImage>(LoadCoverImage(result.paths.front()));
        cover.mode = CoverMode::External;
        cover.external = std::move(image);
        ::SendDlgItemMessageW(window, MainCover, CB_SETCURSEL, 2, 0);
        ShowField();
    }

    static std::vector<AuthorValue> ReadAuthors(const std::wstring& value)
    {
        if (value.empty()) return {};
        const auto start = value.find_first_not_of(L" \t\r\n");
        if (start == std::wstring::npos) return {};
        // A creator may already have been saved as a plain name by an older profile.
        if (value[start] != L'<') return {{value, {}}};
        const auto document = Load({{}, std::wstring(L"<FictionBook xmlns='http://www.gribuser.ru/xml/fictionbook/2.0'")
            + L" xmlns:xlink='http://www.w3.org/1999/xlink' xmlns:l='http://www.w3.org/1999/xlink'"
            L" xmlns:link='http://www.w3.org/1999/xlink'>" + value + L"</FictionBook>"});
        std::vector<AuthorValue> result;
        for (auto node = document->documentElement->firstChild; node; node = node->nextSibling) {
            if (node->nodeType != MSXML2::NODE_ELEMENT) continue;
            const auto part = [&](LPCWSTR name) {
                const auto child = node->selectSingleNode(name);
                CString text(child ? static_cast<LPCWSTR>(child->text) : L"");
                text.Trim();
                text.Replace(L"\r", L" ");
                text.Replace(L"\n", L" ");
                return std::wstring(text.GetString());
            };
            auto name = part(L"*[local-name()='nickname']");
            if (name.empty()) {
                for (const auto* key : {L"*[local-name()='first-name']", L"*[local-name()='middle-name']",
                    L"*[local-name()='last-name']"}) {
                    const auto word = part(key);
                    if (word.empty()) continue;
                    if (!name.empty()) name += L' ';
                    name += word;
                }
            }
            if (name.empty()) name = part(L"*[local-name()='email']");
            if (name.empty()) name = part(L"*[local-name()='home-page']");
            result.push_back({std::move(name), static_cast<LPCWSTR>(node->xml)});
        }
        return result;
    }

    static std::wstring WriteAuthors(const std::wstring& value, const std::vector<AuthorValue>& previous)
    {
        std::wstring result;
        std::vector<bool> used(previous.size());
        for (size_t start = 0; start < value.size();) {
            const size_t end = value.find(L'\n', start);
            CString line(value.substr(start, end == std::wstring::npos ? end : end - start).c_str());
            line.Trim();
            if (!line.IsEmpty()) {
                size_t index = 0;
                for (; index < previous.size(); ++index) {
                    if (used[index] || previous[index].name != line.GetString()) continue;
                    used[index] = true;
                    break;
                }
                if (!result.empty()) result += L"\r\n";
                if (index < previous.size() && !previous[index].xml.empty()) result += previous[index].xml;
                else {
                    line.Replace(L"&", L"&amp;");
                    line.Replace(L"<", L"&lt;");
                    line.Replace(L">", L"&gt;");
                    result += L"<author><nickname>" + std::wstring(line.GetString()) + L"</nickname></author>";
                }
            }
            if (end == std::wstring::npos) break;
            start = end + 1;
        }
        return result;
    }

    void ShowBasicFields()
    {
        const auto value = [&](MetadataField field) -> const std::wstring& {
            const auto index = static_cast<size_t>(field);
            return options.edits[index] ? *options.edits[index] : defaults[index];
        };
        const auto showNames = [&](int control, const std::vector<AuthorValue>& people) {
            std::wstring names;
            for (const auto& person : people) {
                if (!names.empty()) names += L"\r\n";
                names += person.name;
            }
            ::SetDlgItemTextW(window, control, names.c_str());
        };
        authors = ReadAuthors(value(MetadataField::Authors));
        creators = ReadAuthors(value(MetadataField::DocumentAuthors));
        ::SetDlgItemTextW(window, BasicTitle, value(MetadataField::Title).c_str());
        showNames(BasicAuthors, authors);
        showNames(BasicCreator, creators);
        for (const int id : basicControls) ::SendDlgItemMessageW(window, id, EM_SETMODIFY, FALSE, 0);
    }

    std::wstring ReadText(int id) const
    {
        const auto control = Control(id);
        const int length = ::GetWindowTextLengthW(control);
        std::wstring text(static_cast<size_t>(length) + 1, L'\0');
        text.resize(static_cast<size_t>(::GetWindowTextW(control, text.data(), length + 1)));
        return text;
    }

    void SaveBasicFields()
    {
        auto updated = options.edits;
        for (size_t i = 0; i < _countof(basicControls); ++i) {
            if (!::SendDlgItemMessageW(window, basicControls[i], EM_GETMODIFY, 0, 0)) continue;
            const auto field = basicFields[i];
            const auto index = static_cast<size_t>(field);
            auto text = ReadText(basicControls[i]);
            if (field == MetadataField::Authors) text = WriteAuthors(text, authors);
            if (field == MetadataField::DocumentAuthors) text = WriteAuthors(text, creators);
            CheckMetadataEdit(field, text);
            if (text == defaults[index]) updated[index].reset();
            else updated[index] = std::move(text);
        }
        options.edits = std::move(updated);
    }

    void SetDetails(bool show)
    {
        for (int id : {Field, Value, Hint, ResetField, FieldCaption})
            ::ShowWindow(Control(id), show ? SW_SHOW : SW_HIDE);
        for (int id : {TitleLabel, BasicTitle, AuthorsLabel, BasicAuthors, CreatorLabel, BasicCreator, NamesHint})
            ::ShowWindow(Control(id), show ? SW_HIDE : SW_SHOW);
        const auto label = show ? Tr(L"metadata_basic_fields", L"Basic fields") :
            Tr(L"metadata_more_fields", L"More details…");
        ::SetDlgItemTextW(window, MoreFields, label.c_str());
        detailed = show;
        if (show) ShowField();
        else ShowBasicFields();
    }

    void ShowField()
    {
        const bool readonly = ReadOnly();
        const auto& edit = options.edits[selected];
        const auto field = static_cast<MetadataField>(selected);
        const auto fieldLength = ::SendDlgItemMessageW(window, Field, CB_GETLBTEXTLEN, selected, 0);
        if (fieldLength >= 0) {
            std::wstring fieldName(static_cast<size_t>(fieldLength) + 1, L'\0');
            const auto copied = ::SendDlgItemMessageW(window, Field, CB_GETLBTEXT, selected,
                reinterpret_cast<LPARAM>(fieldName.data()));
            if (copied >= 0) fieldName.resize(static_cast<size_t>(copied));
            const auto mode = readonly ? Tr(L"metadata_preview_value", L"Preview") :
                Tr(L"metadata_edit_value", L"Editable value");
            ::SetDlgItemTextW(window, FieldCaption, (fieldName + L" — " + mode).c_str());
        }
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
        else if (field == MetadataField::DocumentAuthors)
            hint = Tr(L"metadata_creator_hint", L"Enter a creator name or FB2 author elements.");
        else if (field == MetadataField::SourceUrls)
            hint = Tr(L"metadata_url_hint", L"Enter one source URL per line.");
        else if (field != MetadataField::Title && field != MetadataField::Language && field != MetadataField::Keywords &&
            field != MetadataField::SourceOcr && field != MetadataField::ProgramUsed)
            hint = Tr(L"metadata_xml_hint", L"Edit FB2 XML elements. Use empty content to remove an optional field.");
        ::SetDlgItemTextW(window, Hint, hint.c_str());
    }

    void ShowSourceSummary(SourceMetadataMode mode)
    {
        const auto summary = sourcePreview(mode);
        auto text = Tr(L"metadata_books", L"Works") + L": " + std::to_wstring(summary.books) + L" · " +
            Tr(L"metadata_authors", L"Authors") + L": " + std::to_wstring(summary.authors) + L" · " +
            Tr(L"metadata_translators", L"Translators") + L": " + std::to_wstring(summary.translators);
        if (mode == SourceMetadataMode::Brief)
            text += L"\r\n" + Tr(L"metadata_source_brief_fields",
                L"Saved: titles, authors, translators, series, year and source ID.");
        else if (mode == SourceMetadataMode::Detailed)
            text += L"\r\n" + Tr(L"metadata_source_detailed_fields",
                L"Saved: book and original metadata, publication details and shareable document metadata.");
        for (const auto& warning : summary.warnings) text += L"\r\n" + warning;
        ::SetDlgItemTextW(window, SourceSummary, text.c_str());
    }

    void SaveField()
    {
        if (ReadOnly() || !::SendDlgItemMessageW(window, Value, EM_GETMODIFY, 0, 0)) return;
        auto value = ReadText(Value);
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
        Add(L"STATIC", Tr(L"sort_title", L"Book title"), SS_NOPREFIX, TitleLabel, {8, 10, 130, 24});
        Add(L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL, BasicTitle, {136, 8, 347, 25}, WS_EX_CLIENTEDGE);
        Add(L"STATIC", Tr(L"metadata_authors", L"Authors"), SS_NOPREFIX, AuthorsLabel, {8, 34, 130, 48});
        Add(L"EDIT", L"", WS_TABSTOP | ES_MULTILINE | ES_WANTRETURN | ES_AUTOVSCROLL | WS_VSCROLL, BasicAuthors,
            {136, 30, 347, 57}, WS_EX_CLIENTEDGE);
        Add(L"STATIC", Tr(L"metadata_creator", L"E-book creator"), SS_NOPREFIX, CreatorLabel, {8, 66, 130, 80});
        Add(L"EDIT", L"", WS_TABSTOP | ES_MULTILINE | ES_WANTRETURN | ES_AUTOVSCROLL | WS_VSCROLL, BasicCreator,
            {136, 62, 347, 89}, WS_EX_CLIENTEDGE);
        Add(L"STATIC", Tr(L"metadata_names_hint", L"Enter one name per line. New or renamed entries are saved as nicknames."),
            SS_NOPREFIX, NamesHint, {8, 93, 347, 112});
        Add(L"COMBOBOX", L"", choice, Field, {8, 8, 347, 124});
        AddChoices(Field, {Tr(L"sort_title", L"Book title"), Tr(L"metadata_authors", L"Authors"),
            Tr(L"metadata_genres", L"Genres"), Tr(L"language", L"Language"), Tr(L"metadata_keywords", L"Keywords"),
            Tr(L"metadata_series", L"Series and number"), Tr(L"metadata_annotation", L"Annotation"),
            Tr(L"metadata_cover", L"Cover"), Tr(L"metadata_publication", L"Publication"),
            Tr(L"metadata_creator", L"E-book creator"), Tr(L"metadata_source_urls", L"Source URLs"),
            Tr(L"metadata_source_ocr", L"OCR source"), Tr(L"metadata_program_used", L"Program used")}, selected);
        Add(L"STATIC", L"", SS_NOPREFIX | SS_ENDELLIPSIS, FieldCaption, {8, 29, 347, 41});
        Add(L"STATIC", L"", SS_NOPREFIX, Hint, {8, 43, 347, 62});
        Add(L"EDIT", L"", WS_TABSTOP | WS_HSCROLL | WS_VSCROLL | ES_AUTOHSCROLL | ES_AUTOVSCROLL |
            ES_MULTILINE | ES_WANTRETURN, Value, {8, 63, 347, 111}, WS_EX_CLIENTEDGE);
        ::SendDlgItemMessageW(window, Value, EM_LIMITTEXT, 0x7ffffff0, 0);
        Add(L"BUTTON", Tr(L"metadata_reset_field", L"Reset field"), WS_TABSTOP | BS_PUSHBUTTON, ResetField, {184, 116, 347, 133});
        Add(L"BUTTON", Tr(L"metadata_more_fields", L"More details…"), WS_TABSTOP | BS_PUSHBUTTON,
            MoreFields, {8, 116, 177, 133});
        Add(L"COMBOBOX", L"", choice, Annotation, {8, 139, 347, 235});
        AddChoices(Annotation, {Tr(L"annotation_primary", L"Primary annotation"),
            Tr(L"annotation_combined", L"Combine annotations"), Tr(L"annotation_contents", L"List included works"),
            Tr(L"annotation_empty", L"Empty annotation")}, static_cast<size_t>(options.annotation));
        Add(L"STATIC", Tr(L"metadata_cover", L"Cover"), SS_NOPREFIX, 0, {8, 161, 169, 173});
        Add(L"STATIC", Tr(L"other_covers", L"Other covers"), SS_NOPREFIX, 0, {175, 161, 347, 173});
        Add(L"COMBOBOX", L"", choice, MainCover, {8, 174, 169, 269});
        Add(L"COMBOBOX", L"", choice, OtherCovers, {175, 174, 347, 269});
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
        Add(L"STATIC", L"", SS_NOPREFIX | SS_PATHELLIPSIS, CoverStatus, {8, 197, 247, 211});
        Add(L"BUTTON", Tr(L"cover_choose_file", L"Choose image…"), WS_TABSTOP | BS_PUSHBUTTON,
            CoverFile, {252, 194, 347, 212});
        Add(L"STATIC", Tr(L"style_policy", L"Styles"), SS_NOPREFIX, 0, {8, 221, 118, 235});
        Add(L"COMBOBOX", L"", choice, StylePolicy, {124, 218, 347, 308});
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
        Add(L"STATIC", L"", SS_NOPREFIX, StyleWarning, {8, 238, 347, 256});
        Add(L"STATIC", Tr(L"metadata_source_books", L"Source book information"), SS_NOPREFIX, 0, {8, 258, 145, 276});
        Add(L"COMBOBOX", L"", choice, SourceBooks, {150, 257, 347, 326});
        AddChoices(SourceBooks, {SourceMetadataModeText(SourceMetadataMode::None),
            SourceMetadataModeText(SourceMetadataMode::Brief), SourceMetadataModeText(SourceMetadataMode::Detailed)},
            static_cast<size_t>(options.sourceBooks));
        Add(L"EDIT", L"", ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | WS_VSCROLL, SourceSummary,
            {8, 278, 347, 306}, WS_EX_CLIENTEDGE);
        Add(L"BUTTON", FbeLoadRuntimeStringByKey(L"fbe.messagebox.ok", L"OK").GetString(),
            WS_TABSTOP | BS_DEFPUSHBUTTON, IDOK, {211, 311, 277, 328});
        Add(L"BUTTON", Tr(L"cancel", L"Cancel"), WS_TABSTOP | BS_PUSHBUTTON, IDCANCEL, {281, 311, 347, 328});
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
        ShowSourceSummary(options.sourceBooks);
        ShowField();
        SetDetails(false);
        if (!warning.empty()) ::SetDlgItemTextW(window, StyleWarning, warning.c_str());
        ThemeManager::ApplyToWindow(window);
        CreateTooltips();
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
            if (detailed) SaveField();
            else SaveBasicFields();
            ::EndDialog(window, IDOK);
            return;
        }
        if (id == MoreFields) {
            if (detailed) SaveField();
            else SaveBasicFields();
            SetDetails(!detailed);
            return;
        }
        if (id == CoverFile) { ChooseCover(); return; }
        if (id == ResetField) { options.edits[selected].reset(); ShowField(); return; }
        if (HIWORD(wParam) != CBN_SELCHANGE ||
            (id != Field && id != Annotation && id != MainCover && id != OtherCovers && id != StylePolicy &&
                id != SourceBooks)) return;
        const auto value = ::SendDlgItemMessageW(window, id, CB_GETCURSEL, 0, 0);
        if (value < 0) return;
        try
        {
            if (detailed) SaveField();
            if (id == Field) selected = static_cast<size_t>(value);
            else if (id == SourceBooks) {
                const auto mode = static_cast<SourceMetadataMode>(value);
                ShowSourceSummary(mode);
                options.sourceBooks = mode;
            }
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
            ::SendDlgItemMessageW(window, SourceBooks, CB_SETCURSEL, static_cast<WPARAM>(options.sourceBooks), 0);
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
        std::vector<std::pair<size_t, std::wstring>> styleSources, std::function<MetadataValues(AnnotationMode)> getPreview,
        std::function<SourceMetadataSummary(SourceMetadataMode)> getSourcePreview)
        : options(std::move(initial.metadata)), cover(std::move(initial.cover)), styles(initial.styles),
          deduplicate(initial.deduplicate), coverBooks(std::move(covers)), styleBooks(std::move(styleSources)),
          preview(std::move(getPreview)), sourcePreview(std::move(getSourcePreview)) {}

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
        data.dialog.cy = 338;
        const auto response = ::DialogBoxIndirectParamW(_Module.GetResourceInstance(), &data.dialog, owner, Proc,
            reinterpret_cast<LPARAM>(this));
        if (response == -1) throw _com_error(HRESULT_FROM_WIN32(::GetLastError()));
        if (response != IDOK) return false;
        result = {std::move(options), std::move(cover), styles, deduplicate};
        return true;
    }

    static bool Test(HWND owner, const std::vector<const BookInfo*>& included, const DialogCapture& capture)
    {
        const auto authorsField = static_cast<size_t>(MetadataField::Authors);
        const auto creatorField = static_cast<size_t>(MetadataField::DocumentAuthors);
        const auto titleField = static_cast<size_t>(MetadataField::Title);
        MergeEditorOptions initial;
        initial.metadata.edits[authorsField] = L"<author><first-name>Example</first-name><last-name>Writer</last-name>"
            L"<email>writer@example.com</email><!-- retained --></author>";
        initial.metadata.edits[creatorField] = L"Legacy creator";
        MetadataEditor editor(std::move(initial), {{1, L"Other book"}}, {{1, L"Other book"}}, [&](AnnotationMode mode) {
            return PreviewMergeMetadata(included, 0, mode);
        }, [&](SourceMetadataMode mode) {
            return PreviewSourceMetadata(included, mode);
        });
        bool basicsVisible = false, authorsRetained = false, xmlVisible = false, switchedBack = false;
        bool readOnly = false, styleWarningShown = false, captured = !capture;
        editor.testProbe = [&](MetadataEditor& probe) {
            ::SendDlgItemMessageW(probe.window, SourceBooks, CB_SETCURSEL, static_cast<WPARAM>(SourceMetadataMode::Detailed), 0);
            probe.Command(MAKEWPARAM(SourceBooks, CBN_SELCHANGE));
            if (capture) {
                ::ShowWindow(probe.window, SW_SHOWNORMAL);
                captured = capture(probe.window, L"metadata");
            }
            const auto visible = [&](int id) { return (::GetWindowLongPtrW(probe.Control(id), GWL_STYLE) & WS_VISIBLE) != 0; };
            basicsVisible = visible(BasicTitle) && visible(BasicAuthors) && visible(BasicCreator) && !visible(Value) &&
                probe.ReadText(BasicAuthors) == L"Example Writer" && probe.ReadText(BasicCreator) == L"Legacy creator";
            const auto enter = [&](int id, LPCWSTR value) {
                ::SetDlgItemTextW(probe.window, id, value);
                ::SendDlgItemMessageW(probe.window, id, EM_SETMODIFY, TRUE, 0);
            };
            enter(BasicTitle, L"Dialog result");
            enter(BasicAuthors, L"Example Writer\r\nAdded <&> Author");
            probe.Command(MoreFields);
            xmlVisible = !visible(BasicTitle) && visible(Field) && visible(Value);
            ::SendDlgItemMessageW(probe.window, Field, CB_SETCURSEL, authorsField, 0);
            probe.Command(MAKEWPARAM(Field, CBN_SELCHANGE));
            const auto xml = probe.ReadText(Value);
            authorsRetained = xml.find(L"<first-name>Example</first-name>") != std::wstring::npos &&
                xml.find(L"writer@example.com") != std::wstring::npos && xml.find(L"<!-- retained -->") != std::wstring::npos &&
                xml.find(L"Added &lt;&amp;&gt; Author") != std::wstring::npos;
            ::SendDlgItemMessageW(probe.window, Field, CB_SETCURSEL, creatorField, 0);
            probe.Command(MAKEWPARAM(Field, CBN_SELCHANGE));
            enter(Value, L"<author><nickname>New creator</nickname></author>");
            probe.Command(MoreFields);
            switchedBack = visible(BasicCreator) && !visible(Value) && probe.ReadText(BasicCreator) == L"New creator" &&
                probe.ReadText(BasicTitle) == L"Dialog result";
            probe.Command(MoreFields);
            if (capture) captured = capture(probe.window, L"metadata-xml") && captured;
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
            ::SendDlgItemMessageW(probe.window, StylePolicy, CB_SETCURSEL, 3, 0);
            probe.Command(MAKEWPARAM(StylePolicy, CBN_SELCHANGE));
            styleWarningShown = ::GetWindowTextLengthW(probe.Control(StyleWarning)) > 0;
            probe.Command(IDOK);
        };
        MergeEditorOptions saved;
        return editor.Show(owner, saved) && captured && basicsVisible && authorsRetained && xmlVisible && switchedBack &&
            !saved.deduplicate && styleWarningShown &&
            saved.styles.policy == StylesheetPolicy::OtherBook && saved.styles.source == 1 &&
            readOnly && saved.metadata.annotation == AnnotationMode::Contents && saved.metadata.sourceBooks == SourceMetadataMode::Detailed &&
            saved.cover.mode == CoverMode::OtherBook && saved.cover.source == 1 && saved.cover.otherCovers == OtherCoverMode::KeepBinary &&
            saved.metadata.edits[titleField] == L"Dialog result" &&
            saved.metadata.edits[creatorField] == L"<author><nickname>New creator</nickname></author>";
    }
};

struct Summary
{
    std::vector<std::wstring> files, warnings;
    std::vector<std::pair<std::wstring, std::wstring>> idChanges;
    std::wstring error, unsupportedNote;
    size_t errorSource = NoSection;
    BinaryDeduplication deduplication;
    std::optional<NoteNumbering> noteNumbering;
    std::optional<SourceMetadataSummary> sourceMetadata;
    size_t sections = 0, notes = 0, images = 0, renamed = 0, auxiliaryBodies = 0;
    size_t prepared = 0, preparedSections = 0, preparedNotes = 0, preparedImages = 0;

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
        if (result.noteNumbering) noteNumbering = result.noteNumbering;
        if (result.sourceMetadata) sourceMetadata = std::move(result.sourceMetadata);
    }
};

class Dialog
{
    HWND window = nullptr;
    HFONT font = nullptr;
    HICON smallIcon = nullptr, largeIcon = nullptr;
    HWND tooltips = nullptr;
    std::map<int, std::wstring> tooltipText;
    bool split;
    Source current;
    std::wstring schema, settings;
    std::vector<Source> sources;
    std::vector<BookInfo> books;
    std::vector<SourceRevision> revisions;
    std::vector<Profile> profiles;
    size_t metadata = 0;
    std::wstring profileRevision, mergeFolder, opened, report;
    size_t profileDepth = 1;
    std::optional<BookSort> profileSort;
    ProfileLinks profileLinks = ProfileLinks::Strict;
    bool pendingProfileSort = false, pendingProfileLinks = false, confirmOverwrite = true;
    bool profilesValid = true, ready = false, initializing = false, mergeZip = false;
    std::vector<std::wstring> published;

    enum class Job { None, FolderScan, Analysis, ReviewMergeLinks, PlanSplitSize, CheckSplit, InspectSplitLinks,
        AdjustLinks, PrepareExport, Export, BatchPlan, BatchRun };
    Job job = Job::None;
    std::thread worker;
    std::atomic<bool> cancelled = false, done = false;
    std::atomic<size_t> step = 0;
    std::atomic<size_t> completedSteps = 0;
    std::atomic<Phase> phase = Phase::Analyze;
    std::vector<std::wstring> progressNames;
    std::vector<BookInfo> analyzed;
    std::vector<SourceRevision> analyzedRevisions;
    std::vector<std::wstring> discovered, unreadable;
    std::vector<std::wstring> sourceScanWarnings;
    std::vector<Output> targets;
    std::vector<BatchJob> batchJobs;
    BatchRoots batchRoots;
    std::wstring batchPreview;
    bool batchActive = false, batchReady = false;
    std::vector<CheckedPart> checkedParts;
    std::vector<SizedSplitPart> sizedSplitParts;
    SplitLinkAction linkAction = SplitLinkAction::Combine;
    SplitLinkAdjustment adjustedLinks;
    std::optional<SplitLinkInspection> splitLinkInspection;
    std::wstring splitLinkError;
    std::wstring operationError;
    bool noteRetryAvailable = false;
    std::vector<Output> reportOutputs;
    std::vector<std::pair<size_t, Output>> excludedOutputs;
    std::wstring reportStarted;
    std::wstring reportOptions;
    size_t failedOutput = NoSection;
    std::vector<std::vector<SplitLinkRemoval>> approvedUnlinks;
    std::vector<std::wstring> approvedRemovals;
    std::vector<MergeReviewItem> mergeReview;
    std::optional<std::pair<size_t, MergeLinkRepair>> pendingMergeRepair;
    SplitPatternHistory recentPatterns, enteredPatterns;
    std::array<bool, 2> editedPatterns{};
    Summary summary;
    struct BibliographyPreview {
        std::vector<std::pair<std::wstring, bool>> sources;
        SourceMetadataMode mode;
        SourceMetadataSummary summary;
    };
    std::optional<BibliographyPreview> bibliographyPreview;
    bool destinationNeedsReview = false;
    struct PositionedControl { HWND handle; };
    std::vector<PositionedControl> widgets;
    RECT baseClient{}, baseWindow{};
    UINT dpi = 0;
    UINT layoutDpi = 0;
    std::function<void(Dialog&)> sourceListProbe;
    mutable std::wstring probeError;
    DialogCapture captureMergeLinkReview;
    MergeMetadataOptions metadataOptions;
    MergeCoverOptions coverOptions;
    MergeStylesheetOptions stylesheetOptions;
    bool deduplicateBinaries = false;
    bool advanced = false, rebuildingBooks = false;
    bool folderReplace = false;
    std::wstring pendingFolder, selectedProfile;
    std::vector<int> visualOrder;
    std::pair<std::wstring, bool> coverSource;
    std::pair<std::wstring, bool> stylesheetSource;
    std::map<std::pair<std::wstring, bool>, MetadataLinks> metadataLinks;
    std::map<std::pair<std::wstring, bool>, MergeDraft> drafts;
    std::vector<OutlineRef> outlineRefs;
    std::vector<HTREEITEM> outlineBooks;
    std::vector<bool> omittedSplitSections, pickedSplitSections;
    std::vector<SplitSelection> splitGroups;
    bool rebuildingOutline = false;
    HTREEITEM draggedOutline = nullptr;

    void CreateControl(LPCWSTR type, const std::wstring& title, DWORD style,
        int id, int x, int y, int width, int height, DWORD extended = 0)
    {
        RECT rect = {x, y, x + width, y + height};
        ::MapDialogRect(window, &rect);
        HWND control = ::CreateWindowExW(extended, type, title.c_str(), style | WS_CHILD | WS_VISIBLE,
            rect.left, rect.top, rect.right - rect.left, rect.bottom - rect.top, window,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), _Module.GetResourceInstance(), nullptr);
        if (!control) throw _com_error(HRESULT_FROM_WIN32(::GetLastError()));
        widgets.push_back({control});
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

    void SplitPatternControl(int id, int x, int y, int width, std::initializer_list<std::wstring> patterns)
    {
        CreateControl(L"COMBOBOX", L"", WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWN | CBS_AUTOHSCROLL,
            id, x, y, width, 85);
        for (const auto& pattern : patterns)
            ::SendDlgItemMessageW(window, id, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(pattern.c_str()));
        for (const auto& pattern : recentPatterns[id == Template ? 0 : 1])
            if (std::find(patterns.begin(), patterns.end(), pattern) == patterns.end())
                ::SendDlgItemMessageW(window, id, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(pattern.c_str()));
        ::SendDlgItemMessageW(window, id, CB_LIMITTEXT, kMaxPattern, 0);
        ::SendDlgItemMessageW(window, id, CB_SETCURSEL, 0, 0);
    }

    HWND ControlWindow(int id) const { return ::GetDlgItem(window, id); }

    std::wstring Text(int id) const
    {
        if (id == ProfileName) return selectedProfile;
        const HWND control = ControlWindow(id);
        const int length = ::GetWindowTextLengthW(control);
        std::wstring value(static_cast<size_t>(length) + 1, L'\0');
        const int copied = ::GetWindowTextW(control, value.data(), length + 1);
        value.resize(static_cast<size_t>(copied));
        return value;
    }

    std::wstring PatternText(int id) const
    {
        const auto item = ::SendDlgItemMessageW(window, id, CB_GETCURSEL, 0, 0);
        if (item == CB_ERR) return Text(id);
        const auto length = ::SendDlgItemMessageW(window, id, CB_GETLBTEXTLEN, item, 0);
        if (length == CB_ERR) return Text(id);
        std::wstring value(static_cast<size_t>(length) + 1, L'\0');
        const auto copied = ::SendDlgItemMessageW(window, id, CB_GETLBTEXT, item, reinterpret_cast<LPARAM>(value.data()));
        if (copied == CB_ERR) return Text(id);
        value.resize(static_cast<size_t>(copied));
        return value;
    }

    void Text(int id, const std::wstring& text) {
        if (id == ProfileName) {
            selectedProfile = text;
            CString caption;
            const auto format = Tr(L"profile_selected", L"Profile: %s");
            const auto displayed = text.empty() ? Tr(L"profile_standard_name", L"Standard") : text;
            caption.Format(format.c_str(), displayed.c_str());
            caption.Replace(L"&", L"&&");
            ::SetDlgItemTextW(window, id, caption);
        } else ::SetDlgItemTextW(window, id, text.c_str());
    }
    void SetSplitPattern(int id, const std::wstring& text)
    {
        ::SendDlgItemMessageW(window, id, CB_SETCURSEL, static_cast<WPARAM>(-1), 0);
        Text(id, text);
    }
    void Enable(int id, bool enabled) const { ::EnableWindow(ControlWindow(id), enabled); }
    void Notify(const std::wstring& message, UINT style = MB_OK | MB_ICONWARNING) const
    {
        if (sourceListProbe) {
            probeError = message;
            return;
        }
        ThemeManager::MessageBox(window, message.c_str(), Tr(L"caption", L"FB2 operations").c_str(), style);
    }

    void Initialize();
    void SetCaptionIcons();
    void CreateTooltips();
    void LayoutForDpi(WPARAM wParam, LPARAM lParam);
    void LayoutControls();
    void PopulateBooks(int selection);
    void SelectBook(int index);
    void BooksNotify(const NMHDR& notification);
    void BookMenu(POINT point);
    void SetBooksIncluded(bool included);
    POINT PrepareBookMenu(POINT point);
    void RevealPublishedResult();
    void ShowOperationDiagnostics();
    void RetryWithoutNoteNumbering();
    bool ViewDiagnosticText(const std::wstring& details, const std::wstring& caption, const std::wstring& question = {}) const;
    std::vector<std::wstring> ExistingResults() const;
    void UpdateOverview();
    void RepairIssues();
    void PopulateSections();
    void PopulateSplitOutline(OutlineRef preferred = {});
    void EditSplitOutline();
    void EditSplitGroups(OutlineRef selected);
    size_t GroupOf(size_t section) const;
    OutlineRef ChangeSplitGroup(UINT command, OutlineRef selected, size_t target, const std::wstring& name);
    SplitPickMode CurrentSplitMode() const;
    size_t CurrentSplitDepth() const;
    SplitCoverMode CurrentSplitCover() const;
    uint64_t SplitTargetBytes() const;
    bool IsSplitPicked(size_t section, SplitPickMode mode, size_t depth) const;
    bool SetSplitGroup(size_t section, size_t group);
    std::vector<SplitSelection> BuildSplitSelections() const;
    HTREEITEM InsertOutlineItem(HTREEITEM parent, std::wstring label, OutlineRef ref);
    void PopulateOutline(OutlineRef preferred);
    void SyncMergeDrafts();
    void SelectMetadata();
    OutlineRef SelectedOutline() const;
    OutlineRef OutlineAt(HTREEITEM target) const;
    void TrackOutlineDrag(POINT point, bool drop);
    void ScrollOutlineDrag();
    void EndOutlineDrag();
    void OutlineNotify(const NMHDR& notification);
    void EditOutline(int command);
    bool SetMergeGroup(OutlineRef ref, const std::wstring& input);
    bool CanMerge() const;
    bool HasPendingMergeLinks(size_t book, bool includedOnly = true) const;
    bool HasPendingMergeLinks() const;
    void StartMergeLinkReview(std::optional<std::pair<size_t, MergeLinkRepair>> repair = {});
    void ShowMergeLinkReview();
    bool CanEditMetadata() const;
    void EditResultMetadata();
    MergeMetadataOptions ResultMetadataOptions() const;
    MergeCoverOptions ResultCoverOptions() const;
    MergeStylesheetOptions ResultStylesheetOptions() const;
    size_t FindDraftSource(const std::pair<std::wstring, bool>& key) const;
    MergeLayout CurrentMergeLayout() const;
    MergePlan BuildMergePlan() const;
    std::wstring ChapterLayoutPreview() const;
    static std::pair<std::wstring, bool> DraftKey(const Source& source);
    std::pair<std::wstring, bool> DraftKey(size_t index) const { return DraftKey(sources[index]); }
    MergeDraft& Draft(size_t index) { return drafts.at(DraftKey(index)); }
    const MergeDraft& Draft(size_t index) const { return drafts.at(DraftKey(index)); }
    void UpdateDetails();
    void UpdatePreview();
    void UpdateButtons();
    void ResetAnalysis(int selection);
    void AddSources(bool fromCurrent);
    bool AddPaths(const std::vector<std::wstring>& paths, bool includeAllArchiveBooks = false, bool replace = false,
        const std::wstring& folder = {});
    void ChooseSourceFolder();
    bool ApplyFolder(const std::wstring& folder, bool replace);
    void ScanSourceFolder(const std::wstring& root, bool recursive);
    void AddDroppedFiles(HDROP drop);
    void MoveBook(int delta);
    void MoveBookTo(size_t from, size_t to);
    void SortSourceBooks();
    bool HaveSourceErrors() const;
    bool HaveSplitPartErrors() const;
    void ChooseDestination();
    void StartAnalysis();
    void CheckSplitParts();
    void CalculateSplitSize();
    void EditSplitLinks();
    void SelectSplitLinkPolicy(ProfileLinks policy);
    void OpenSplitGroupEditor();
    void ConfirmSplitLinkChange();
    std::wstring SplitDiagnostics() const;
    void AdjustPartLinks(SplitLinkAction action);
    void UseSplitGroups(std::vector<SplitSelection> parts);
    void ForgetLinkReview();
    void AcceptUnlinks();
    void StartExport();
    void ConfirmExport();
    void StartJob(Job type, std::function<void(const Cancel&)>&& task);
    void Poll();
    void CancelOrClose();
    void RememberSplitPattern(int id);
    void SaveSplitPatterns();
    void SaveReport();
    void OpenResult();
    void RefillProfiles(const std::wstring& currentName = {});
    void LoadNamedProfile();
    void ApplyProfile(const Profile& profile);
    void ApplyProfileSort();
    bool ApplyPendingProfileLinks();
    Profile CaptureProfile(const std::wstring& name) const;
    void SaveNamedProfile(const std::wstring& name, bool createOnly = false);
    void EditProfiles();
    void ChooseBatch(const std::wstring& profileName, BatchGrouping grouping);
    void StartBatchPlan(const Profile& profile, BatchGrouping grouping, const std::wstring& sourceFolder,
        const std::wstring& destination);
    void StartBatchRun();
    void ClearBatch();
    void EditSavedProfile(const std::wstring& selected, const std::wstring& name, bool copy);
    void ChangeProfiles(const std::wstring& selected, const std::function<void(std::vector<Profile>&)>& edit);
    void OnCommand(WPARAM wParam);
    std::vector<Output> Plan(std::wstring* issue = nullptr) const;

    int SelectedBook() const
    {
        return split ? static_cast<int>(::SendDlgItemMessageW(window, Books, LB_GETCURSEL, 0, 0)) :
            ListView_GetNextItem(ControlWindow(Books), -1, LVNI_SELECTED);
    }

    std::wstring SourceName(const Source& source) const
    {
        if (source.archiveEntry)
            return Leaf(source.path) + L" [" + std::wstring(source.archiveEntry->path.GetString()) + L"]";
        if (source.xml.empty()) return Leaf(source.path);
        const auto snapshot = Tr(L"current", L"Current book (snapshot)");
        return source.path.empty() ? snapshot : Leaf(source.path) + L" (" + snapshot + L")";
    }

    std::wstring MakeReport() const;
    std::wstring ReportSourcePath(const Source& source) const;

public:
    Dialog(bool splitMode, Source snapshot, const std::wstring& schemaPath, const std::wstring& settingsDir)
        : split(splitMode), current(std::move(snapshot)), schema(schemaPath), settings(settingsDir) {}

    ~Dialog()
    {
        cancelled = true;
        if (worker.joinable()) worker.join();
        if (font) ::DeleteObject(font);
        if (smallIcon) ::DestroyIcon(smallIcon);
        if (largeIcon) ::DestroyIcon(largeIcon);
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
            case WM_SIZE:
                if (wParam != SIZE_MINIMIZED) self->LayoutControls();
                return TRUE;
            case WM_GETMINMAXINFO:
                if (self->layoutDpi) {
                    auto& limits = *reinterpret_cast<MINMAXINFO*>(lParam);
                    limits.ptMinTrackSize.x = ::MulDiv(self->baseWindow.right - self->baseWindow.left, self->dpi, self->layoutDpi);
                    limits.ptMinTrackSize.y = ::MulDiv(self->baseWindow.bottom - self->baseWindow.top, self->dpi, self->layoutDpi);
                }
                return TRUE;
            case WM_NOTIFY:
                if (lParam) {
                    const auto& notification = *reinterpret_cast<const NMHDR*>(lParam);
                    if (notification.idFrom == Books && !self->split) self->BooksNotify(notification);
                    else if (notification.idFrom == AdvancedTabs && notification.code == TCN_SELCHANGE) {
                        if (!self->split && self->ready && TabCtrl_GetCurSel(notification.hwndFrom) == 0)
                            self->PopulateSections();
                        self->LayoutControls();
                    }
                    else self->OutlineNotify(notification);
                }
                break;
            case WM_CONTEXTMENU:
                if (!self->split && reinterpret_cast<HWND>(wParam) == self->ControlWindow(Books)) {
                    const auto point = MAKEPOINTS(lParam);
                    self->BookMenu({point.x, point.y});
                    return TRUE;
                }
                break;
            case WM_MOUSEMOVE:
            case WM_LBUTTONUP:
                if (self->draggedOutline) {
                    const auto point = MAKEPOINTS(lParam);
                    self->TrackOutlineDrag({point.x, point.y}, message == WM_LBUTTONUP);
                    return TRUE;
                }
                break;
            case WM_CANCELMODE:
            case WM_CAPTURECHANGED:
                self->EndOutlineDrag();
                break;
            case WM_TIMER:
                if (wParam == kPoll) { self->Poll(); return TRUE; }
                if (wParam == kDragScroll) { self->ScrollOutlineDrag(); return TRUE; }
                break;
            case WM_CLOSE: self->CancelOrClose(); return TRUE;
            case WM_DROPFILES: self->AddDroppedFiles(reinterpret_cast<HDROP>(wParam)); return TRUE;
            case WM_DPICHANGED: self->LayoutForDpi(wParam, lParam); return TRUE;
            }
        }
        catch (const Error& error) { self->Notify(error.message); }
        catch (const _com_error& error) { self->Notify(ComError(error)); }
        catch (const std::exception& error) {
            self->Notify(Tr(L"failed", L"The operation could not be completed.") + L"\r\n" +
                static_cast<LPCWSTR>(CA2W(error.what(), CP_UTF8)));
        }
        catch (...) { self->Notify(Tr(L"failed", L"The operation could not be completed.")); }
        if (message == WM_INITDIALOG)
        {
            ::EndDialog(hwnd, IDCANCEL);
            return TRUE;
        }
        return FALSE;
    }

    std::wstring Show(HWND owner);
    static bool TestSourceList(HWND owner, const std::wstring& folder, const std::wstring& invalid, const DialogCapture& capture);
    static bool TestFolder(HWND owner, const std::wstring& root, const std::wstring& valid,
        const std::wstring& invalid, const std::wstring& brokenLink, const std::wstring& archive,
        const std::wstring& schemaPath, const DialogCapture& capture);
    static bool TestLayout(HWND owner, bool split, std::wstring& failure, const DialogCapture& capture, const std::wstring& splitXml);
    static bool TestMergeLinkReview(HWND owner, const std::wstring& broken, const std::wstring& valid,
        const std::wstring& schema, const DialogCapture& capture);
    static bool TestBatch(HWND owner, const std::wstring& folder, const std::wstring& schemaPath,
        const std::wstring& firstXml, const std::wstring& secondXml);
    static bool TestSplitSelection(HWND owner, const std::wstring& sourceXml, const std::wstring& schemaPath,
        const std::wstring& testSettings);
    static bool TestSplitHistory(HWND owner, const std::wstring& testSettings);
};

void Dialog::Initialize()
{
    initializing = true;
    const std::wstring caption = split ? Tr(L"split_window", L"Split FB2") : Tr(L"merge_window", L"Merge FB2");
    ::SetWindowTextW(window, caption.c_str());
    dpi = UiMetrics::DpiForWindow(window);
    SetCaptionIcons();
    ::GetClientRect(window, &baseClient);
    ::GetWindowRect(window, &baseWindow);
    font = UiMetrics::CreateDialogFontForDpi(dpi);
    if (split && !settings.empty()) {
        bool existing = false;
        if (!ReadSplitPatterns(Join(settings, L"Fb2OperationsSplitPatterns.json"), recentPatterns, existing))
            recentPatterns = {};
    }
    Label(L"sources", L"Source books", 8, 7, 325, BooksLabel);
    if (split) {
        CreateControl(L"LISTBOX", L"", WS_TABSTOP | WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT,
            Books, 8, 20, 332, 64, WS_EX_CLIENTEDGE);
    } else {
        CreateControl(WC_LISTVIEWW, L"", WS_TABSTOP | LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS | LVS_NOSORTHEADER,
            Books, 8, 20, 332, 64, WS_EX_CLIENTEDGE);
        const HWND list = ControlWindow(Books);
        ListView_SetExtendedListViewStyle(list, LVS_EX_CHECKBOXES | LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP);
        const std::wstring titles[] = {Tr(L"sort_title", L"Book title"), Tr(L"sort_author", L"Author"),
            Tr(L"book_size", L"Size"), Tr(L"source_check", L"Source check")};
        for (int i = 0; i < static_cast<int>(_countof(titles)); ++i) {
            LVCOLUMNW column{};
            column.mask = LVCF_TEXT;
            column.pszText = const_cast<LPWSTR>(titles[i].c_str());
            ListView_InsertColumn(list, i, &column);
        }
        CreateControl(L"STATIC", L"", SS_NOPREFIX, SelectionSummary, 8, 7, 325, 13);
    }
    Button(L"add", L"Browse FB2…", AddFiles, 345, 20, split ? 105 : 54);
    if (!split) Button(L"choose_source_folder", L"Choose a folder…", AddFolder, 401, 20, 49);
    Button(L"add_current", L"Use current book", AddCurrent, 345, 37, 105);
    if (!split)
    {
        Button(L"remove", L"Remove", Remove, 345, 54, 52);
        Button(L"clear_sources", L"Clear list", ClearBooks, 399, 54, 51);
        CreateControl(L"BUTTON", Tr(L"include_subfolders", L"Include subfolders"), WS_TABSTOP | BS_AUTOCHECKBOX,
            Recursive, 345, 71, 105, 13);
        Button(L"up", L"Up", Up, 8, 88, 58);
        Button(L"down", L"Down", Down, 69, 88, 65);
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
        Label(L"pattern", L"File name pattern ({n}, {title})", 8, 89, 162, FilePatternLabel);
        SplitPatternControl(Template, 173, 86, 277, {kDefaultPattern, L"{number:02}_{title}.fb2", L"{author}_{title}.fb2",
            L"{series}_{series-number}_{title}.fb2", L"{number:02}_{title}.fb2.zip"});
    }
    CreateControl(L"EDIT", L"", ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | WS_VSCROLL | WS_TABSTOP,
        Details, 8, 106, split ? 442 : 321, 40, WS_EX_CLIENTEDGE);
    if (!split) {
        Button(L"merge_link_check", L"Check links…", MergeLinks, 334, 106, 116);
        CreateControl(L"BUTTON", Tr(L"deduplicate_binary", L"Merge identical attachments"),
            WS_TABSTOP | BS_AUTOCHECKBOX | BS_MULTILINE, DeduplicateBooks, 8, 177, 220, 23);
        CreateControl(L"BUTTON", Tr(L"renumber_notes", L"Renumber notes throughout the book"),
            WS_TABSTOP | BS_AUTOCHECKBOX | BS_MULTILINE, RenumberNotes, 334, 123, 116, 23);
    }
    Label(split ? L"parts" : L"merge_outline", split ? L"Sections to export" : L"Merge structure",
        8, 152, 218, OutlineLabel);
    Label(split ? L"future_files" : L"preview", split ? L"Future files" : L"Output preview / report", 230, 152, 220, PreviewLabel);
    CreateControl(WC_TREEVIEWW, L"", WS_TABSTOP | TVS_HASBUTTONS | TVS_HASLINES | TVS_LINESATROOT | TVS_SHOWSELALWAYS,
        Sections, 8, 165, 215, 57, WS_EX_CLIENTEDGE);
    CreateControl(L"EDIT", L"", ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | WS_VSCROLL | WS_TABSTOP,
        Preview, 230, 165, 220, 57, WS_EX_CLIENTEDGE);
    if (split)
    {
        constexpr DWORD choice = WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST;
        Label(L"split_method", L"Split method", 8, 225, 100, SplitModeLabel);
        CreateControl(L"COMBOBOX", L"", choice, SplitModeField, 8, 225, 105, 88);
        for (const auto& label : {Tr(L"split_top", L"Top-level sections"), Tr(L"split_depth", L"By depth"),
            Tr(L"split_manual", L"Selected sections"), Tr(L"split_groups", L"Groups"),
            Tr(L"split_by_size", L"By target size")})
            ::SendDlgItemMessageW(window, SplitModeField, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str()));
        ::SendDlgItemMessageW(window, SplitModeField, CB_SETCURSEL, 0, 0);
        CreateControl(L"COMBOBOX", L"", choice, SplitDepthField, 116, 225, 40, 90);
        Button(L"split_pick", L"Toggle", ToggleOutline, 159, 225, 64);
        Label(L"split_size_mib", L"Size (MiB)", 116, 228, 66, SplitSizeLabel);
        CreateControl(L"EDIT", L"10", WS_TABSTOP | ES_AUTOHSCROLL | ES_NUMBER, SplitSizeField, 184, 225, 39, 14, WS_EX_CLIENTEDGE);
        ::SendDlgItemMessageW(window, SplitSizeField, EM_LIMITTEXT, 6, 0);
        ::ShowWindow(ControlWindow(SplitSizeLabel), SW_HIDE);
        ::ShowWindow(ControlWindow(SplitSizeField), SW_HIDE);
        CreateControl(L"COMBOBOX", L"", choice, SplitContextField, 230, 225, 220, 93);
        for (const auto& label : {Tr(L"split_parents", L"Keep parent context"), Tr(L"split_shells", L"Minimal parent sections"),
            Tr(L"split_parent_names", L"Parent titles in part name"), Tr(L"split_standalone", L"Standalone section")})
            ::SendDlgItemMessageW(window, SplitContextField, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str()));
        ::SendDlgItemMessageW(window, SplitContextField, CB_SETCURSEL, 0, 0);
    }
    else
    {
        Button(L"toggle_outline", L"Include / exclude", ToggleOutline, 8, 225, 76);
        Button(L"up", L"Up", OutlineUp, 86, 225, 40);
        Button(L"down", L"Down", OutlineDown, 128, 225, 41);
        Button(L"rename_wrapper", L"Rename…", RenameWrapper, 171, 225, 52);
        CreateControl(L"COMBOBOX", L"", WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST,
            MergeLayoutField, 230, 225, 220, 74);
        for (const auto& label : {Tr(L"layout_wrappers", L"One section per book"), Tr(L"layout_direct", L"Direct sections"),
            Tr(L"layout_custom", L"Custom groups")})
            ::SendDlgItemMessageW(window, MergeLayoutField, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str()));
        ::SendDlgItemMessageW(window, MergeLayoutField, CB_SETCURSEL, 0, 0);
    }
    if (split)
    {
        Label(L"split_link_heading", L"Links between parts", 8, 244, 220, LinkHeading);
        CreateControl(L"STATIC", L"", SS_NOPREFIX, LinkStatus, 8, 255, 442, 12);
        const auto policy = [&](int id, DWORD style, ProfileLinks value, const std::wstring& hint) {
            CreateControl(L"BUTTON", SplitLinkPolicyName(value) + L"\n" + hint,
                WS_TABSTOP | BS_AUTORADIOBUTTON | BS_MULTILINE | style, id, 8, 270, 210, 23);
        };
        policy(LinkStrict, WS_GROUP, ProfileLinks::Strict,
            Tr(L"split_link_strict_help", L"Block export until links are fixed."));
        policy(LinkCombine, 0, ProfileLinks::Combine,
            Tr(L"split_link_combine_help", L"Keep linked sections in one book."));
        policy(LinkExclude, 0, ProfileLinks::Exclude,
            Tr(L"split_link_exclude_help", L"Omit the affected parts after confirmation."));
        policy(LinkUnlink, 0, ProfileLinks::ReviewRemovals,
            Tr(L"split_link_unwrap_help", L"Disable ordinary links after confirmation."));
        Button(L"split_check_links", L"Check links", SplitLinks, 8, 300, 127);
        ::SetWindowLongPtrW(ControlWindow(SplitLinks), GWL_STYLE,
            ::GetWindowLongPtrW(ControlWindow(SplitLinks), GWL_STYLE) | WS_GROUP);
        Button(L"split_group_manually", L"Arrange sections manually…", LinkGroups, 8, 319, 175);
        Button(L"split_link_review_changes", L"Review and confirm…", LinkConfirm, 8, 338, 150);
        Button(L"split_check_parts", L"Check parts", CheckParts, 359, 241, 91);
    }
    else
    {
        Label(L"collection_title", L"Collection title", 8, 244, 155, ResultTitleLabel);
        CreateControl(L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL, ResultTitle, 167, 242, 180, 14, WS_EX_CLIENTEDGE);
        ::SendDlgItemMessageW(window, ResultTitle, EM_LIMITTEXT, 512, 0);
        Button(L"metadata_button", L"Metadata…", EditMetadata, 351, 241, 99);
    }
    Label(split ? L"directory" : L"output_file", split ? L"Destination folder" : L"Output file", 8, 260, 107, DestinationLabel);
    CreateControl(L"EDIT", L"", WS_TABSTOP | ES_AUTOHSCROLL, Destination, 118, 257, 249, 14, WS_EX_CLIENTEDGE);
    ::SendDlgItemMessageW(window, Destination, EM_LIMITTEXT, MAX_PATH - 1, 0);
    Button(L"browse", L"Browse…", Browse, 373, 257, 77);
    Button(L"profile", L"Profile", ProfileName, 118, 277, 170);
    Button(L"advanced_settings", L"Advanced settings…", Advanced, 8, 277, 190);
    CreateControl(WC_TABCONTROLW, L"", WS_TABSTOP | TCS_BUTTONS | TCS_SINGLELINE,
        AdvancedTabs, 8, 277, 442, 20);
    const std::pair<LPCWSTR, LPCWSTR> pages[] = {{L"structure_tab", L"Structure"},
        {L"metadata_tab", L"Metadata and appearance"}, {L"processing_tab", L"Processing and automation"}};
    for (const auto& page : pages) {
        auto label = Tr(page.first, page.second);
        TCITEMW item{};
        item.mask = TCIF_TEXT;
        item.pszText = label.data();
        TabCtrl_InsertItem(ControlWindow(AdvancedTabs), TabCtrl_GetItemCount(ControlWindow(AdvancedTabs)), &item);
    }
    ::SetPropW(ControlWindow(AdvancedTabs), L"FBE.PluginOptionsTabs", reinterpret_cast<HANDLE>(1));
    TabCtrl_SetCurSel(ControlWindow(AdvancedTabs), 0);
    Button(L"review_issues", L"Review and fix…", FixIssues, 8, 300, 180);
    Button(L"save_report", L"Save report…", SaveResultReport, 8, 300, 180);
    Button(L"open_book", L"Open book", OpenResultBook, 8, 300, 180);
    Button(L"show_result_folder", L"Show in folder", RevealResult, 8, 300, 180);
    Button(L"details_action", L"Details…", ShowDiagnostics, 8, 300, 140);
    if (!split) {
        Button(L"retry_without_note_numbering", L"Retry without renumbering notes", RetryNotes, 8, 320, 210);
        CreateControl(L"BUTTON", Tr(L"select_all_books", L"Select all"), WS_TABSTOP | BS_FLAT,
            ToggleBooks, 320, 240, 130, 16);
    }
    if (split)
    {
        Label(L"split_title_pattern", L"Book title pattern", 8, 300, 103, BookPatternLabel);
        SplitPatternControl(SplitTitlePattern, 112, 297, 190,
            {L"{section-title}", Tr(L"split_title_part_pattern", L"{book-title}. Part {part}"), L"{book-title} — {section-title}"});
        CreateControl(L"COMBOBOX", L"", WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST,
            SplitCoverField, 306, 297, 144, 66);
        for (const auto& label : {Tr(L"split_cover_all", L"Cover in every part"), Tr(L"split_cover_first", L"Cover in first part only")})
            ::SendDlgItemMessageW(window, SplitCoverField, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str()));
        ::SendDlgItemMessageW(window, SplitCoverField, CB_SETCURSEL, 0, 0);
    }
    const int footerOffset = split ? 20 : 0;
    CreateControl(L"STATIC", Tr(L"ready", L"Choose FB2 books to begin."),
        SS_LEFT | SS_NOPREFIX | SS_ENDELLIPSIS, Status, 8, 300 + footerOffset, 442, 19);
    CreateControl(PROGRESS_CLASSW, L"", 0, Progress, 8, 314 + footerOffset, 442, 7);
    Button(L"analyze", L"Analyze", AnalyzeButton, 8, 329 + footerOffset, 66);
    Button(split ? L"split_run" : L"merge_run", split ? L"Split book" : L"Merge books", RunButton, 79, 329 + footerOffset, 81);
    Button(L"close", L"Close", IDCANCEL, 365, 329 + footerOffset, 85);
    profilesValid = !settings.empty() && ReadProfiles(Join(settings, L"Fb2OperationsProfiles.json"), profiles, profileRevision);
    RefillProfiles();
    if (split && !current.xml.empty())
    {
        sources.push_back(current);
        PopulateBooks(0);
    }
    CreateTooltips();
    ThemeManager::ApplyToWindow(window);
    layoutDpi = dpi;
    ::SendMessageW(window, DM_SETDEFID, RunButton, 0);
    initializing = false;
    UpdateOverview();
    UpdateButtons();
    LayoutControls();
    if (split && !sources.empty())
        StartAnalysis();
    if (sourceListProbe)
    {
        sourceListProbe(*this);
        ::EndDialog(window, IDCANCEL);
    }
}

void Dialog::SetCaptionIcons()
{
    const auto resource = MAKEINTRESOURCEW(split ? IDI_FB2_SPLIT : IDI_FB2_MERGE);
    const auto load = [&](HICON& currentIcon, WPARAM kind, int pixels) {
        const int size = UiMetrics::ScaleForDpi(pixels, dpi);
        auto icon = static_cast<HICON>(::LoadImageW(_Module.GetResourceInstance(), resource, IMAGE_ICON, size, size, 0));
        if (!icon) return;
        ::SendMessageW(window, WM_SETICON, kind, reinterpret_cast<LPARAM>(icon));
        if (currentIcon) ::DestroyIcon(currentIcon);
        currentIcon = icon;
    };
    load(smallIcon, ICON_SMALL, 16);
    load(largeIcon, ICON_BIG, 32);
}

void Dialog::CreateTooltips()
{
    tooltips = ::CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr, WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX,
        0, 0, 0, 0, window, nullptr, _Module.GetResourceInstance(), nullptr);
    if (!tooltips) return;
    ::SendMessageW(tooltips, TTM_SETMAXTIPWIDTH, 0, UiMetrics::ScaleForDpi(320, dpi));
    const auto add = [&](int id, LPCWSTR key, LPCWSTR fallback) {
        const auto control = ControlWindow(id);
        if (!control) return;
        auto& text = tooltipText.emplace(id, Tr(key, fallback)).first->second;
        TOOLINFOW info{};
        info.cbSize = sizeof(info);
        info.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
        info.hwnd = window;
        info.uId = reinterpret_cast<UINT_PTR>(control);
        info.lpszText = text.data();
        ::SendMessageW(tooltips, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&info));
    };
    add(AddCurrent, L"tip_current", L"Use the book open in the editor, including unsaved edits.");
    add(AddFiles, L"tip_add_files", L"Select FB2 books or FB2 ZIP archives.");
    add(AddFolder, L"tip_add_folder", L"Add the FB2 books found in a folder.");
    add(Books, L"tip_book_checklist", L"Use Space to include a book. Press Shift+F10 for list actions.");
    add(Advanced, L"tip_advanced", L"Show structure, metadata and processing options.");
    add(FixIssues, L"review_issues", L"Review and fix…");
    add(Recursive, L"tip_recursive", L"Include books from subfolders when adding a folder.");
    add(Details, L"tip_details", L"Scroll or select text to read the full details for the selected book.");
    add(Sections, L"tip_sections", L"Select a section to work with it in the outline.");
    add(Preview, split ? L"tip_split_future_files" : L"tip_preview", split ?
        L"Shows planned file names, titles, and sections." : L"Shows planned output files, warnings and results.");
    add(AnalyzeButton, L"tip_analyze", L"Check the source books and preview the result without writing files.");
    add(LoadProfile, L"tip_profile_apply", L"Replace the current options with the selected profile’s saved values.");
    add(SaveProfile, L"tip_profile_save", L"Save the current options under the specified name.");
    add(ProfileName, L"tip_profile_manage", L"Manage named profiles and start batch operations.");
    add(DeduplicateBooks, L"tip_deduplicate", L"Store byte-identical attachments with the same media type once and update their references.");
    add(Destination, L"tip_destination", L"Choose a location for the new files. Source books are protected.");
    add(RunButton, L"tip_create", L"Validate and create the result shown in the preview.");
    add(SaveResultReport, L"tip_save_report", L"Save the complete report, including warnings and errors.");
    if (split) {
        add(SplitModeField, L"tip_split_mode", L"Choose how to group sections into separate files.");
        add(SplitContextField, L"tip_split_context", L"Choose how much parent structure to keep with each part.");
        add(SplitDepthField, L"tip_split_depth", L"Choose the level of nested sections to export.");
        add(SplitSizeField, L"tip_split_size", L"Set an approximate size per file. Linked sections may need to stay together.");
        add(Template, L"tip_filename_pattern", L"Use {n} for the part number and {title} for the generated title.");
        add(SplitTitlePattern, L"tip_title_pattern", L"Use {section-title} for the section name and {book-title} for the source title.");
        add(SplitCoverField, L"tip_split_cover", L"Keep the original cover in every part or in the first part only.");
        add(SplitLinks, L"tip_link_handling", L"Review conflicts between parts and choose how to resolve them.");
        add(CheckParts, L"tip_check_parts", L"Check planned parts for invalid links and FB2 errors without writing files.");
    } else {
        add(UseMetadata, L"tip_use_metadata", L"Take the initial title, annotation, cover and publication data from the selected book.");
        add(EditMetadata, L"tip_edit_metadata", L"Edit metadata, cover and CSS for the merged result.");
        add(MergeLinks, L"tip_merge_links", L"Review damaged links and links to excluded sections. Repairs affect the result only.");
        add(MergeLayoutField, L"tip_merge_layout", L"Wrap each book in its own section, place chapters directly in the body, or arrange them in custom groups.");
        add(RenumberNotes, L"tip_renumber_notes", L"Change the displayed note numbers in the merged book. Source books are unchanged.");

    }
}

void Dialog::LayoutForDpi(WPARAM wParam, LPARAM lParam)
{
    const UINT nextDpi = HIWORD(wParam);
    if (!nextDpi || !dpi || !lParam) return;
    const auto* rect = reinterpret_cast<const RECT*>(lParam);
    dpi = nextDpi;
    SetCaptionIcons();
    if (tooltips) ::SendMessageW(tooltips, TTM_SETMAXTIPWIDTH, 0, UiMetrics::ScaleForDpi(320, dpi));
    HFONT newFont = UiMetrics::CreateDialogFontForDpi(nextDpi);
    if (newFont)
    {
        for (const auto& control : widgets)
            ::SendMessageW(control.handle, WM_SETFONT, reinterpret_cast<WPARAM>(newFont), FALSE);
        if (font) ::DeleteObject(font);
        font = newFont;
    }
    ::SetWindowPos(window, nullptr, rect->left, rect->top, rect->right - rect->left, rect->bottom - rect->top,
        SWP_NOZORDER | SWP_NOACTIVATE);
    LayoutControls();
}

void Dialog::LayoutControls()
{
    if (!layoutDpi) return;
    RECT client{};
    ::GetClientRect(window, &client);
    const int baseHeight = ::MulDiv(baseClient.bottom, dpi, layoutDpi);
    const int extra = ::MulDiv((std::max)(0, static_cast<int>(client.bottom) - baseHeight), kDialogHeight, baseHeight);
    const auto x = [&](int units) { return ::MulDiv(units, client.right, kDialogWidth); };
    const auto y = [&](int units) { return ::MulDiv(units, baseHeight, kDialogHeight); };
    struct Placement { int id, x, y, width, height; };
    std::vector<Placement> layout;
    const auto place = [&](int id, int left, int top, int width, int height = 18) {
        layout.push_back({id, left, top, width, height});
    };

    const bool running = job != Job::None;
    const auto mode = CurrentSplitMode();
    const int mainExtra = advanced ? extra / 2 : extra;
    const int panelExtra = extra - mainExtra;
    const int statusY = (advanced ? 159 : 331) + mainExtra;
    const int toggleY = (advanced ? 201 : 376) + mainExtra;
    const int footerY = 376 + extra;
    const int panelY = 249 + mainExtra;
    const int page = TabCtrl_GetCurSel(ControlWindow(AdvancedTabs));
    const bool showReport = !report.empty();
    const auto existingResults = !running ? ExistingResults() : std::vector<std::wstring>{};
    const bool showBooks = !existingResults.empty();
    Text(OpenResultBook, existingResults.size() > 1 ? Tr(L"open_book_choose", L"Open book…") : Tr(L"open_book", L"Open book"));
    const bool showDiagnostics = !operationError.empty() || showReport ||
        (!running && ((ready && HaveSourceErrors()) || (split && (!splitLinkError.empty() ||
            !adjustedLinks.excluded.empty() || !adjustedLinks.removals.empty() || !approvedRemovals.empty() ||
            (splitLinkInspection && splitLinkInspection->conflicts) || std::any_of(checkedParts.begin(), checkedParts.end(), [](const auto& part) {
                return !part.error.empty() || !part.warnings.empty();
            })))));
    const bool review = !running && !batchActive && (destinationNeedsReview ||
        (ready && (HaveSourceErrors() || (split ? HaveSplitPartErrors() : HasPendingMergeLinks()))));

    if (!split) {
        place(AddFiles, 8, 8, 120);
        place(AddFolder, 134, 8, 144);
        place(AddCurrent, 284, 8, 166);
        place(BooksLabel, 8, 34, 442, 11);
        const int summaryY = (advanced ? 94 : 263) + mainExtra;
        place(Books, 8, 48, 442, summaryY - 52);
        place(SelectionSummary, 8, summaryY, batchActive ? 442 : 303, 13);
        if (!batchActive) place(ToggleBooks, 338, summaryY - 2, 112, 16);
        place(ResultTitleLabel, 8, summaryY + 19, 135, 14);
        place(ResultTitle, 146, summaryY + 16, 304, 17);
    } else {
        place(BooksLabel, 8, 8, 442, 11);
        place(Books, 8, 22, 234, 21);
        place(AddFiles, 248, 22, 92);
        place(AddCurrent, 346, 22, 104);
        place(SplitModeLabel, 8, 52, 124, 13);
        place(SplitModeField, 136, 49, 166, 100);
        if (mode == SplitPickMode::Depth) place(SplitDepthField, 308, 49, 49, 90);
        if (mode == SplitPickMode::Manual || mode == SplitPickMode::Groups)
            place(ToggleOutline, 308, 49, 142);
        if (mode == SplitPickMode::BySize) {
            place(SplitSizeLabel, 308, 51, 65, 14);
            place(SplitSizeField, 378, 49, 72, 17);
        }
    }

    const int destinationY = (advanced ? 134 : 304) + mainExtra;
    if (split) {
        place(OutlineLabel, 8, 76, 214, 11);
        place(PreviewLabel, 230, 76, 220, 11);
        const int bottom = destinationY - (mode == SplitPickMode::BySize ? 25 : 7);
        place(Sections, 8, 90, 214, bottom - 90);
        place(Preview, 230, 90, 220, bottom - 90);
        if (mode == SplitPickMode::BySize) place(CheckParts, 268, bottom + 3, 182);
    }
    place(DestinationLabel, 8, destinationY + 3, 135, 14);
    place(Destination, 146, destinationY, 213, 17);
    place(Browse, 365, destinationY, 85);
    place(Status, 8, statusY, review ? 289 : 442, 19);
    if (review) place(FixIssues, 302, statusY, 148);
    if (running) place(Progress, 8, statusY + 19, 442, 5);
    place(Advanced, 8, toggleY, 200);
    if (!running) {
        if (showBooks) {
            place(OpenResultBook, 8, statusY + 20, 107);
            place(RevealResult, 120, statusY + 20, 107);
        }
        if (showReport) place(SaveResultReport, 232, statusY + 20, 118);
        if (showDiagnostics) place(ShowDiagnostics, 355, statusY + 20, 95);
        if (noteRetryAvailable && !showBooks) place(RetryNotes, 8, statusY + 20, 219);
    }
    if (advanced) {
        place(AdvancedTabs, 8, 225 + mainExtra, 442, 20);
        if (page == 0) {
            if (!split) {
                place(OutlineLabel, 8, panelY, 214, 11);
                place(PreviewLabel, 230, panelY, 220, 11);
                place(Sections, 8, panelY + 13, 214, 63 + panelExtra);
                place(Preview, 230, panelY + 13, 220, 63 + panelExtra);
                place(ToggleOutline, 8, panelY + 80 + panelExtra, 104);
                place(OutlineUp, 116, panelY + 80 + panelExtra, 40);
                place(OutlineDown, 159, panelY + 80 + panelExtra, 44);
                place(RenameWrapper, 207, panelY + 80 + panelExtra, 64);
                place(MergeLayoutField, 275, panelY + 80 + panelExtra, 175, 85);
            } else {
                place(SplitContextField, 8, panelY, 275, 93);
                place(Details, 8, panelY + 25, 442, 73);
            }
        } else if (page == 1) {
            if (!split) {
                place(EditMetadata, 8, panelY, 190);
                place(UseMetadata, 204, panelY, 246);
                place(Details, 8, panelY + 24, 442, 74);
            } else {
                place(FilePatternLabel, 8, panelY + 2, 181, 15);
                place(Template, 194, panelY, 256, 91);
                place(BookPatternLabel, 8, panelY + 26, 181, 15);
                place(SplitTitlePattern, 194, panelY + 24, 256, 91);
                place(SplitCoverField, 8, panelY + 51, 275, 84);
            }
        } else {
            place(ProfileName, 8, panelY, 274);
            place(AnalyzeButton, 288, panelY, 162);
            if (split) {
                place(LinkHeading, 8, panelY + 20, 150, 12);
                place(LinkStatus, 163, panelY + 20, 287, 12);
                place(LinkStrict, 8, panelY + 34, 215, 25);
                place(LinkCombine, 231, panelY + 34, 219, 25);
                place(LinkExclude, 8, panelY + 61, 215, 24);
                place(LinkUnlink, 231, panelY + 61, 219, 24);
                place(SplitLinks, 8, panelY + 88, 101);
                place(LinkGroups, 114, panelY + 88, 152);
                if (mode != SplitPickMode::BySize) place(CheckParts, 271, panelY + 88, 179);
                if (!running && (!adjustedLinks.excluded.empty() || !adjustedLinks.removals.empty()))
                    place(LinkConfirm, 271, panelY + 108, 179, 17);
            } else {
                place(MergeLinks, 8, panelY + 26, 215);
                place(Recursive, 229, panelY + 26, 221);
                place(RenumberNotes, 8, panelY + 50, 442, 23);
                place(DeduplicateBooks, 8, panelY + 76, 442, 23);
            }
        }
    }
    if (batchActive && !split) {
        layout.erase(std::remove_if(layout.begin(), layout.end(), [](const auto& item) { return item.id == Preview; }), layout.end());
        const auto bookPlacement = std::find_if(layout.begin(), layout.end(), [](const auto& row) { return row.id == Books; });
        bookPlacement->id = Preview;
    }
    place(RunButton, 268, footerY, 115);
    place(IDCANCEL, 387, footerY, 63);

    for (const auto& widget : widgets) {
        const int id = ::GetDlgCtrlID(widget.handle);
        if (std::none_of(layout.begin(), layout.end(), [id](const auto& item) { return item.id == id; }))
            ::ShowWindow(widget.handle, SW_HIDE);
    }
    visualOrder.clear();
    HWND above = HWND_TOP;
    for (const auto& item : layout) {
        const HWND handle = ControlWindow(item.id);
        visualOrder.push_back(item.id);
        ::SetWindowPos(handle, above, x(item.x), y(item.y), x(item.x + item.width) - x(item.x), y(item.y + item.height) - y(item.y),
            SWP_NOACTIVATE | SWP_NOREDRAW | SWP_SHOWWINDOW);
        above = handle;
    }
    if (!split) {
        const HWND list = ControlWindow(Books);
        RECT bounds{};
        ::GetClientRect(list, &bounds);
        const int usable = (std::max)(0, static_cast<int>(bounds.right) - UiMetrics::ScaleForDpi(18, dpi));
        const int percentages[] = {44, 21, 11, 24};
        for (int i = 0; i < static_cast<int>(_countof(percentages)); ++i)
            ListView_SetColumnWidth(list, i, ::MulDiv(usable, percentages[i], 100));
    }
    ::RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
}

void Dialog::SelectBook(int index)
{
    if (split) {
        ::SendDlgItemMessageW(window, Books, LB_SETCURSEL, static_cast<WPARAM>(index), 0);
        return;
    }
    const HWND list = ControlWindow(Books);
    const bool wasRebuilding = rebuildingBooks;
    rebuildingBooks = true;
    ListView_SetItemState(list, -1, 0, LVIS_SELECTED | LVIS_FOCUSED);
    if (index >= 0) {
        ListView_SetItemState(list, index, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
        ListView_EnsureVisible(list, index, FALSE);
    }
    rebuildingBooks = wasRebuilding;
}

void Dialog::PopulateBooks(int selection)
{
    const HWND list = ControlWindow(Books);
    rebuildingBooks = true;
    ::SendMessageW(list, WM_SETREDRAW, FALSE, 0);
    if (split) ::SendMessageW(list, LB_RESETCONTENT, 0, 0);
    else ListView_DeleteAllItems(list);
    for (size_t i = 0; i < sources.size(); ++i) {
        const auto label = SourceName(sources[i]);
        const BookInfo* book = i < books.size() ? &books[i] : nullptr;
        std::wstring title = book && !book->title.empty() ? book->title : label;
        std::wstring check;
        if (book) {
            if (!book->error.empty()) check = Tr(L"error", L"Error");
            else if (!book->warnings.empty()) check = Tr(L"source_warnings", L"Warnings");
            else check = Tr(L"source_checked", L"Checked");
        }
        if (split) {
            if (title != label) title += L"  [" + label + L"]";
            ::SendMessageW(list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(title.c_str()));
            continue;
        }
        if (i == metadata) title.insert(0, L"* ");
        const int row = static_cast<int>(i);
        LVITEMW item{};
        item.mask = LVIF_TEXT;
        item.iItem = row;
        item.pszText = title.data();
        ListView_InsertItem(list, &item);
        if (book) {
            auto author = book->author;
            wchar_t bytes[64]{};
            if (book->size || book->error.empty())
                ::StrFormatByteSizeW(static_cast<LONGLONG>(book->size), bytes, _countof(bytes));
            ListView_SetItemText(list, row, 1, author.data());
            ListView_SetItemText(list, row, 2, bytes);
            ListView_SetItemText(list, row, 3, check.data());
        }
        const auto& draft = drafts.try_emplace(DraftKey(i)).first->second;
        ListView_SetCheckState(list, row, draft.included);
    }
    SelectBook(sources.empty() ? -1 : (std::max)(0, selection));
    rebuildingBooks = false;
    ::SendMessageW(list, WM_SETREDRAW, TRUE, 0);
    ::InvalidateRect(list, nullptr, TRUE);
    UpdateDetails();
    UpdateOverview();
}

void Dialog::BooksNotify(const NMHDR& notification)
{
    if (rebuildingBooks || initializing || job != Job::None) return;
    if (notification.code != LVN_ITEMCHANGED) return;
    const auto& change = reinterpret_cast<const NMLISTVIEW&>(notification);
    if (change.iItem < 0 || static_cast<size_t>(change.iItem) >= sources.size()) return;
    const auto index = static_cast<size_t>(change.iItem);
    if ((change.uNewState ^ change.uOldState) & LVIS_STATEIMAGEMASK) {
        Draft(index).included = (change.uNewState & LVIS_STATEIMAGEMASK) == INDEXTOSTATEIMAGEMASK(2);
        if (ready) {
            const auto previousMetadata = metadata;
            SelectMetadata();
            if (metadata != previousMetadata) {
                for (const size_t row : {previousMetadata, metadata}) {
                    if (row >= books.size()) continue;
                    auto title = books[row].title.empty() ? SourceName(sources[row]) : books[row].title;
                    if (row == metadata) title.insert(0, L"* ");
                    ListView_SetItemText(notification.hwndFrom, static_cast<int>(row), 0, title.data());
                }
            }
            UpdateDetails();
            if (advanced && TabCtrl_GetCurSel(ControlWindow(AdvancedTabs)) == 0)
                PopulateOutline({index, NoSection});
        }
        UpdatePreview();
    } else if ((change.uNewState & LVIS_SELECTED) && !(change.uOldState & LVIS_SELECTED)) {
        UpdateDetails();
        UpdateButtons();
    }
}

void Dialog::BookMenu(POINT point)
{
    if (job != Job::None || batchActive || sources.empty()) return;
    point = PrepareBookMenu(point);
    CMenu menu(::CreatePopupMenu());
    CMenu sort(::CreatePopupMenu());
    if (!menu || !sort) throw _com_error(E_OUTOFMEMORY);
    enum : UINT { All = 1, None, ByFilename = 200 };
    const auto add = [&](UINT id, LPCWSTR suffix, LPCWSTR fallback, bool enabled = true) {
        ::AppendMenuW(menu, MF_STRING | (enabled ? MF_ENABLED : MF_GRAYED), id, Tr(suffix, fallback).c_str());
    };
    add(All, L"include_all_books", L"Include all books");
    add(None, L"exclude_all_books", L"Exclude all books");
    ::AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    add(Up, L"up", L"Up", ::IsWindowEnabled(ControlWindow(Up)) != FALSE);
    add(Down, L"down", L"Down", ::IsWindowEnabled(ControlWindow(Down)) != FALSE);
    add(Remove, L"remove", L"Remove", SelectedBook() >= 0);
    add(UseMetadata, L"metadata", L"Use this book’s metadata", ::IsWindowEnabled(ControlWindow(UseMetadata)) != FALSE);
    add(ClearBooks, L"clear_sources", L"Clear list");
    for (const auto& field : {Tr(L"sort_filename", L"File name"), Tr(L"sort_title", L"Book title"),
        Tr(L"sort_author", L"Author"), Tr(L"sort_series", L"Series title"), Tr(L"sort_series_number", L"Series number")}) {
        const auto index = static_cast<UINT>(::GetMenuItemCount(sort));
        ::AppendMenuW(sort, MF_STRING | (index && !ready ? MF_GRAYED : MF_ENABLED), ByFilename + index, field.c_str());
    }
    if (::AppendMenuW(menu, MF_POPUP | (sources.size() < 2 ? MF_GRAYED : MF_ENABLED),
        reinterpret_cast<UINT_PTR>(sort.m_hMenu), Tr(L"sort_sources", L"Sort").c_str())) sort.Detach();
    const UINT command = ThemeManager::TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY, point.x, point.y, window);
    if (command == All || command == None) SetBooksIncluded(command == All);
    else if (command >= ByFilename) {
        ::SendDlgItemMessageW(window, SortField, CB_SETCURSEL, command - ByFilename, 0);
        SortSourceBooks();
    } else if (command) OnCommand(command);
}

POINT Dialog::PrepareBookMenu(POINT point)
{
    const HWND list = ControlWindow(Books);
    if (point.x != -1 || point.y != -1) {
        LVHITTESTINFO hit{};
        hit.pt = point;
        ::ScreenToClient(list, &hit.pt);
        SelectBook(ListView_SubItemHitTest(list, &hit));
        UpdateDetails();
        UpdateButtons();
        return point;
    }
    RECT row{};
    const int selected = SelectedBook();
    if (selected >= 0 && ListView_GetItemRect(list, selected, &row, LVIR_BOUNDS)) {
        POINT anchor{row.left, row.bottom};
        ::ClientToScreen(list, &anchor);
        return anchor;
    }
    RECT bounds{};
    ::GetWindowRect(list, &bounds);
    return {bounds.left + 12, bounds.top + 26};
}

void Dialog::SetBooksIncluded(bool included)
{
    for (size_t i = 0; i < sources.size(); ++i) Draft(i).included = included;
    if (ready) SelectMetadata();
    PopulateBooks(SelectedBook());
    if (ready && advanced && TabCtrl_GetCurSel(ControlWindow(AdvancedTabs)) == 0) PopulateSections();
    UpdatePreview();
}

void Dialog::UpdateOverview()
{
    if (!split) {
        size_t selected = 0;
        uint64_t bytes = 0;
        for (size_t i = 0; i < sources.size(); ++i) {
            if (!drafts.try_emplace(DraftKey(i)).first->second.included) continue;
            ++selected;
            if (i < books.size()) bytes += books[i].size;
        }
        CString label;
        const auto format = Tr(L"books_selected_summary", L"Selected %u of %u books");
        label.Format(format.c_str(), static_cast<unsigned>(selected), static_cast<unsigned>(sources.size()));
        wchar_t size[64]{};
        if (ready && bytes && ::StrFormatByteSizeW(static_cast<LONGLONG>(bytes), size, _countof(size))) {
            label += L" · ";
            label += size;
        }
        Text(SelectionSummary, label.GetString());
        Text(ToggleBooks, selected == sources.size() && selected != 0 ?
            Tr(L"clear_all_checks", L"Clear all") : Tr(L"select_all_books", L"Select all"));
    }
    if (!ready || job != Job::None || batchActive || !report.empty() || !summary.error.empty() || cancelled) return;
    if (HaveSourceErrors()) {
        for (size_t i = 0; i < books.size(); ++i) {
            if (books[i].error.empty() || (!split && !Draft(i).included)) continue;
            Text(Status, Tr(L"result_needs_fix", L"Corrections required") + L" — " + SourceName(sources[i]));
            return;
        }
    }
    if (!split && HasPendingMergeLinks()) {
        Text(Status, Tr(L"result_needs_fix", L"Corrections required") + L" — " +
            Tr(L"broken_links_found", L"Unresolved links"));
        return;
    }
    size_t warnings = sourceScanWarnings.size(), checked = 0;
    for (size_t i = 0; i < books.size(); ++i) {
        if (!split && !Draft(i).included) continue;
        ++checked;
        warnings += books[i].warnings.size();
    }
    if (split && HaveSplitPartErrors()) {
        Text(Status, Tr(L"parts_need_review", L"Some parts need attention."));
        return;
    }
    if (!split && checked < 2) {
        Text(Status, Tr(L"engine_merge_selection", L"Select at least two books and the main metadata source."));
        return;
    }
    CString label;
    const auto format = warnings ? Tr(L"warnings_found", L"Warnings: %u") : Tr(L"books_checked", L"Books checked: %u. No errors.");
    label.Format(format.c_str(), static_cast<unsigned>(warnings ? warnings : checked));
    std::wstring status(label.GetString());
    if (!split && CanMerge()) status = Tr(L"ready_to_merge", L"Ready to merge") + L" · " + status;
    Text(Status, status);
}

void Dialog::RepairIssues()
{
    if (destinationNeedsReview) {
        ChooseDestination();
        return;
    }
    if (!split && HasPendingMergeLinks()) {
        StartMergeLinkReview();
        return;
    }
    if (split && !HaveSourceErrors()) {
        if (!advanced) OnCommand(Advanced);
        TabCtrl_SetCurSel(ControlWindow(AdvancedTabs), 2);
        LayoutControls();
        ::SetFocus(ControlWindow(SplitLinks));
        EditSplitLinks();
        return;
    }
    for (size_t index = 0; index < books.size(); ++index) {
        if (books[index].error.empty() || (!split && !Draft(index).included)) continue;
        SelectBook(static_cast<int>(index));
        ViewDiagnosticText(SourceName(sources[index]) + L"\r\n" + books[index].error, Tr(L"error", L"Error"));
        if (!split) {
            POINT point{-1, -1};
            BookMenu(point);
        } else AddSources(false);
        return;
    }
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
    sizedSplitParts.clear();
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
        ::SendDlgItemMessageW(window, SplitDepthField, CB_SETCURSEL, (std::min)(profileDepth, deepest) - 1, 0);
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

uint64_t Dialog::SplitTargetBytes() const
{
    const auto value = Text(SplitSizeField);
    if (value.size() > 6) return 0;
    uint64_t size = 0;
    for (const auto digit : value)
    {
        if (digit < L'0' || digit > L'9') return 0;
        size = size * 10 + static_cast<uint64_t>(digit - L'0');
    }
    return size * 1024 * 1024;
}

SplitCoverMode Dialog::CurrentSplitCover() const
{
    return ::SendDlgItemMessageW(window, SplitCoverField, CB_GETCURSEL, 0, 0) == 1 ?
        SplitCoverMode::FirstPart : SplitCoverMode::EveryPart;
}

bool Dialog::IsSplitPicked(size_t section, SplitPickMode mode, size_t depth) const
{
    if (mode == SplitPickMode::BySize) return books.front().outline[section].parent == NoSection;
    if (mode == SplitPickMode::Manual) return pickedSplitSections[section];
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

void Dialog::PopulateSplitOutline(OutlineRef preferred)
{
    checkedParts.clear();
    ForgetLinkReview();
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
    HTREEITEM selected = nullptr;
    std::vector<size_t> membership;
    if (groups)
    {
        membership.assign(book.outline.size(), NoSection);
        for (size_t group = 0; group < splitGroups.size(); ++group)
            for (const auto section : splitGroups[group].sections) membership[section] = group;

        const auto output = InsertOutlineItem(TVI_ROOT, Tr(L"split_groups", L"Groups"), {});
        for (size_t group = 0; group < splitGroups.size(); ++group)
        {
            const auto& part = splitGroups[group];
            const auto item = InsertOutlineItem(output, std::to_wstring(group + 1) + L". " + part.title,
                {0, NoSection, group});
            if (preferred.group == group && preferred.section == NoSection) selected = item;
            for (const auto section : part.sections)
            {
                const auto child = InsertOutlineItem(item, book.outline[section].title, {0, section, group});
                if (preferred.group == group && preferred.section == section) selected = child;
            }
        }
        TreeView_Expand(tree, output, TVE_EXPAND);
    }
    for (size_t index = 0; index < book.outline.size(); ++index)
    {
        const auto& section = book.outline[index];
        const size_t group = groups ? membership[index] : NoSection;
        const bool included = groups ? group != NoSection : IsSplitPicked(index, mode, depth);
        auto label = (mode == SplitPickMode::Manual ? (included ? L"☑ " : L"☐ ") : (included ? L"✓ " : L"– ")) + section.title;
        if (group != NoSection) label += L"  [" + splitGroups[group].title + L"]";
        const auto parent = section.parent == NoSection ? root : nodes[section.parent];
        nodes.push_back(InsertOutlineItem(parent, std::move(label), {0, index}));
    }
    if (!groups || preferred.group == NoSection) TreeView_Expand(tree, root, TVE_EXPAND);
    if (!selected && preferred.section < nodes.size()) selected = nodes[preferred.section];
    if (selected)
    {
        TreeView_SelectItem(tree, selected);
        TreeView_EnsureVisible(tree, selected);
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

size_t Dialog::GroupOf(size_t section) const
{
    for (size_t group = 0; group < splitGroups.size(); ++group)
        if (std::binary_search(splitGroups[group].sections.begin(), splitGroups[group].sections.end(), section)) return group;
    return NoSection;
}

bool Dialog::SetSplitGroup(size_t section, size_t group)
{
    const size_t previous = GroupOf(section);
    if (previous == group) return true;
    if (group != NoSection)
    {
        for (const auto& part : splitGroups)
            for (const auto other : part.sections)
                if (SplitSelectionsOverlap(books.front().outline, section, other)) return false;
        auto& members = splitGroups[group].sections;
        members.insert(std::lower_bound(members.begin(), members.end(), section), section);
    }
    if (previous != NoSection)
    {
        auto& members = splitGroups[previous].sections;
        members.erase(std::lower_bound(members.begin(), members.end(), section));
    }
    return true;
}

OutlineRef Dialog::ChangeSplitGroup(UINT command, OutlineRef selected, size_t target, const std::wstring& name)
{
    const auto group = selected.group;
    switch (command)
    {
    case AddGroup:
        splitGroups.push_back({{}, SplitContext::Parents, name});
        return {0, NoSection, splitGroups.size() - 1};
    case RenameGroup:
        splitGroups[group].title = name;
        return selected;
    case DeleteGroup:
        if (splitGroups[group].sections.empty()) splitGroups.erase(splitGroups.begin() + group);
        return {};
    case AssignGroup:
        if (!SetSplitGroup(selected.section, target))
        {
            Notify(Tr(L"engine_split_overlap", L"Select each section once and avoid selecting a section with one of its descendants."));
            return selected;
        }
        return {0, selected.section, target};
    case UnassignGroup:
        SetSplitGroup(selected.section, NoSection);
        return {0, selected.section};
    case GroupUp: case GroupDown:
    {
        const size_t next = command == GroupUp ? group - 1 : group + 1;
        std::swap(splitGroups[group], splitGroups[next]);
        return {0, NoSection, next};
    }
    case CombineGroups:
    {
        const auto& origin = splitGroups[target].sections;
        auto& destination = splitGroups[group].sections;
        std::vector<size_t> combined;
        combined.reserve(origin.size() + destination.size());
        std::merge(origin.begin(), origin.end(), destination.begin(), destination.end(), std::back_inserter(combined));
        destination.swap(combined);
        splitGroups.erase(splitGroups.begin() + target);
        return {0, NoSection, group - (target < group ? 1 : 0)};
    }
    case DivideGroup:
    {
        auto& members = splitGroups[group].sections;
        const auto boundary = std::lower_bound(members.begin(), members.end(), selected.section);
        SplitSelection remainder{{boundary, members.end()}, SplitContext::Parents, name};
        const auto index = static_cast<size_t>(boundary - members.begin());
        splitGroups.insert(splitGroups.begin() + group + 1, std::move(remainder));
        splitGroups[group].sections.resize(index);
        return {0, selected.section, group + 1};
    }
    default: return selected;
    }
}

void Dialog::EditSplitGroups(OutlineRef selected)
{
    if (!ready || HaveSourceErrors()) return;
    const bool section = selected.section != NoSection;
    const size_t group = section ? GroupOf(selected.section) : selected.group;
    const bool groupNode = !section && group != NoSection;
    CMenu menu(::CreatePopupMenu());
    if (!menu.m_hMenu) throw _com_error(HRESULT_FROM_WIN32(::GetLastError()));
    const auto item = [&](UINT id, LPCWSTR key, LPCWSTR english, bool enabled = true) {
        ::AppendMenuW(menu, MF_STRING | (enabled ? MF_ENABLED : MF_GRAYED), id, Tr(key, english).c_str());
    };
    const auto addGroupSubmenu = [&](LPCWSTR key, LPCWSTR english) {
        CMenu list(::CreatePopupMenu());
        if (!list.m_hMenu) throw _com_error(HRESULT_FROM_WIN32(::GetLastError()));
        for (size_t index = 0; index < splitGroups.size(); ++index)
        {
            if (index == group) continue;
            CString label((std::to_wstring(index + 1) + L". " + splitGroups[index].title).c_str());
            label.Replace(L"&", L"&&");
            ::AppendMenuW(list, MF_STRING, FirstGroupTarget + index, label);
        }
        if (::GetMenuItemCount(list) == 0)
            ::AppendMenuW(menu, MF_STRING | MF_GRAYED, 0, Tr(key, english).c_str());
        else if (::AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(list.m_hMenu), Tr(key, english).c_str()))
            list.Detach();
    };
    item(AddGroup, L"split_group_new", L"New group…");
    if (section)
    {
        addGroupSubmenu(L"split_group_assign", L"Move to group");
        item(UnassignGroup, L"split_group_unassign", L"Remove section from group", group != NoSection);
        if (selected.group != NoSection && splitGroups[group].sections.front() != selected.section)
            item(DivideGroup, L"split_group_divide", L"Split group here…");
    }
    if (groupNode)
    {
        item(RenameGroup, L"rename_wrapper", L"Rename…");
        item(DeleteGroup, L"remove", L"Remove", splitGroups[group].sections.empty());
        item(GroupUp, L"up", L"Move up", group > 0);
        item(GroupDown, L"down", L"Move down", group + 1 < splitGroups.size());
        addGroupSubmenu(L"split_group_combine", L"Combine with group");
    }
    RECT button{};
    ::GetWindowRect(ControlWindow(ToggleOutline), &button);
    const UINT choice = ThemeManager::TrackPopupMenu(menu,
        TPM_RETURNCMD | TPM_NONOTIFY | TPM_LEFTALIGN, button.left, button.bottom, window);
    if (!choice) return;
    const UINT command = choice < FirstGroupTarget ? choice : section ? AssignGroup : CombineGroups;
    CString name;
    if (command == AddGroup || command == RenameGroup || command == DivideGroup)
    {
        if (command == RenameGroup) name = splitGroups[group].title.c_str();
        const auto caption = Tr(L"split_groups", L"Groups");
        const auto prompt = Tr(L"split_group_name", L"Enter the group name.");
        if (AU::InputBoxOwned(name, caption.c_str(), prompt.c_str(), window) != IDYES) return;
        name.Trim();
        if (name.IsEmpty()) return;
    }
    const auto target = choice < FirstGroupTarget ? NoSection : choice - FirstGroupTarget;
    PopulateSplitOutline(ChangeSplitGroup(command, selected, target, name.GetString()));
    UpdatePreview();
}

void Dialog::EditSplitOutline()
{
    const auto ref = SelectedOutline();
    const auto mode = CurrentSplitMode();
    if (mode == SplitPickMode::BySize) return;
    if (mode == SplitPickMode::Groups)
    {
        EditSplitGroups(ref);
        return;
    }
    if (ref.section == NoSection) return;
    const auto section = ref.section;
    const auto& outline = books.front().outline;
    if (mode == SplitPickMode::Manual)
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
    PopulateSplitOutline(ref);
    UpdatePreview();
}

std::vector<SplitSelection> Dialog::BuildSplitSelections() const
{
    std::vector<SplitSelection> parts;
    if (!ready || HaveSourceErrors()) return parts;
    const auto mode = CurrentSplitMode();
    if (mode == SplitPickMode::BySize)
    {
        parts.reserve(sizedSplitParts.size());
        for (const auto& part : sizedSplitParts) parts.push_back(part.selection);
        return parts;
    }
    const size_t depth = mode == SplitPickMode::Top ? 1 : CurrentSplitDepth();
    const auto value = ::SendDlgItemMessageW(window, SplitContextField, CB_GETCURSEL, 0, 0);
    const auto context = value < 0 ? SplitContext::Parents : static_cast<SplitContext>(value);
    if (mode == SplitPickMode::Groups)
    {
        for (const auto& group : splitGroups)
            if (!group.sections.empty()) parts.push_back({group.sections, context, group.title});
        return parts;
    }
    for (size_t section = 0; section < books.front().outline.size(); ++section)
    {
        if (!IsSplitPicked(section, mode, depth)) continue;
        parts.push_back({{section}, context, {}});
    }
    return parts;
}

std::pair<std::wstring, bool> Dialog::DraftKey(const Source& source)
{
    auto key = source.path;
    if (source.archiveEntry) {
        key += L'\0';
        key += std::to_wstring(source.archiveEntry->occurrence);
    }
    return {std::move(key), !source.xml.empty()};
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
        draft.linkRepairs.clear();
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
    return OutlineAt(TreeView_GetSelection(ControlWindow(Sections)));
}

OutlineRef Dialog::OutlineAt(HTREEITEM target) const
{
    if (!ready || rebuildingOutline) return {};
    const HWND tree = ControlWindow(Sections);
    TVITEMW item{};
    item.mask = TVIF_PARAM;
    item.hItem = target;
    if (!item.hItem || !TreeView_GetItem(tree, &item) || item.lParam <= 0 ||
        static_cast<size_t>(item.lParam) > outlineRefs.size()) return {};
    return outlineRefs[static_cast<size_t>(item.lParam) - 1];
}

void Dialog::PopulateOutline(OutlineRef preferred)
{
    EndOutlineDrag();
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
            SelectBook(static_cast<int>(ref.book));
        UpdateDetails();
        UpdateButtons();
    }
    else if (notification.code == TVN_BEGINDRAGW && !split) {
        const auto& drag = reinterpret_cast<const NMTREEVIEWW&>(notification);
        if (OutlineAt(drag.itemNew.hItem).book != NoSection) {
            draggedOutline = drag.itemNew.hItem;
            ::SetCapture(window);
            ::SetTimer(window, kDragScroll, 100, nullptr);
        }
    }
    else if (notification.code == NM_CLICK && split && CurrentSplitMode() == SplitPickMode::Manual) {
        TVHITTESTINFO hit{};
        ::GetCursorPos(&hit.pt);
        ::ScreenToClient(notification.hwndFrom, &hit.pt);
        const HTREEITEM item = TreeView_HitTest(notification.hwndFrom, &hit);
        RECT text{};
        if (item && OutlineAt(item).section != NoSection && (hit.flags & TVHT_ONITEMLABEL) &&
            TreeView_GetItemRect(notification.hwndFrom, item, &text, TRUE) &&
            hit.pt.x < text.left + UiMetrics::ScaleForDpi(20, dpi)) {
            TreeView_SelectItem(notification.hwndFrom, item);
            ::PostMessageW(window, WM_COMMAND, ToggleOutline, 0);
        }
    }
    else if (notification.code == TVN_KEYDOWN) {
        const auto key = reinterpret_cast<const NMTVKEYDOWN&>(notification).wVKey;
        if (key == VK_SPACE) ::PostMessageW(window, WM_COMMAND, ToggleOutline, 0);
    }
}

void Dialog::EndOutlineDrag()
{
    if (!draggedOutline) return;
    draggedOutline = nullptr;
    ::KillTimer(window, kDragScroll);
    TreeView_SetInsertMark(ControlWindow(Sections), nullptr, FALSE);
    if (::GetCapture() == window) ::ReleaseCapture();
}

void Dialog::ScrollOutlineDrag()
{
    if (!draggedOutline) return;
    const HWND tree = ControlWindow(Sections);
    POINT point{};
    RECT bounds{};
    if (!::GetCursorPos(&point) || !::GetWindowRect(tree, &bounds) || !::PtInRect(&bounds, point)) return;
    const auto rowHeight = TreeView_GetItemHeight(tree);
    if (point.y < bounds.top + rowHeight) ::SendMessageW(tree, WM_VSCROLL, SB_LINEUP, 0);
    else if (point.y >= bounds.bottom - rowHeight) ::SendMessageW(tree, WM_VSCROLL, SB_LINEDOWN, 0);
    else return;
    ::ScreenToClient(window, &point);
    TrackOutlineDrag(point, false);
}

template <typename T>
void ReorderItem(std::vector<T>& items, size_t from, size_t to)
{
    if (from < to)
        std::rotate(items.begin() + from, items.begin() + from + 1, items.begin() + to + 1);
    else if (to < from)
        std::rotate(items.begin() + to, items.begin() + from, items.begin() + from + 1);
}

void Dialog::TrackOutlineDrag(POINT point, bool drop)
{
    const HWND tree = ControlWindow(Sections);
    ::MapWindowPoints(window, tree, &point, 1);
    TVHITTESTINFO hit{};
    hit.pt = point;
    const auto target = TreeView_HitTest(tree, &hit);
    const auto from = OutlineAt(draggedOutline);
    const auto to = OutlineAt(target);
    const bool sameLevel = from.book != NoSection && to.book != NoSection &&
        ((from.section == NoSection && to.section == NoSection) ||
            (from.book == to.book && from.section != NoSection && to.section != NoSection &&
                books[from.book].outline[from.section].parent == books[to.book].outline[to.section].parent));
    RECT item{};
    const bool valid = sameLevel && target != draggedOutline && TreeView_GetItemRect(tree, target, &item, FALSE);
    const bool after = valid && point.y >= item.top + (item.bottom - item.top) / 2;
    TreeView_SetInsertMark(tree, valid ? target : nullptr, after);
    if (!drop) return;
    EndOutlineDrag();
    if (!valid) return;
    const auto destinationIndex = [after](size_t current, size_t targetIndex) {
        return targetIndex + (after ? 1 : 0) - (current < targetIndex ? 1 : 0);
    };
    if (from.section == NoSection) {
        MoveBookTo(from.book, destinationIndex(from.book, to.book));
        return;
    }
    const auto parent = books[from.book].outline[from.section].parent;
    auto& siblings = Draft(from.book).siblings[parent == NoSection ? 0 : parent + 1];
    const auto dragged = std::find(siblings.begin(), siblings.end(), from.section);
    const auto next = std::find(siblings.begin(), siblings.end(), to.section);
    if (dragged == siblings.end() || next == siblings.end()) return;
    const auto index = static_cast<size_t>(dragged - siblings.begin());
    ReorderItem(siblings, index, destinationIndex(index, static_cast<size_t>(next - siblings.begin())));
    PopulateOutline(from);
    UpdatePreview();
}

void Dialog::EditOutline(int command)
{
    const auto ref = SelectedOutline();
    if (ref.book == NoSection) return;
    auto& draft = Draft(ref.book);
    if (command == ToggleOutline)
    {
        if (ref.section != NoSection) draft.linkRepairs.clear();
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
            caption = Tr(L"section_name_window", L"Section title");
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

bool Dialog::HasPendingMergeLinks(size_t index, bool includedOnly) const
{
    const auto& book = books[index];
    if (!book.error.empty()) return false;
    const auto& draft = Draft(index);
    if (includedOnly && !draft.included) return false;
    const auto retained = [&](size_t section) {
        for (; section != NoSection; section = book.outline[section].parent)
            if (!draft.selected[section]) return false;
        return true;
    };
    const auto pending = [&](size_t linkIndex) {
        return std::none_of(draft.linkRepairs.begin(), draft.linkRepairs.end(),
            [&](const MergeLinkRepair& repair) { return repair.index == linkIndex; });
    };
    for (const auto& issue : book.linkIssues)
        if (retained(issue.origin) && pending(issue.index)) return true;
    for (const auto& link : book.mergeSectionLinks)
        if (!retained(link.target) && retained(link.origin) && pending(link.index)) return true;
    return false;
}

bool Dialog::HasPendingMergeLinks() const
{
    for (size_t index = 0; index < books.size(); ++index)
        if (HasPendingMergeLinks(index)) return true;
    return false;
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
    }, [&](SourceMetadataMode mode) {
        return PreviewSourceMetadata(included, mode);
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
    if (options.mode == CoverMode::OtherBook)
    {
        options.source = FindDraftSource(coverSource);
        if (options.source == NoSection && coverSource == std::pair<std::wstring, bool>{} && ready)
            for (size_t index = 0; index < books.size(); ++index)
                if (index != metadata && Draft(index).included && books[index].hasCover) {
                    options.source = index;
                    break;
                }
    }
    return options;
}

MergeStylesheetOptions Dialog::ResultStylesheetOptions() const
{
    auto options = stylesheetOptions;
    if (options.policy == StylesheetPolicy::OtherBook)
    {
        options.source = FindDraftSource(stylesheetSource);
        if (options.source == NoSection && stylesheetSource == std::pair<std::wstring, bool>{} && ready)
            for (size_t index = 0; index < books.size(); ++index)
                if (index != metadata && Draft(index).included) {
                    options.source = index;
                    break;
                }
    }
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
        selected.linkRepairs = draft.linkRepairs;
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
    const bool available = job == Job::None;
    const bool idle = available && !batchActive;
    const bool full = idle;
    ::DragAcceptFiles(window, full);
    const int selected = SelectedBook();
    const bool haveSelection = selected >= 0;
    Enable(AddFiles, full);
    Enable(AddFolder, full);
    Enable(RenumberNotes, full);
    Enable(DeduplicateBooks, full);
    Enable(Recursive, idle);
    Enable(ClearBooks, full && !sources.empty());
    Enable(SortField, full && sources.size() > 1);
    Enable(SortBooks, full && sources.size() > 1 &&
        (ready || ::SendDlgItemMessageW(window, SortField, CB_GETCURSEL, 0, 0) == 0));
    Enable(AddCurrent, full && !current.xml.empty());
    Enable(Books, idle && !sources.empty());
    Enable(Remove, full && haveSelection);
    Enable(Up, full && selected > 0);
    Enable(Down, full && haveSelection && static_cast<size_t>(selected + 1) < sources.size());
    Enable(UseMetadata, full && haveSelection && static_cast<size_t>(selected) != metadata &&
        (!ready || (!split && Draft(static_cast<size_t>(selected)).included && books[static_cast<size_t>(selected)].error.empty())));
    Enable(Sections, full && ready);
    const auto outline = SelectedOutline();
    const bool haveOutline = full && outline.book != NoSection;
    const auto splitMode = CurrentSplitMode();
    if (split)
    {
        const bool bySize = splitMode == SplitPickMode::BySize;
        Enable(SplitSizeField, idle && ready && bySize);
        const size_t depth = splitMode == SplitPickMode::Top ? 1 : CurrentSplitDepth();
        const bool eligible = haveOutline && outline.section != NoSection &&
            (splitMode == SplitPickMode::Groups || splitMode == SplitPickMode::Manual ||
             books.front().outline[outline.section].depth == depth);
        Text(ToggleOutline, splitMode == SplitPickMode::Groups ? Tr(L"group_chapters", L"Group…") : Tr(L"split_pick", L"Toggle"));
        Enable(ToggleOutline, !bySize &&
            (eligible || (idle && ready && splitMode == SplitPickMode::Groups && !HaveSourceErrors())));
        Enable(SplitModeField, idle && ready);
        Enable(SplitDepthField, idle && ready && splitMode == SplitPickMode::Depth);
        Enable(SplitContextField, idle && ready && !bySize);
    }
    else Enable(ToggleOutline, haveOutline);
    Enable(OutlineUp, haveOutline && !split);
    Enable(OutlineDown, haveOutline && !split);
    Enable(MergeLayoutField, full && !split);
    const auto layout = CurrentMergeLayout();
    const bool custom = layout == MergeLayout::CustomGroups;
    if (!split) Text(RenameWrapper, custom ? Tr(L"group_chapters", L"Group…") : Tr(L"rename_wrapper", L"Rename…"));
    Enable(RenameWrapper, haveOutline && books[outline.book].error.empty() &&
        ((layout == MergeLayout::BookSections && outline.section == NoSection) ||
         (custom && (outline.section == NoSection || books[outline.book].outline[outline.section].parent == NoSection))));
    Enable(Template, idle);
    Enable(SplitTitlePattern, idle);
    Enable(SplitCoverField, idle);
    Enable(Destination, idle);
    Enable(ResultTitle, idle && !split);
    Enable(EditMetadata, full && CanEditMetadata());
    Enable(Browse, idle);
    Enable(ProfileName, available);
    Enable(AnalyzeButton, idle && !sources.empty());
    const bool mergeLinksPending = idle && !split && ready && HasPendingMergeLinks();
    const bool haveSplitParts = idle && split && !BuildSplitSelections().empty();
    const bool canCheckSplit = haveSplitParts && adjustedLinks.excluded.empty() && adjustedLinks.removals.empty();
    const bool canExport = idle && (split ? canCheckSplit && !HaveSplitPartErrors() :
        CanMerge() && !mergeLinksPending);
    const bool bySize = split && splitMode == SplitPickMode::BySize;
    if (split) Text(CheckParts, bySize ? Tr(L"split_calculate", L"Calculate parts") : Tr(L"split_check_parts", L"Check parts"));
    Enable(CheckParts, split && idle && (bySize ? ready && !HaveSourceErrors() && SplitTargetBytes() != 0 : canCheckSplit));
    Enable(SplitLinks, idle && haveSplitParts);
    Enable(MergeLinks, idle && mergeLinksPending);
    Text(RunButton, batchActive ? Tr(L"batch_run", L"Run batch") :
        split ? Tr(L"split_run", L"Split book") : Tr(L"merge_run", L"Merge books"));
    Enable(RunButton, available && (batchActive ? batchReady : canExport));
    Enable(Advanced, available);
    Enable(AdvancedTabs, available);
    Enable(FixIssues, idle);
    Enable(SaveResultReport, available);
    for (const int id : {OpenResultBook, RevealResult, ShowDiagnostics, RetryNotes}) Enable(id, available);
    if (!split) Enable(ToggleBooks, full && !sources.empty());
    if (split) {
        const int policies[] = {LinkStrict, LinkCombine, LinkExclude, LinkUnlink};
        for (const int id : policies) Enable(id, haveSplitParts);
        ::CheckRadioButton(window, LinkStrict, LinkUnlink, policies[static_cast<size_t>(profileLinks)]);
        Enable(LinkGroups, haveSplitParts);
        Enable(LinkConfirm, haveSplitParts);
        const std::wstring linkState = !idle ? Tr(L"analyzing", L"Analyzing") :
            !splitLinkError.empty() ? Tr(L"error", L"Error") :
            !splitLinkInspection ? Tr(L"split_links_unchecked", L"Links not checked") :
                Tr(L"split_link_conflicts", L"Link conflicts") + L" " + std::to_wstring(splitLinkInspection->conflicts) +
                L" · " + Tr(L"split_link_affected", L"Affected parts") + L" " +
                std::to_wstring(splitLinkInspection->affected.size());
        Text(LinkStatus, linkState);
    }
    Text(IDCANCEL, available ? Tr(L"close", L"Close") : Tr(L"cancel", L"Cancel"));
    Enable(IDCANCEL, available || !cancelled);
    LayoutControls();
}

std::vector<Output> Dialog::Plan(std::wstring* issue) const
{
    std::vector<Output> outputs;
    if (!ready || (split ? HaveSourceErrors() : !CanMerge() || HasPendingMergeLinks())) return outputs;
    const std::wstring destination = Text(Destination);
    if (!split)
    {
        if (!destination.empty()) outputs.push_back({destination, false, {}});
        return outputs;
    }
    std::wstring pattern = PatternText(Template);
    if (pattern.empty()) pattern = kDefaultPattern;
    const auto titlePattern = PatternText(SplitTitlePattern);
    const auto cover = CurrentSplitCover();
    const auto capacity = OutputNameCapacity(destination);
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
        const auto& book = books.front();
        const auto sectionTitle = SplitTitle(book, part);
        SplitNames values{book, sectionTitle, sectionTitle, number + 1, outputs.size() + 1};
        CString title(ExpandSplitTemplate(titlePattern, values).c_str());
        title.Trim();
        part.title = title.IsEmpty() ? sectionTitle : std::wstring(title.GetString());
        part.keepCover = cover == SplitCoverMode::EveryPart || outputs.empty();
        values.title = part.title;
        const auto name = UniqueFileName(ExpandName(pattern, values), names, capacity, Fb2Extension(pattern));
        if (name.empty())
        {
            if (issue) *issue = Tr(L"destination_path", L"The destination path is invalid or too long.");
            return {};
        }
        if (outputs.size() < approvedUnlinks.size()) part.unlink = approvedUnlinks[outputs.size()];
        Output output{Join(destination, name), false, std::move(part)};
        if (mode == SplitPickMode::BySize)
        {
            output.estimatedBytes = sizedSplitParts[number].estimatedBytes;
            output.exceedsTarget = sizedSplitParts[number].exceedsTarget;
        }
        outputs.push_back(std::move(output));
    }
    return outputs;
}

void Dialog::UpdatePreview()
{
    if (batchActive) {
        Text(Preview, batchPreview);
        UpdateButtons();
        return;
    }
    std::wstring preview;
    if (!split && ready) {
        std::vector<std::pair<std::wstring, bool>> selection;
        std::vector<const BookInfo*> included;
        for (size_t index = 0; index < books.size(); ++index) {
            if (!books[index].error.empty()) continue;
            auto key = DraftKey(index);
            if (!drafts.at(key).included) continue;
            selection.push_back(std::move(key));
            included.push_back(&books[index]);
        }
        const auto mode = metadataOptions.sourceBooks;
        if (!bibliographyPreview || bibliographyPreview->mode != mode || bibliographyPreview->sources != selection)
            bibliographyPreview = BibliographyPreview{std::move(selection), mode, PreviewSourceMetadata(included, mode)};
        const auto& bibliography = bibliographyPreview->summary;
        preview += SourceMetadataText(bibliography) + L"\r\n";
        for (const auto& warning : bibliography.warnings)
            preview += Tr(L"warning", L"Warning") + L" — " + warning + L"\r\n";
        preview += L"\r\n";
    }
    if (!split && ready && HasPendingMergeLinks())
        preview += Tr(L"merge_links_blocked",
            L"Fix the unresolved links or change the selection before creating the merged book. Open Check links to review them.") + L"\r\n\r\n";
    std::wstring pathIssue;
    const auto outputs = Plan(&pathIssue);
    const auto mode = CurrentSplitMode();
    if (split && mode == SplitPickMode::BySize)
        preview = outputs.empty() ? Tr(L"split_size_hint", L"Enter a target size and calculate the parts.") + L"\r\n" :
            Tr(L"planned_count", L"Planned files") + L" " + std::to_wstring(outputs.size()) + L"\r\n\r\n";
    if (!pathIssue.empty()) preview += pathIssue + L"\r\n";
    for (size_t index = 0; index < outputs.size(); ++index)
    {
        const auto& output = outputs[index];
        if (split) preview += (index ? L"\r\n" : L"") + std::to_wstring(index + 1) + L". ";
        preview += Leaf(output.path) + L"\r\n";
        if (split) {
            preview += L"    " + output.splitSelection.title + L"\r\n";
            for (const auto section : output.splitSelection.sections)
                preview += L"      • " + books.front().outline[section].title + L"\r\n";
        }
        if (output.estimatedBytes && (index >= checkedParts.size() || !checkedParts[index].bytes))
            preview += L"  " + Tr(L"split_size_estimate", L"Estimated size (UTF-8 bytes)") +
                L" " + std::to_wstring(output.estimatedBytes) + L"\r\n";
        if (output.exceedsTarget)
            preview += L"  " + Tr(L"split_size_exceeded", L"This part exceeds the target size. Its sections and dependencies must stay together.") + L"\r\n";
        if (index < checkedParts.size())
        {
            const auto& part = checkedParts[index];
            const auto state = !part.error.empty() ? Tr(L"error", L"Error") : !part.warnings.empty() ?
                Tr(L"source_warnings", L"Warnings") : Tr(L"source_checked", L"Checked");
            preview += L"    " + state + L"\r\n";
            if (part.bytes > 0) preview += L"    " + Tr(L"split_size_estimate", L"Estimated size (UTF-8 bytes)") +
                L" " + std::to_wstring(part.bytes) + L"\r\n";
        } else if (split) preview += L"    " + Tr(L"part_not_checked", L"Part not checked") + L"\r\n";
    }
    if (!split) preview += ChapterLayoutPreview();
    if (!split) for (const auto& warning : sourceScanWarnings) preview += warning + L"\r\n";
    Text(Preview, preview);
    UpdateOverview();
    UpdateButtons();
}

std::wstring Dialog::SplitDiagnostics() const
{
    std::wstring preview = splitLinkError;
    if (!preview.empty()) preview += L"\r\n\r\n";
    for (size_t index = 0; index < checkedParts.size(); ++index) {
        const auto& part = checkedParts[index];
        if (part.error.empty() && part.warnings.empty()) continue;
        preview += std::to_wstring(index + 1) + L".\r\n";
        if (!part.error.empty()) preview += Tr(L"error", L"Error") + L" — " + part.error + L"\r\n";
        for (const auto& warning : part.warnings) preview += Tr(L"warning", L"Warning") + L" — " + warning + L"\r\n";
        preview += L"\r\n";
    }
    if (splitLinkInspection)
        for (const auto& part : splitLinkInspection->affected) preview += part + L"\r\n";
    const auto& removals = adjustedLinks.removals.empty() ? approvedRemovals : adjustedLinks.removals;
    if (!adjustedLinks.excluded.empty()) {
        preview += L"\r\n" + Tr(L"split_link_exclude_help", L"Review which parts will be omitted before confirming.") + L"\r\n";
        for (const auto& part : adjustedLinks.excluded) preview += part + L"\r\n";
    }
    if (!removals.empty())
    {
        preview += L"\r\n" + (adjustedLinks.removals.empty() ?
            Tr(L"split_unlinks_approved", L"Approved link removals") :
            Tr(L"split_unlinks_preview", L"Proposed link removals")) + L"\r\n";
        for (const auto& removal : removals) preview += removal + L"\r\n";
    }
    return preview;
}

void Dialog::ResetAnalysis(int selection)
{
    ready = false;
    destinationNeedsReview = false;
    bibliographyPreview.reset();
    books.clear();
    revisions.clear();
    report.clear();
    published.clear();
    operationError.clear();
    noteRetryAvailable = false;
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
            SelectBook(static_cast<int>(i));
            UpdateDetails();
            return;
        }
        if (split) sources.clear();
        sources.push_back(current);
    }
    else
    {
        const std::wstring label = Tr(L"fb2_filter", L"FictionBook book");
        const COMDLG_FILTERSPEC filters[] = {{label.c_str(), L"*.fb2;*.fb2.zip"}};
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

bool Dialog::AddPaths(const std::vector<std::wstring>& paths, bool includeAllArchiveBooks, bool replace,
    const std::wstring& folder)
{
    std::map<std::wstring, std::set<size_t>, FileNameLess> known;
    if (!split && !replace)
        for (const auto& source : sources)
            if (source.xml.empty()) known[source.path].insert(source.archiveEntry ? source.archiveEntry->occurrence : NoSection);
    std::vector<Source> incoming;
    const auto add = [&](Source source) {
        if (known[source.path].insert(source.archiveEntry ? source.archiveEntry->occurrence : NoSection).second)
            incoming.push_back(std::move(source));
    };
    for (const auto& path : paths)
    {
        if (!IsFb2Path(path)) continue;
        const auto attributes = ::GetFileAttributesW(path.c_str());
        if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
        Source source{path, {}};
        if (IsFb2Zip(path)) {
            std::vector<Source> candidates;
            try { candidates = ListZipSources(path); }
            catch (const Error&) {} // Leave invalid archive in the source list for analysis.
            if (includeAllArchiveBooks && !candidates.empty()) {
                std::stable_sort(candidates.begin(), candidates.end(), [](const Source& left, const Source& right) {
                    return ::StrCmpLogicalW(left.archiveEntry->path.GetString(), right.archiveEntry->path.GetString()) < 0;
                });
                for (auto& candidate : candidates) add(std::move(candidate));
                continue;
            }
            if (candidates.size() == 1) source = std::move(candidates.front());
            else if (candidates.size() > 1) {
                std::vector<FbeArchive::Entry> entries;
                for (const auto& candidate : candidates) entries.push_back(*candidate.archiveEntry);
                CArchiveEntryPicker picker(entries);
                if (picker.DoModal(window) != IDOK || picker.SelectedIndex() < 0 ||
                    static_cast<size_t>(picker.SelectedIndex()) >= candidates.size()) continue;
                source = std::move(candidates[static_cast<size_t>(picker.SelectedIndex())]);
            }
        }
        add(std::move(source));
        if (split && !incoming.empty()) break;
    }
    if (incoming.empty()) return false;
    if (replace) {
        std::set<std::pair<std::wstring, bool>> retained;
        for (const auto& item : incoming) retained.insert(DraftKey(item));
        const auto retain = [&](auto& entries) {
            for (auto it = entries.begin(); it != entries.end();)
                if (retained.count(it->first)) ++it;
                else it = entries.erase(it);
        };
        retain(drafts);
        retain(metadataLinks);
        metadata = 0;
    }
    sources.reserve((split || replace ? 0 : sources.size()) + incoming.size());
    if (split || replace) sources.clear();
    const bool propose = !folder.empty() && sources.empty();
    for (auto& source : incoming) sources.push_back(std::move(source));
    ResetAnalysis(static_cast<int>(sources.size()) - 1);
    if (propose) {
        const auto path = std::filesystem::path(folder);
        const auto leaf = path.filename().native();
        const auto title = leaf.empty() ? Tr(L"merged_book", L"Merged book") : leaf;
        mergeFolder = path.has_parent_path() ? path.parent_path().native() : folder;
        if (Text(ResultTitle).empty() || replace) Text(ResultTitle, title);
        if (Text(Destination).empty() || replace)
            Text(Destination, Join(mergeFolder, WithFb2Extension(FileStem(Text(ResultTitle)), mergeZip)));
    }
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
    bool replace = false;
    if (!sources.empty()) {
        const auto add = Tr(L"folder_append", L"Add books");
        const auto clear = Tr(L"folder_replace", L"Replace the list");
        const auto caption = Tr(L"choose_source_folder", L"Choose a folder…");
        const auto content = Tr(L"folder_choice", L"How should the folder books be added?");
        const TASKDIALOG_BUTTON buttons[] = {{1001, add.c_str()}, {1002, clear.c_str()}};
        TASKDIALOGCONFIG dialog{};
        dialog.cbSize = sizeof(dialog);
        dialog.hwndParent = window;
        dialog.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION | TDF_POSITION_RELATIVE_TO_WINDOW;
        dialog.dwCommonButtons = TDCBF_CANCEL_BUTTON;
        dialog.pszWindowTitle = caption.c_str();
        dialog.pszMainInstruction = content.c_str();
        dialog.pButtons = buttons;
        dialog.cButtons = _countof(buttons);
        dialog.nDefaultButton = 1001;
        int choice = IDCANCEL;
        const HRESULT result = ThemeManager::TaskDialogIndirect(dialog, &choice, nullptr, nullptr);
        if (FAILED(result)) throw _com_error(result);
        if (choice != 1001 && choice != 1002) return;
        replace = choice == 1002;
    }
    pendingFolder = selected.paths.front();
    folderReplace = replace;
    ScanSourceFolder(pendingFolder, ::IsDlgButtonChecked(window, Recursive) == BST_CHECKED);
}

bool Dialog::ApplyFolder(const std::wstring& folder, bool replace)
{
    std::stable_sort(discovered.begin(), discovered.end(), [](const auto& left, const auto& right) {
        const int leaf = ::StrCmpLogicalW(Leaf(left).c_str(), Leaf(right).c_str());
        return leaf ? leaf < 0 : ::StrCmpLogicalW(left.c_str(), right.c_str()) < 0;
    });
    return AddPaths(discovered, true, replace, folder);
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

bool Dialog::HaveSplitPartErrors() const
{
    if (profileLinks == ProfileLinks::Strict && splitLinkInspection && splitLinkInspection->conflicts) return true;
    return std::any_of(checkedParts.begin(), checkedParts.end(), [](const auto& part) { return !part.error.empty(); });
}

void Dialog::SortSourceBooks()
{
    if (sources.size() < 2) return;
    const auto selection = ::SendDlgItemMessageW(window, SortField, CB_GETCURSEL, 0, 0);
    if (selection < 0 || (!ready && selection != 0)) return;
    const auto by = static_cast<BookSort>(selection);
    profileSort = by;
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
    MoveBookTo(static_cast<size_t>(from), static_cast<size_t>(to));
}

void Dialog::MoveBookTo(size_t from, size_t to)
{
    if (from == to) return;
    ReorderItem(sources, from, to);
    if (ready)
    {
        ReorderItem(books, from, to);
        ReorderItem(revisions, from, to);
    }
    if (metadata == from) metadata = to;
    else if (from < metadata && metadata <= to) --metadata;
    else if (to <= metadata && metadata < from) ++metadata;
    PopulateBooks(static_cast<int>(to));
    PopulateSections();
    UpdatePreview();
}

void Dialog::ChooseDestination()
{
    const std::wstring label = Tr(L"fb2_filter", L"FictionBook book");
    const std::wstring archive = Tr(L"zip_filter", L"FictionBook ZIP archive");
    const COMDLG_FILTERSPEC filters[] = {{label.c_str(), L"*.fb2"}, {archive.c_str(), L"*.fb2.zip"}};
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
        const bool zipped = IsFb2Zip(currentDestination) || (currentDestination.empty() && mergeZip);
        request.filterIndex = zipped ? 2 : 1;
        request.defaultExtension = zipped ? L"zip" : L"fb2";
        request.initialFileName = Leaf(currentDestination);
        if (request.initialFileName.empty() && ready && metadata < books.size())
            request.initialFileName = WithFb2Extension(FileStem(books[metadata].title), zipped);
    }
    const auto result = ModernFileDialog::Show(window, request);
    if (result.outcome == ModernFileDialog::Outcome::Failed) throw _com_error(result.error);
    if (result.outcome == ModernFileDialog::Outcome::Accepted) {
        auto path = result.paths.front();
        if (!split) {
            mergeZip = result.filterIndex == 2 || IsFb2Zip(path);
            if (result.filterIndex == 2 && !IsFb2Zip(path)) path = WithFb2Extension(std::move(path), true);
        }
        Text(Destination, path);
    }
}

void Dialog::StartJob(Job type, std::function<void(const Cancel&)>&& task)
{
    EndOutlineDrag();
    cancelled = false;
    done = false;
    step = 0;
    completedSteps = 0;
    summary = {};
    destinationNeedsReview = false;
    analyzed.clear();
    analyzedRevisions.clear();
    job = type;
    // The worker owns the callable. Avoid passing a type-erased callable by
    // value through the x86 calling convention before handing it to the thread.
    auto work = [this, task = std::move(task), failed = Tr(L"failed", L"The operation could not be completed.")] {
        const HRESULT initialized = ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        try
        {
            if (FAILED(initialized)) throw _com_error(initialized);
            task([this] { return cancelled.load(); });
        }
        catch (const Error& error) {
            summary.error = error.message;
            summary.unsupportedNote = error.unsupportedNote;
            summary.errorSource = error.source;
        }
        catch (const _com_error& error) {
            if (!cancelled || error.Error() != HRESULT_FROM_WIN32(ERROR_CANCELLED)) summary.error = ComError(error);
        }
        catch (const std::exception& error) {
            summary.error = failed + L"\r\n" + static_cast<LPCWSTR>(CA2W(error.what(), CP_UTF8));
        }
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
        static_cast<LPARAM>((std::max)(size_t{1}, progressNames.size()) * (type == Job::Export ? 2 : 1)));
    ::SendDlgItemMessageW(window, Progress, PBM_SETPOS, 0, 0);
    UpdateButtons();
    Poll();
}

void Dialog::StartAnalysis()
{
    if (sources.empty()) return;
    bibliographyPreview.reset();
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
                revision = source.revision;
                book = Analyze(sources[i], cancel);
            }
            catch (const Error& error)
            {
                book.error = error.message;
            }
            catch (const _com_error& error)
            {
                book.error = ComError(error);
            }
            if (!book.error.empty() && sources[i].xml.empty() && !sources[i].archiveEntry)
                book.size = (static_cast<uint64_t>(revision.file.nFileSizeHigh) << 32) | revision.file.nFileSizeLow;
            if (cancel()) return;
            analyzed.push_back(std::move(book));
            analyzedRevisions.push_back(revision);
        }
    });
}

void Dialog::StartMergeLinkReview(std::optional<std::pair<size_t, MergeLinkRepair>> repair)
{
    auto plan = BuildMergePlan();
    plan.books.erase(std::remove_if(plan.books.begin(), plan.books.end(),
        [&](const MergeBookSelection& book) { return !HasPendingMergeLinks(book.source); }), plan.books.end());
    if (plan.books.empty()) return;
    for (auto& book : plan.books)
        if (repair && book.source == repair->first) book.linkRepairs.push_back(repair->second);
    pendingMergeRepair = std::move(repair);
    mergeReview.clear();
    progressNames.clear();
    for (const auto& book : plan.books) progressNames.push_back(SourceName(sources[book.source]));
    phase = Phase::Analyze;
    StartJob(Job::ReviewMergeLinks, [this, plan = std::move(plan)](const Cancel& cancel) {
        for (size_t index = 0; index < plan.books.size(); ++index) {
            step = index;
            if (cancel()) return;
            const auto& book = plan.books[index];
            const auto& source = sources[book.source];
            try {
                const SourceGuard guard(source);
                if (!(guard.revision == revisions[book.source]))
                    throw Error{Tr(L"source_changed", L"The source changed after analysis. Analyze it again.")};
                for (auto& issue : CheckMergeLinks(source, book, cancel))
                    mergeReview.push_back({book.source, std::move(issue)});
            } catch (const Error& error) {
                throw Error{SourceName(source) + L"\r\n" + error.message};
            }
        }
    });
}

void Dialog::ShowMergeLinkReview()
{
    std::vector<std::wstring> labels;
    for (const auto& source : sources) labels.push_back(SourceName(source));
    MergeLinkReviewDialog review(mergeReview, labels, captureMergeLinkReview);
    if (!review.Show(window)) return;
    const auto& item = mergeReview[review.choice];
    const auto& issue = item.issue;
    MergeLinkRepair repair{issue.index, issue.originalXml, {}};
    if (review.unwrap) {
        const auto prompt = Tr(L"merge_link_unwrap_confirm",
            L"Make this link inactive in the result? Its text and formatting will be kept.") + L"\r\n\r\n" +
            labels[item.book] + L" — #" + issue.target + L"\r\n" + issue.section + L"\r\n" + issue.excerpt;
        if (ThemeManager::MessageBox(window, prompt.c_str(), Tr(L"merge_link_check", L"Check links").c_str(),
            MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES) return;
    } else {
        CString value;
        const auto prompt = Tr(L"merge_link_target_prompt", L"Enter an existing ID in this source book.") +
            L"\r\n" + labels[item.book] + L" — #" + issue.target;
        if (AU::InputBoxOwned(value, Tr(L"merge_link_target", L"Choose new ID…").c_str(), prompt.c_str(), window) != IDYES)
            return;
        value.Trim();
        if (value.IsEmpty()) return;
        if (value[0] == L'#') value.Delete(0);
        repair.target = value.GetString();
    }
    StartMergeLinkReview(std::make_pair(item.book, std::move(repair)));
}

void Dialog::CheckSplitParts()
{
    if (ApplyPendingProfileLinks()) return;
    if (CurrentSplitMode() == SplitPickMode::BySize)
    {
        CalculateSplitSize();
        return;
    }
    auto outputs = Plan();
    if (!split || outputs.empty()) return;
    progressNames.clear();
    for (const auto& output : outputs) progressNames.push_back(Leaf(output.path));
    checkedParts.clear();
    UpdatePreview();
    const auto changed = Tr(L"source_changed", L"The source changed after analysis. Analyze it again.");
    phase = Phase::Analyze;
    StartJob(Job::CheckSplit, [this, outputs = std::move(outputs), changed](const Cancel& cancel) mutable {
        const SourceGuard guard(sources.front());
        if (!(guard.revision == revisions.front())) throw Error{changed};
        const SplitOperation operation(sources.front(), TakeSplitSelections(outputs), cancel);
        const auto progress = [this](Phase currentPhase) { phase = currentPhase; };
        std::vector<CheckedPart> evaluated;
        evaluated.reserve(outputs.size());
        for (size_t index = 0; index < outputs.size(); ++index)
        {
            step = index;
            if (cancel()) return;
            CheckedPart item;
            try
            {
                auto part = operation.BuildPart(index, cancel, progress);
                item.sections = part.sectionCount;
                item.notes = part.noteCount;
                item.images = part.imageCount;
                item.warnings = std::move(part.warnings);
                Validate(part.document, schema, cancel);
                ValidateSemantics(part.document, cancel, item.warnings, &cancelled);
                if (cancel()) return;
                const _bstr_t xml = part.document->xml;
                const int encoded = ::WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, xml, -1, nullptr, 0, nullptr, nullptr);
                item.bytes = encoded > 0 ? encoded - 1 : 0;
            }
            catch (const Error& error) { item.error = error.message; }
            catch (const _com_error& error) { item.error = ComError(error); }
            if (cancel()) return;
            evaluated.push_back(std::move(item));
        }
        checkedParts = std::move(evaluated);
    });
}

void Dialog::CalculateSplitSize()
{
    const auto targetBytes = SplitTargetBytes();
    if (!ready || !targetBytes || HaveSourceErrors()) return;
    sizedSplitParts.clear();
    checkedParts.clear();
    ForgetLinkReview();
    progressNames = {SourceName(sources.front())};
    UpdatePreview();
    const auto changed = Tr(L"source_changed", L"The source changed after analysis. Analyze it again.");
    const auto cover = CurrentSplitCover();
    phase = Phase::Analyze;
    StartJob(Job::PlanSplitSize, [this, targetBytes, changed, cover](const Cancel& cancel) {
        const SourceGuard guard(sources.front());
        if (!(guard.revision == revisions.front())) throw Error{changed};
        sizedSplitParts = PlanSplitBySize(sources.front(), targetBytes, cancel, cover,
            [this](Phase currentPhase) { phase = currentPhase; });
    });
}

void Dialog::UseSplitGroups(std::vector<SplitSelection> parts)
{
    for (auto& part : parts)
    {
        if (part.title.empty()) part.title = SplitTitle(books.front(), part);
        std::sort(part.sections.begin(), part.sections.end());
    }
    if (!parts.empty())
        ::SendDlgItemMessageW(window, SplitContextField, CB_SETCURSEL, static_cast<WPARAM>(parts.front().context), 0);
    splitGroups = std::move(parts);
    ::SendDlgItemMessageW(window, SplitModeField, CB_SETCURSEL, static_cast<WPARAM>(SplitPickMode::Groups), 0);
    PopulateSplitOutline();
    pendingProfileLinks = false;
    UpdatePreview();
}

void Dialog::AdjustPartLinks(SplitLinkAction action)
{
    auto parts = BuildSplitSelections();
    if (parts.empty()) return;
    pendingProfileLinks = false;
    profileLinks = action == SplitLinkAction::Combine ? ProfileLinks::Combine :
        action == SplitLinkAction::Exclude ? ProfileLinks::Exclude : ProfileLinks::ReviewRemovals;
    linkAction = action;
    splitLinkError.clear();
    adjustedLinks = {};
    UpdatePreview();
    progressNames = {SourceName(sources.front())};
    const auto changed = Tr(L"source_changed", L"The source changed after analysis. Analyze it again.");
    phase = Phase::Analyze;
    StartJob(Job::AdjustLinks, [this, parts = std::move(parts), action, changed](const Cancel& cancel) mutable {
        const SourceGuard guard(sources.front());
        if (!(guard.revision == revisions.front())) throw Error{changed};
        SplitLinkInspection inspection;
        adjustedLinks = AdjustSplitLinks(sources.front(), std::move(parts), action, cancel,
            [this](Phase currentPhase) { phase = currentPhase; }, &inspection);
        splitLinkInspection = std::move(inspection);
    });
}

void Dialog::ForgetLinkReview()
{
    splitLinkInspection.reset();
    splitLinkError.clear();
    excludedOutputs.clear();
    pendingProfileLinks = profileLinks != ProfileLinks::Strict;
    adjustedLinks = {};
    approvedUnlinks.clear();
    approvedRemovals.clear();
}

void Dialog::AcceptUnlinks()
{
    if (adjustedLinks.removals.empty()) return;
    approvedUnlinks.clear();
    approvedUnlinks.reserve(adjustedLinks.parts.size());
    for (auto& part : adjustedLinks.parts) approvedUnlinks.push_back(std::move(part.unlink));
    approvedRemovals = std::move(adjustedLinks.removals);
    splitLinkInspection = SplitLinkInspection{};
    adjustedLinks = {};
    checkedParts.clear();
    UpdatePreview();
}

void Dialog::EditSplitLinks()
{
    auto parts = BuildSplitSelections();
    if (parts.empty()) return;
    if (ApplyPendingProfileLinks() || splitLinkInspection) return;
    splitLinkError.clear();
    progressNames = {SourceName(sources.front())};
    phase = Phase::Analyze;
    StartJob(Job::InspectSplitLinks, [this, parts = std::move(parts)](const Cancel& cancel) {
        const SourceGuard guard(sources.front());
        if (!(guard.revision == revisions.front()))
            throw Error{Tr(L"source_changed", L"The source changed after analysis. Analyze it again.")};
        splitLinkInspection = InspectSplitLinks(sources.front(), parts, cancel);
    });
}

void Dialog::SelectSplitLinkPolicy(ProfileLinks policy)
{
    if (profileLinks == policy && !pendingProfileLinks && splitLinkError.empty()) return;
    adjustedLinks = {};
    approvedUnlinks.clear();
    approvedRemovals.clear();
    excludedOutputs.clear();
    checkedParts.clear();
    splitLinkError.clear();
    if (profileLinks == ProfileLinks::ReviewRemovals) splitLinkInspection.reset();
    profileLinks = policy;
    pendingProfileLinks = policy != ProfileLinks::Strict;
    if (!ApplyPendingProfileLinks()) UpdatePreview();
}

void Dialog::OpenSplitGroupEditor()
{
    SelectSplitLinkPolicy(ProfileLinks::Strict);
    if (CurrentSplitMode() != SplitPickMode::Groups) UseSplitGroups(BuildSplitSelections());
    ::SetFocus(ControlWindow(Sections));
    Text(Status, Tr(L"split_links_edit_hint", L"Select a section and move it through the Group menu."));
}

void Dialog::ConfirmSplitLinkChange()
{
    const bool removing = !adjustedLinks.removals.empty();
    const auto& entries = removing ? adjustedLinks.removals : adjustedLinks.excluded;
    if (entries.empty()) return;
    const auto question = removing ?
        Tr(L"split_unlinks_warning", L"Remove the listed links from the output files? The link text stays in the book and the links become inactive.") :
        Tr(L"split_link_exclude_confirm", L"Exclude the listed parts from the output?");
    std::wstring details;
    auto outputs = removing ? std::vector<Output>{} : Plan();
    std::vector<std::pair<size_t, Output>> skipped;
    for (const auto& entry : entries) details += entry + L"\r\n";
    if (!removing) {
        if (outputs.empty()) {
            Notify(Tr(L"destination_path", L"The destination path is invalid or too long."));
            return;
        }
        for (size_t i = 0; i < outputs.size(); ++i) {
            auto& output = outputs[i];
            const auto retained = std::any_of(adjustedLinks.parts.begin(), adjustedLinks.parts.end(), [&](const auto& part) {
                return part.sections == output.splitSelection.sections;
            });
            if (retained) continue;
            details += Leaf(output.path) + L"\r\n";
            output.path = Leaf(output.path);
            skipped.emplace_back(i, std::move(output));
        }
    }
    if (!ViewDiagnosticText(details, Tr(L"split_link_review_changes", L"Review and confirm…"), question)) return;
    if (removing) AcceptUnlinks();
    else {
        const bool allExcluded = adjustedLinks.parts.empty();
        UseSplitGroups(std::move(adjustedLinks.parts));
        excludedOutputs = std::move(skipped);
        Text(Status, allExcluded ? Tr(L"split_links_empty", L"All parts with conflicting links were excluded.") :
            Tr(L"split_links_updated", L"Review the updated groups before exporting."));
    }
}

void Dialog::StartExport()
{
    if (batchActive) {
        StartBatchRun();
        return;
    }
    if (ApplyPendingProfileLinks()) return;
    if (split && (!adjustedLinks.excluded.empty() || !adjustedLinks.removals.empty() || HaveSplitPartErrors())) return;
    if (!split && !CanMerge()) return;
    if (!split && HasPendingMergeLinks()) {
        Text(Status, Tr(L"merge_links_blocked", L"Fix the unresolved links or change the selection before creating the merged book. Open Check links to review them."));
        return;
    }
    auto outputs = Plan();
    if (outputs.empty() || (split && Text(Destination).empty()))
    {
        ChooseDestination();
        outputs = Plan();
        if (outputs.empty() || Text(Destination).empty()) return;
    }
    report.clear();
    published.clear();
    operationError.clear();
    noteRetryAvailable = false;
    failedOutput = NoSection;
    SYSTEMTIME now{};
    ::GetLocalTime(&now);
    wchar_t timestamp[32]{};
    swprintf_s(timestamp, L"%04u-%02u-%02u %02u:%02u:%02u", static_cast<unsigned>(now.wYear),
        static_cast<unsigned>(now.wMonth), static_cast<unsigned>(now.wDay), static_cast<unsigned>(now.wHour),
        static_cast<unsigned>(now.wMinute), static_cast<unsigned>(now.wSecond));
    reportStarted = timestamp;
    reportOptions.clear();
    const auto option = [&](const std::wstring& name, const std::wstring& value) {
        reportOptions += name + L": " + value + L"\r\n";
    };
    const auto combo = [&](int id) {
        const auto choice = ::SendDlgItemMessageW(window, id, CB_GETCURSEL, 0, 0);
        const auto length = ::SendDlgItemMessageW(window, id, CB_GETLBTEXTLEN, choice, 0);
        if (length == CB_ERR) return std::wstring{};
        std::wstring value(static_cast<size_t>(length) + 1, L'\0');
        ::SendDlgItemMessageW(window, id, CB_GETLBTEXT, choice, reinterpret_cast<LPARAM>(value.data()));
        value.resize(static_cast<size_t>(length));
        return value;
    };
    const auto yesNo = [](bool enabled) { return enabled ? Tr(L"yes", L"Yes") : Tr(L"no", L"No"); };
    if (split) {
        option(Tr(L"split_method", L"Split method"), combo(SplitModeField));
        option(Tr(L"pattern", L"File name pattern ({n}, {title})"), PatternText(Template));
        option(Tr(L"split_title_pattern", L"Book title pattern"), PatternText(SplitTitlePattern));
        option(Tr(L"split_link_heading", L"Links between parts"), SplitLinkPolicyName(profileLinks));
        if (CurrentSplitMode() == SplitPickMode::Depth)
            option(Tr(L"report_depth", L"Depth"), std::to_wstring(CurrentSplitDepth()));
        if (CurrentSplitMode() == SplitPickMode::BySize)
            option(Tr(L"split_size_estimate", L"Estimated size (UTF-8 bytes)"), std::to_wstring(SplitTargetBytes()));
        option(Tr(L"report_context", L"Section context"), combo(SplitContextField));
        option(Tr(L"report_cover", L"Cover"), combo(SplitCoverField));
    } else {
        option(Tr(L"collection_title", L"Collection title"), Text(ResultTitle));
        option(Tr(L"merge_outline", L"Merge structure"), combo(MergeLayoutField));
        if (metadata < sources.size()) option(Tr(L"report_metadata_source", L"Metadata source"), ReportSourcePath(sources[metadata]));
        option(Tr(L"renumber_notes", L"Renumber notes throughout the book"),
            yesNo(::IsDlgButtonChecked(window, RenumberNotes) == BST_CHECKED));
        option(Tr(L"deduplicate_binary", L"Merge identical attachments"), yesNo(deduplicateBinaries));
    }
    option(split ? Tr(L"directory", L"Destination folder") : Tr(L"output_file", L"Output file"), Text(Destination));
    progressNames.clear();
    for (auto& output : outputs)
    {
        const std::wstring name = Leaf(output.path);
        try { output.path = AbsolutePath(output.path); }
        catch (const Error&) {} // Let the destination check report the invalid path with the plan.
        progressNames.push_back(name);
    }
    const std::wstring folder = split ? Text(Destination) : std::wstring();
    const std::wstring missingFolder = Tr(L"bad_folder", L"Choose an existing destination folder.");
    const auto chosenCover = ResultCoverOptions();
    const std::wstring coverPath = !split && chosenCover.mode == CoverMode::External && chosenCover.external ?
        chosenCover.external->path : L"";
    reportOutputs = outputs;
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
                output.path = AbsolutePath(output.path);
                if (!IsFb2Path(output.path))
                    throw Error{Tr(L"fb2_extension", L"Choose an output file with the .fb2 or .fb2.zip extension.")};
                output.overwrite = confirmOverwrite && ::GetFileAttributesW(output.path.c_str()) != INVALID_FILE_ATTRIBUTES;
                CheckOutputTarget(output.path, sources, output.overwrite, coverPath);
            }
            catch (const Error& error)
            {
                auto detail = error;
                detail.message = progressNames[i] + L"\r\n" + error.message;
                failedOutput = i;
                throw detail;
            }
            catch (const _com_error& error)
            {
                failedOutput = i;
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
            cancelled = true;
            report = MakeReport();
            Text(Status, Tr(L"cancelled", L"Operation cancelled."));
            UpdateButtons();
            return;
        }
    }
    const std::wstring changed = Tr(L"source_changed", L"The source changed after analysis. Analyze it again.");
    const auto sizeExceeded = Tr(L"split_size_exceeded", L"This part exceeds the target size. Its sections and dependencies must stay together.");
    const std::wstring titleOverride = split ? std::wstring{} : Text(ResultTitle);
    auto mergePlan = split ? MergePlan{} : BuildMergePlan();
    if (!split)
    {
        mergePlan.metadata = ResultMetadataOptions();
        mergePlan.cover = ResultCoverOptions();
        mergePlan.styles = ResultStylesheetOptions();
        mergePlan.deduplicateBinaries = deduplicateBinaries;
        mergePlan.renumberNotes = ::IsDlgButtonChecked(window, RenumberNotes) == BST_CHECKED;
        mergePlan.metadata.edits[static_cast<size_t>(MetadataField::Title)].reset();
    }
    phase = Phase::Analyze;
    StartJob(Job::Export, [this, outputs = std::move(targets), changed, sizeExceeded, titleOverride,
        mergePlan = std::move(mergePlan)](const Cancel& cancel) mutable {
        const auto progress = [this](Phase currentPhase) { phase = currentPhase; };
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
        auto operation = split ?
            std::make_unique<SplitOperation>(sources.front(), TakeSplitSelections(outputs), cancel) : nullptr;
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
                if (!split) part = Merge(sources, metadata, cancel, titleOverride, &mergePlan, progress);
                else part = operation->BuildPart(i, cancel, progress);
                if (output.exceedsTarget) part.warnings.push_back(sizeExceeded);
                for (const auto& warning : part.warnings) summary.warnings.push_back(Leaf(output.path) + L" — " + warning);
                const size_t firstValidationWarning = summary.warnings.size();
                auto stage = std::make_unique<StagedOutput>(part, output.path, sources, schema,
                    output.overwrite, cancel, &summary.warnings, &cancelled, progress);
                for (size_t j = firstValidationWarning; j < summary.warnings.size(); ++j)
                    summary.warnings[j] = Leaf(output.path) + L" — " + summary.warnings[j];
                ++summary.prepared;
                summary.preparedSections += part.sectionCount;
                summary.preparedNotes += part.noteCount;
                summary.preparedImages += part.imageCount;
                part.document = nullptr;
                parts.push_back({std::move(part), std::move(stage)});
                ++completedSteps;
            }
            catch (const Error& error)
            {
                auto detail = error;
                detail.message = progressNames[i] + L"\r\n" + error.message;
                failedOutput = i;
                throw detail;
            }
            catch (const _com_error& error)
            {
                if (error.Error() == HRESULT_FROM_WIN32(ERROR_CANCELLED)) throw;
                failedOutput = i;
                throw Error{progressNames[i] + L"\r\n" + ComError(error)};
            }
        }
        operation.reset();
        step = 0;
        phase = Phase::Publish;
        for (size_t i = 0; i < outputs.size(); ++i)
        {
            step = i;
            if (cancel()) return;
            auto& output = outputs[i];
            try
            {
                parts[i].stage->Commit(cancel);
                summary.Saved(parts[i].stats, std::move(output.path));
                ++completedSteps;
            }
            catch (const Error& error)
            {
                auto detail = error;
                detail.message = progressNames[i] + L"\r\n" + error.message;
                failedOutput = i;
                throw detail;
            }
            catch (const _com_error& error)
            {
                if (error.Error() == HRESULT_FROM_WIN32(ERROR_CANCELLED)) throw;
                failedOutput = i;
                throw Error{progressNames[i] + L"\r\n" + ComError(error)};
            }
        }
    });
}

std::wstring SplitLinkPolicyName(ProfileLinks policy)
{
    switch (policy) {
    case ProfileLinks::Combine: return Tr(L"split_links_combine", L"Combine linked parts");
    case ProfileLinks::Exclude: return Tr(L"split_links_exclude", L"Exclude parts with conflicting links");
    case ProfileLinks::ReviewRemovals: return Tr(L"split_unwrap_links", L"Remove links and keep their text");
    default: return Tr(L"split_keep_links", L"Keep links intact");
    }
}

std::wstring Dialog::ReportSourcePath(const Source& source) const
{
    if (source.path.empty()) return Tr(L"unsaved_book", L"Current unsaved book");
    std::wstring path = source.path;
    try { path = AbsolutePath(path); }
    catch (const Error&) {} // Preserve the supplied path if Windows cannot expand it.
    if (source.archiveEntry) path += L" [" + std::wstring(source.archiveEntry->path.GetString()) + L"]";
    else if (!source.snapshotArchiveMember.empty()) path += L" [" + source.snapshotArchiveMember + L"]";
    return path;
}

std::wstring Dialog::MakeReport() const
{
    const auto line = [](const std::wstring& label, uint64_t count) {
        return label + L" " + std::to_wstring(count) + L"\r\n";
    };
    const auto stats = [&](size_t sections, size_t notes, size_t images) {
        return line(Tr(L"section_count", L"Sections"), sections) + line(Tr(L"notes", L"Notes"), notes) +
            line(Tr(L"images", L"Images"), images);
    };
    size_t inputSections = 0, inputNotes = 0, inputImages = 0, analyzedBooks = 0;
    for (const auto& book : books) {
        ++analyzedBooks;
        if (!book.error.empty()) continue;
        inputSections += book.sectionCount;
        inputNotes += book.noteCount;
        inputImages += book.imageCount;
    }
    const auto fullPath = [](const std::wstring& path) {
        if (path.empty()) return std::wstring{};
        try { return AbsolutePath(path); }
        catch (const Error&) { return std::wstring{}; }
    };
    std::set<std::wstring, FileNameLess> publishedPaths;
    for (const auto& file : summary.files) {
        auto path = fullPath(file);
        if (!path.empty()) publishedPaths.insert(std::move(path));
    }
    const auto wasPublished = [&](const Output& output) {
        return publishedPaths.count(fullPath(output.path)) != 0;
    };
    const auto created = static_cast<size_t>(std::count_if(reportOutputs.begin(), reportOutputs.end(), wasPublished));
    const size_t planned = reportOutputs.size();
    const auto outcome = created == planned && !cancelled && summary.error.empty() ?
        Tr(L"report_success", L"Successful") : created ? Tr(L"report_partial", L"Partially completed") :
        cancelled ? Tr(L"report_cancelled", L"Cancelled") : Tr(L"error", L"Error");
    std::wstring result = (split ? Tr(L"split_window", L"Split FB2") : Tr(L"merge_window", L"Merge FB2")) + L"\r\n";
    result += Tr(L"report_started", L"Started (local time)") + L": " + reportStarted + L"\r\n";
    result += Tr(L"report_outcome", L"Outcome") + L": " + outcome + L"\r\n";
    result += line(Tr(L"source_count", L"Source books"), sources.size());
    result += line(Tr(L"report_analyzed_sources", L"Analyzed source books"), analyzedBooks);
    result += line(Tr(L"result_count", L"Created files"), created);
    const auto profileName = selectedProfile.empty() ? Tr(L"profile_standard_name", L"Standard") : selectedProfile;
    CString profileLabel;
    profileLabel.Format(Tr(L"profile_selected", L"Profile: %s").c_str(), profileName.c_str());
    result += std::wstring(profileLabel.GetString()) + L"\r\n" + reportOptions;
    result += L"\r\n" + Tr(L"source_count", L"Source books") + L"\r\n";
    for (size_t i = 0; i < sources.size(); ++i) {
        const auto& source = sources[i];
        const auto* book = i < books.size() ? &books[i] : nullptr;
        result += std::to_wstring(i + 1) + L". " + (book && !book->title.empty() ? book->title : SourceName(source)) + L"\r\n";
        result += L"    " + ReportSourcePath(source) + L"\r\n";
        if (!source.xml.empty()) {
            const bool unsaved = source.unsavedSnapshot || source.path.empty();
            result += L"    " + (unsaved ? Tr(L"snapshot_unsaved", L"Unsaved editor snapshot") :
                Tr(L"current", L"Current book (snapshot)")) + L"\r\n";
        }
        result += L"    " + (split || Draft(i).included ? Tr(L"report_included", L"Included") :
            Tr(L"report_excluded", L"Excluded")) + L" · ";
        if (!book) result += Tr(L"source_unchecked", L"Source not checked") + L"\r\n";
        else {
            result += (!book->error.empty() ? Tr(L"error", L"Error") : !book->warnings.empty() ?
                Tr(L"source_warnings", L"Warnings") : Tr(L"source_checked", L"Checked")) + L"\r\n";
            if (!book->error.empty()) result += L"    " + book->error + L"\r\n";
            for (const auto& warning : book->warnings) result += L"    " + warning + L"\r\n";
        }
    }
    result += L"\r\n" + stats(inputSections, inputNotes, inputImages) + L"\r\n";
    result += Tr(L"report_output_files", L"Output files") + L"\r\n";
    const auto mergeTitle = Text(ResultTitle);
    const auto describe = [&](size_t i, const Output& output, const std::wstring& status, const std::wstring& reason) {
        const auto title = split ? output.splitSelection.title : !mergeTitle.empty() ? mergeTitle :
            metadata < books.size() ? books[metadata].title : Leaf(output.path);
        result += std::to_wstring(i + 1) + L". " + title + L" — " + status + L"\r\n";
        result += L"    " + output.path + L"\r\n";
        if (!reason.empty()) result += L"    " + reason + L"\r\n";
        if (split)
            for (const auto section : output.splitSelection.sections)
                result += L"    • " + books.front().outline[section].title + L"\r\n";
    };
    const auto destination = Text(Destination);
    const size_t originalPlanSize = planned + excludedOutputs.size();
    size_t workIndex = 0, skipIndex = 0;
    for (size_t ordinal = 0; ordinal < originalPlanSize; ++ordinal) {
        if (skipIndex < excludedOutputs.size() && (excludedOutputs[skipIndex].first <= ordinal || workIndex == planned)) {
            auto skipped = excludedOutputs[skipIndex++].second;
            skipped.path = Join(destination, skipped.path);
            if (auto path = fullPath(skipped.path); !path.empty()) skipped.path = std::move(path);
            describe(ordinal, skipped, Tr(L"report_skipped", L"Skipped"),
                Tr(L"split_links_exclude", L"Exclude parts with conflicting links"));
            continue;
        }
        const auto& output = reportOutputs[workIndex];
        const bool failed = workIndex == failedOutput;
        const auto status = wasPublished(output) ? Tr(L"report_created", L"Created") :
            failed ? Tr(L"error", L"Error") + L" · " + Tr(L"report_not_created", L"Not created") :
                Tr(L"report_not_created", L"Not created");
        describe(ordinal, output, status, failed ? summary.error : std::wstring{});
        ++workIndex;
    }
    result += L"\r\n" + line(Tr(L"planned_count", L"Planned files"), originalPlanSize);
    result += line(Tr(L"report_validated_files", L"Validated files in the plan"), summary.prepared);
    if (summary.prepared) result += stats(summary.preparedSections, summary.preparedNotes, summary.preparedImages);
    result += line(Tr(L"report_files_not_published", L"Files not published"), originalPlanSize - created);
    if (!summary.files.empty()) result += stats(summary.sections, summary.notes, summary.images);
    result += line(Tr(L"auxiliary_body_count", L"Additional bodies"), summary.auxiliaryBodies);
    result += line(Tr(L"renamed", L"Renamed IDs"), summary.renamed);
    if (summary.noteNumbering) result += NoteNumberingText(*summary.noteNumbering) + L"\r\n";
    if (summary.sourceMetadata) result += SourceMetadataText(*summary.sourceMetadata) + L"\r\n";
    for (const auto& [before, after] : summary.idChanges) result += before + L" → " + after + L"\r\n";
    if (summary.deduplication.requested)
    {
        result += line(Tr(L"dedup_count", L"Duplicate attachments removed"), summary.deduplication.removed);
        result += line(Tr(L"dedup_bytes", L"Base64 payload bytes saved"), summary.deduplication.base64Bytes);
        for (const auto& [before, after] : summary.deduplication.aliases) result += before + L" → " + after + L"\r\n";
    }
    if (cancelled) result += L"\r\n" + Tr(L"cancelled", L"Operation cancelled.") + L"\r\n";
    for (const auto& link : approvedRemovals)
        result += Tr(L"split_unlinks_approved", L"Approved link removals") + L" — " + link + L"\r\n";
    for (const auto& warning : summary.warnings)
        result += L"\r\n" + Tr(L"warning", L"Warning") + L" — " + warning + L"\r\n";
    if (!summary.error.empty()) {
        result += L"\r\n" + Tr(L"error", L"Error") + L" — " + summary.error + L"\r\n";
        if (summary.errorSource < sources.size())
            result += Tr(L"report_error_source", L"Source of the error") + L": " +
                ReportSourcePath(sources[summary.errorSource]) + L"\r\n";
        result += Tr(L"report_retry", L"Review the error, update the selection or destination, and analyze again.") + L"\r\n";
    }
    return result;
}

void Dialog::Poll()
{
    if (job == Job::None) return;
    const size_t index = step.load();
    if (!done.load())
    {
        std::wstring status;
        const Phase stage = phase.load();
        if (cancelled) status = Tr(L"cancelling", L"Cancelling…");
        else
        {
            switch (stage)
            {
            case Phase::Scan: status = Tr(L"scanning_folder", L"Scanning folder"); break;
            case Phase::Analyze: status = Tr(L"analyzing", L"Analyzing"); break;
            case Phase::CheckTargets: status = Tr(L"checking_targets", L"Checking destinations"); break;
            case Phase::Structure: status = Tr(L"building_structure", L"Building structure"); break;
            case Phase::Sections: status = Tr(L"copying_sections", L"Copying sections"); break;
            case Phase::Notes: status = Tr(L"processing_notes", L"Processing notes"); break;
            case Phase::Images: status = Tr(L"processing_images", L"Processing images"); break;
            case Phase::Validate: status = Tr(L"validating_output", L"Validating output"); break;
            case Phase::Write: status = Tr(L"writing", L"Writing"); break;
            case Phase::Publish: status = Tr(L"publishing_output", L"Publishing files"); break;
            }
        }
        if (!cancelled && job == Job::Export) status = Tr(L"creating_output", L"Creating output") + L" · " + status;
        if (index < progressNames.size())
            status += L" [" + std::to_wstring(index + 1) + L"/" + std::to_wstring(progressNames.size()) +
                L"] " + progressNames[index];
        Text(Status, status);
        ::SendDlgItemMessageW(window, Progress, PBM_SETPOS, job == Job::Export || job == Job::BatchRun ? completedSteps.load() : index, 0);
        return;
    }
    ::KillTimer(window, kPoll);
    if (worker.joinable()) worker.join();
    const Job finished = job;
    job = Job::None;
    if (finished == Job::Export && summary.files.size() == progressNames.size() && summary.error.empty())
        cancelled = false;
    const bool success = !cancelled && summary.error.empty();
    if (finished == Job::ReviewMergeLinks) {
        if (success && pendingMergeRepair)
            Draft(pendingMergeRepair->first).linkRepairs.push_back(std::move(pendingMergeRepair->second));
        pendingMergeRepair.reset();
        PopulateBooks(SelectedBook());
        UpdatePreview();
        if (!success) {
            Text(Status, cancelled ? Tr(L"cancelled", L"Operation cancelled.") : summary.error);
            if (!cancelled) Notify(summary.error);
        } else if (mergeReview.empty()) {
            Text(Status, Tr(L"merge_links_checked", L"All links in the selected sections passed the check."));
        } else {
            Text(Status, Tr(L"merge_links_blocked",
                L"Fix the unresolved links or change the selection before creating the merged book. Open Check links to review them."));
            ShowMergeLinkReview();
        }
        return;
    }
    if (finished == Job::BatchPlan || finished == Job::BatchRun) {
        if (finished == Job::BatchRun)
            for (auto& entry : batchJobs)
                if (entry.status == BatchStatus::Ready) entry.status = BatchStatus::NotRun;
        batchReady = finished == Job::BatchPlan && success && std::any_of(batchJobs.begin(), batchJobs.end(),
            [](const BatchJob& entry) { return entry.status == BatchStatus::Ready; });
        batchPreview = BatchReport(batchJobs);
        if (!summary.error.empty()) batchPreview += summary.error + L"\r\n";
        if (cancelled) batchPreview += Tr(L"cancelled", L"Operation cancelled.") + L"\r\n";
        if (batchPreview.empty()) batchPreview = Tr(L"batch_empty", L"No batch jobs found.");
        report = batchPreview;
        if (finished == Job::BatchRun) {
            published.clear();
            for (const auto& entry : batchJobs)
                published.insert(published.end(), entry.published.begin(), entry.published.end());
        }
        Text(Status, !success ? (cancelled ? Tr(L"cancelled", L"Operation cancelled.") : summary.error) :
            finished == Job::BatchRun ? Tr(L"batch_run_done", L"Batch ended. Review each job in the report.") :
            batchReady ? Tr(L"batch_review", L"Review the batch preview before running it.") :
            Tr(L"batch_none_ready", L"No batch jobs are ready. See the preview."));
        ::SendDlgItemMessageW(window, Progress, PBM_SETPOS, finished == Job::BatchRun ? completedSteps.load() : progressNames.size(), 0);
        UpdatePreview();
        return;
    }
    if (finished == Job::FolderScan)
    {
        auto folder = std::move(pendingFolder);
        pendingFolder.clear();
        const bool replace = folderReplace;
        folderReplace = false;
        if (success)
        {
            const auto message = Tr(L"source_unreadable", L"Could not read");
            sourceScanWarnings.clear();
            for (const auto& path : unreadable) sourceScanWarnings.push_back(message + L" — " + path);
            if (ApplyFolder(folder, replace)) return;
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
    if (finished == Job::CheckSplit || finished == Job::PlanSplitSize)
    {
        if (!success)
        {
            if (finished == Job::CheckSplit) checkedParts.clear();
            else sizedSplitParts.clear();
        }
        Text(Status, cancelled ? Tr(L"cancelled", L"Operation cancelled.") :
            !success ? summary.error :
            finished == Job::CheckSplit ? Tr(L"split_parts_checked", L"Part check complete. See the preview.") :
            Tr(L"split_size_calculated", L"Parts calculated. Review the preview."));
        if (success) ::SendDlgItemMessageW(window, Progress, PBM_SETPOS, progressNames.size(), 0);
        UpdatePreview();
        return;
    }
    if (finished == Job::InspectSplitLinks) {
        if (!success) {
            splitLinkInspection.reset();
            splitLinkError = summary.error;
            Text(Status, cancelled ? Tr(L"cancelled", L"Operation cancelled.") : Tr(L"failed", L"The operation could not be completed."));
        } else UpdateOverview();
        UpdateButtons();
        return;
    }
    if (finished == Job::AdjustLinks)
    {
        std::wstring status;
        if (!success) splitLinkInspection.reset();
        if (cancelled) status = Tr(L"cancelled", L"Operation cancelled.");
        else if (!success) {
            splitLinkError = summary.error;
            status = Tr(L"failed", L"The operation could not be completed.");
        }
        else if (linkAction == SplitLinkAction::Unlink && !adjustedLinks.removals.empty())
            status = Tr(L"split_unlinks_review", L"Review the proposed removals and confirm them in Processing and automation.");
        else if (linkAction == SplitLinkAction::Exclude && !adjustedLinks.excluded.empty())
            status = Tr(L"split_link_exclude_help", L"Review which parts will be omitted before confirming.");
        else if (adjustedLinks.parts.size() == BuildSplitSelections().size())
            status = Tr(L"split_links_no_change", L"The part plan is unchanged. Use Check parts to review links.");
        else
        {
            status = adjustedLinks.parts.empty() ? Tr(L"split_links_empty", L"All parts with conflicting links were excluded.") :
                Tr(L"split_links_updated", L"Review the updated groups before exporting.");
            auto inspection = std::move(splitLinkInspection);
            UseSplitGroups(std::move(adjustedLinks.parts));
            splitLinkInspection = std::move(inspection);
        }
        if (!success || (linkAction != SplitLinkAction::Unlink && adjustedLinks.excluded.empty())) adjustedLinks = {};
        Text(Status, status);
        UpdatePreview();
        return;
    }
    if (finished == Job::Analysis)
    {
        operationError.clear();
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
        if (ready) {
            ApplyProfileSort();
            if (!split && Text(ResultTitle).empty() && CanMerge()) {
                const auto title = metadata < books.size() ? books[metadata].title : std::wstring{};
                Text(ResultTitle, title.empty() ? Tr(L"merged_book", L"Merged book") : title);
            }
        }
        if (!cancelled && !summary.error.empty()) Text(Details, summary.error);
    }
    else
    {
        report = MakeReport();
        published = std::move(summary.files);
        operationError = summary.error;
        noteRetryAvailable = !split && !summary.unsupportedNote.empty() && !cancelled;
        const auto failedPhase = phase.load();
        destinationNeedsReview = !success && !cancelled && (finished == Job::PrepareExport ||
            (finished == Job::Export && (failedPhase == Phase::Write || failedPhase == Phase::Publish)));
    }
    const std::wstring status = cancelled ? Tr(L"cancelled", L"Operation cancelled.") :
        !success ? Tr(L"failed", L"The operation could not be completed.") :
        finished == Job::Analysis ? (HaveSourceErrors() ?
            Tr(L"analysis_source_errors", L"Analysis complete. Review the sources marked with errors.") :
            !split && HasPendingMergeLinks() ? Tr(L"merge_links_blocked",
                L"Fix the unresolved links or change the selection before creating the merged book. Open Check links to review them.") :
            Tr(L"analysis_done", L"Analysis complete.")) : split ?
                Tr(L"split_success", L"Books created") + L": " + std::to_wstring(published.size()) :
                Tr(L"merge_success", L"The collection was created.");
    std::wstring compactStatus = status;
    if (!success && !cancelled && finished != Job::Analysis) {
        compactStatus = published.empty() ? Tr(L"result_creation_error", L"Error creating output") :
            Tr(L"report_partial", L"Partially completed");
        if (!summary.unsupportedNote.empty())
            compactStatus += L" — " + Tr(L"renumber_notes", L"Renumber notes throughout the book") +
                L" (#" + summary.unsupportedNote + L")";
        else if (!summary.error.empty()) {
            const auto reason = summary.error.find(L"\r\n");
            compactStatus += L" — " + summary.error.substr(reason == std::wstring::npos ? 0 : reason + 2);
        }
    } else if (cancelled && !published.empty()) compactStatus += L" · " + Tr(L"report_partial", L"Partially completed");
    if (finished == Job::Analysis && !success) operationError = summary.error;
    Text(Status, compactStatus);
    if (success || finished == Job::Export) ::SendDlgItemMessageW(window, Progress, PBM_SETPOS,
        finished == Job::Export ? completedSteps.load() : progressNames.size(), 0);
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
    if (split && !settings.empty()) {
        try { SaveSplitPatterns(); }
        catch (const Error& error) { Notify(error.message); }
        catch (const _com_error& error) { Notify(ComError(error)); }
    }
    ::EndDialog(window, IDCANCEL);
}

void Dialog::RememberSplitPattern(int id)
{
    const size_t index = id == Template ? 0 : 1;
    if (!editedPatterns[index]) return;
    editedPatterns[index] = false;
    RememberPattern(enteredPatterns[index], PatternText(id));
}

void Dialog::SaveSplitPatterns()
{
    RememberSplitPattern(Template);
    RememberSplitPattern(SplitTitlePattern);
    if (enteredPatterns[0].empty() && enteredPatterns[1].empty()) return;
    const auto path = Join(settings, L"Fb2OperationsSplitPatterns.json");
    const SettingsStoreLock lock(path);
    if (!lock.locked)
        throw Error{Tr(L"split_history_busy", L"Another window is saving split patterns.")};
    bool existing = false;
    SplitPatternHistory history;
    if (!ReadSplitPatterns(path, history, existing))
        throw Error{Tr(L"split_history_unreadable", L"Saved split patterns could not be read.")};
    for (size_t index = 0; index < history.size(); ++index)
        for (auto entry = enteredPatterns[index].rbegin(); entry != enteredPatterns[index].rend(); ++entry)
            RememberPattern(history[index], *entry);
    const int result = ::SHCreateDirectoryExW(nullptr, settings.c_str(), nullptr);
    if (result != ERROR_SUCCESS && result != ERROR_ALREADY_EXISTS && result != ERROR_FILE_EXISTS)
        throw _com_error(HRESULT_FROM_WIN32(result));
    WriteText(path, SerializeSplitPatterns(history), existing);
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
    request.initialFileName = split ? Tr(L"split_report_filename", L"FB2 split report.txt") :
        Tr(L"merge_report_filename", L"FB2 merge report.txt");
    const auto selected = ModernFileDialog::Show(window, request);
    if (selected.outcome == ModernFileDialog::Outcome::Failed) throw _com_error(selected.error);
    if (selected.outcome != ModernFileDialog::Outcome::Accepted) return;
    const std::wstring& path = selected.paths.front();
    CheckOutputTarget(path, {}, false);
    WriteText(path, report, false);
}

std::vector<std::wstring> Dialog::ExistingResults() const
{
    std::vector<std::wstring> available;
    for (const auto& path : published) {
        const DWORD attributes = ::GetFileAttributesW(path.c_str());
        if (attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY)) available.push_back(path);
    }
    return available;
}

void Dialog::RevealPublishedResult()
{
    const auto available = ExistingResults();
    if (available.empty()) {
        LayoutControls();
        return;
    }
    const auto folder = Parent(available.front());
    if (reinterpret_cast<INT_PTR>(::ShellExecuteW(window, L"open", folder.c_str(), nullptr, nullptr, SW_SHOWNORMAL)) <= 32)
        Notify(Tr(L"bad_folder", L"Choose an existing destination folder."));
}

bool Dialog::ViewDiagnosticText(const std::wstring& details, const std::wstring& caption, const std::wstring& question) const
{
    if (details.empty()) return false;
    struct Content { const std::wstring& text; const std::wstring& caption; const std::wstring& question; };
#pragma pack(push, 2)
    struct TemplateData {
        DLGTEMPLATE dialog{};
        WORD menu = 0, windowClass = 0, title = 0, fontSize = 9;
        wchar_t fontName[13] = L"MS Shell Dlg";
    };
#pragma pack(pop)
    alignas(DWORD) TemplateData data;
    data.dialog.style = WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN | DS_SETFONT | DS_CENTER;
    data.dialog.cx = 300;
    data.dialog.cy = 170;
    const Content content{details, caption, question};
    struct Viewer {
        static INT_PTR CALLBACK Proc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
        {
            if (message == WM_INITDIALOG) {
                const auto& text = *reinterpret_cast<const Content*>(lParam);
                ::SetWindowTextW(hwnd, text.caption.c_str());
                const auto add = [&](LPCWSTR type, LPCWSTR value, DWORD style, RECT rect, int id, DWORD extended) {
                    ::MapDialogRect(hwnd, &rect);
                    const auto control = ::CreateWindowExW(extended, type, value, style | WS_VISIBLE | WS_CHILD | WS_TABSTOP,
                        rect.left, rect.top, rect.right - rect.left, rect.bottom - rect.top, hwnd,
                        reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), _Module.GetResourceInstance(), nullptr);
                    ::SendMessageW(control, WM_SETFONT, ::SendMessageW(hwnd, WM_GETFONT, 0, 0), FALSE);
                    return control;
                };
                const bool confirm = !text.question.empty();
                if (confirm) {
                    const auto prompt = add(L"STATIC", text.question.c_str(), SS_NOPREFIX, {7, 7, 293, 29}, 101, 0);
                    ::SetWindowLongPtrW(prompt, GWL_STYLE, ::GetWindowLongPtrW(prompt, GWL_STYLE) & ~WS_TABSTOP);
                    add(L"BUTTON", Tr(L"yes", L"Yes").c_str(), BS_PUSHBUTTON, {153, 149, 220, 164}, IDYES, 0);
                }
                const auto edit = add(L"EDIT", text.text.c_str(), ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL |
                    WS_VSCROLL, {7, confirm ? 31L : 7L, 293, 144}, 100, WS_EX_CLIENTEDGE);
                const auto cancel = add(L"BUTTON", (confirm ? Tr(L"cancel", L"Cancel") : Tr(L"close", L"Close")).c_str(),
                    BS_DEFPUSHBUTTON, {226, 149, 293, 164}, IDCANCEL, 0);
                ThemeManager::ApplyToWindow(hwnd);
                ::SetFocus(confirm ? cancel : edit);
                ::SendMessageW(edit, EM_SETSEL, 0, 0);
                return FALSE;
            }
            if (message == WM_COMMAND && LOWORD(wParam) == IDYES) {
                ::EndDialog(hwnd, IDYES);
                return TRUE;
            }
            if (message == WM_CLOSE || (message == WM_COMMAND && LOWORD(wParam) == IDCANCEL)) {
                ::EndDialog(hwnd, IDCANCEL);
                return TRUE;
            }
            return FALSE;
        }
    };
    const auto result = ::DialogBoxIndirectParamW(_Module.GetResourceInstance(), &data.dialog, window, &Viewer::Proc,
        reinterpret_cast<LPARAM>(&content));
    if (result == -1) throw _com_error(HRESULT_FROM_WIN32(::GetLastError()));
    return result == IDYES;
}

void Dialog::ShowOperationDiagnostics()
{
    std::wstring details = report.empty() ? operationError : report;
    if (split) {
        const auto diagnostics = SplitDiagnostics();
        if (!diagnostics.empty()) details += L"\r\n" + diagnostics;
    }
    for (size_t i = 0; i < books.size(); ++i)
        if (!books[i].error.empty()) details += SourceName(sources[i]) + L"\r\n" + books[i].error + L"\r\n\r\n";
    ViewDiagnosticText(details, Tr(L"text_filter", L"Text report"));
}

void Dialog::RetryWithoutNoteNumbering()
{
    if (!noteRetryAvailable) return;
    if (ThemeManager::MessageBox(window, Tr(L"retry_keep_note_labels",
        L"Keep the original note labels and create the merged book with the current settings?").c_str(),
        Tr(L"retry_without_note_numbering", L"Retry without renumbering notes").c_str(),
        MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES) return;
    ::CheckDlgButton(window, RenumberNotes, BST_UNCHECKED);
    noteRetryAvailable = false;
    StartExport();
}

void Dialog::OpenResult()
{
    const auto available = ExistingResults();
    if (available.empty()) {
        LayoutControls();
        return;
    }
    size_t index = 0;
    if (available.size() > 1)
    {
        CMenu menu(::CreatePopupMenu());
        if (!menu.m_hMenu) throw _com_error(HRESULT_FROM_WIN32(::GetLastError()));
        for (size_t i = 0; i < available.size(); ++i)
        {
            CString label(Leaf(available[i]).c_str());
            label.Replace(L"&", L"&&");
            ::AppendMenuW(menu, MF_STRING, static_cast<UINT_PTR>(i + 1), label);
        }
        RECT button = {};
        ::GetWindowRect(ControlWindow(OpenResultBook), &button);
        const UINT selected = ThemeManager::TrackPopupMenu(menu,
            TPM_RETURNCMD | TPM_NONOTIFY | TPM_LEFTALIGN, button.left, button.bottom, window);
        if (!selected || selected > available.size()) return;
        index = selected - 1;
    }
    if (split && !settings.empty()) {
        try { SaveSplitPatterns(); }
        catch (const Error& error) { Notify(error.message); }
        catch (const _com_error& error) { Notify(ComError(error)); }
    }
    opened = available[index];
    ::EndDialog(window, IDOK);
}

void Dialog::RefillProfiles(const std::wstring& currentName)
{
    Text(ProfileName, currentName);
}

void Dialog::LoadNamedProfile()
{
    const std::wstring name = Text(ProfileName);
    for (const auto& profile : profiles)
    {
        if (profile.split != split || !WindowsEqual(profile.name, name)) continue;
        ApplyProfile(profile);
        return;
    }
    throw Error{Tr(L"choose_profile", L"Choose a saved profile.")};
}

void Dialog::ApplyProfile(const Profile& profile)
{
    confirmOverwrite = profile.confirmOverwrite;
    if (split)
    {
        RememberSplitPattern(Template);
        RememberSplitPattern(SplitTitlePattern);
        profileDepth = profile.depth;
        profileLinks = profile.links;
        pendingProfileLinks = profile.links != ProfileLinks::Strict;
        ::SendDlgItemMessageW(window, SplitModeField, CB_SETCURSEL, static_cast<WPARAM>(profile.splitMode), 0);
        ::SendDlgItemMessageW(window, SplitContextField, CB_SETCURSEL, static_cast<WPARAM>(profile.splitContext), 0);
        ::SendDlgItemMessageW(window, SplitCoverField, CB_SETCURSEL, static_cast<WPARAM>(profile.splitCover), 0);
        const auto levels = ::SendDlgItemMessageW(window, SplitDepthField, CB_GETCOUNT, 0, 0);
        if (levels > 0) ::SendDlgItemMessageW(window, SplitDepthField, CB_SETCURSEL,
            (std::min)(profileDepth, static_cast<size_t>(levels)) - 1, 0);
        SetSplitPattern(Template, profile.pattern.empty() ? kDefaultPattern : profile.pattern);
        SetSplitPattern(SplitTitlePattern, profile.titlePattern.empty() ? L"{section-title}" : profile.titlePattern);
        sizedSplitParts.clear();
        Text(SplitSizeField, std::to_wstring(profile.sizeMiB));
        Text(Destination, profile.folder);
        PopulateSplitOutline();
    }
    else
    {
        mergeFolder = profile.folder;
        mergeZip = IsFb2Zip(profile.pattern);
        const std::wstring existing = Text(Destination);
        Text(Destination, existing.empty() || mergeFolder.empty() ? L"" : Join(mergeFolder, WithFb2Extension(Leaf(existing), mergeZip)));
        if (Text(Destination).empty() && ready && metadata < books.size() && !mergeFolder.empty())
            Text(Destination, Join(mergeFolder, WithFb2Extension(FileStem(books[metadata].title), mergeZip)));
        ::SendDlgItemMessageW(window, MergeLayoutField, CB_SETCURSEL, static_cast<WPARAM>(profile.mergeLayout), 0);
        metadataOptions = profile.metadata;
        ::CheckDlgButton(window, RenumberNotes, profile.renumberNotes ? BST_CHECKED : BST_UNCHECKED);
        metadataLinks.clear();
        Text(ResultTitle, metadataOptions.edits[static_cast<size_t>(MetadataField::Title)].value_or(L""));
        coverOptions = {};
        coverOptions.mode = profile.mergeCover;
        coverOptions.otherCovers = profile.otherCovers;
        coverSource = {};
        stylesheetOptions = {profile.styles, NoSection};
        stylesheetSource = {};
        deduplicateBinaries = profile.deduplicate;
        ::CheckDlgButton(window, DeduplicateBooks, deduplicateBinaries ? BST_CHECKED : BST_UNCHECKED);
        profileSort = profile.sort;
        pendingProfileSort = profileSort.has_value();
        ::SendDlgItemMessageW(window, SortField, CB_SETCURSEL, static_cast<WPARAM>(profileSort.value_or(BookSort::FileName)), 0);
        ApplyProfileSort();
        const int selected = SelectedBook();
        PopulateOutline({selected < 0 ? NoSection : static_cast<size_t>(selected), NoSection});
    }
    UpdatePreview();
    Text(Status, !split && profile.mergeCover == CoverMode::External ?
        Tr(L"profile_external_cover", L"Profile applied. Choose an external cover in Metadata.") :
        Tr(L"profile_applied", L"Profile applied."));
}

void Dialog::ApplyProfileSort()
{
    if (!split && pendingProfileSort && ready && profileSort) {
        pendingProfileSort = false;
        SortSourceBooks();
    }
}

bool Dialog::ApplyPendingProfileLinks()
{
    if (!split || !pendingProfileLinks || BuildSplitSelections().empty()) return false;
    pendingProfileLinks = false;
    switch (profileLinks)
    {
    case ProfileLinks::Strict: return false;
    case ProfileLinks::Combine: AdjustPartLinks(SplitLinkAction::Combine); break;
    case ProfileLinks::Exclude: AdjustPartLinks(SplitLinkAction::Exclude); break;
    case ProfileLinks::ReviewRemovals: AdjustPartLinks(SplitLinkAction::Unlink); break;
    }
    return true;
}

Profile Dialog::CaptureProfile(const std::wstring& name) const
{
    Profile profile;
    profile.name = name;
    profile.split = split;
    profile.confirmOverwrite = confirmOverwrite;
    if (split) {
        profile.folder = Text(Destination);
        profile.pattern = PatternText(Template);
        profile.titlePattern = PatternText(SplitTitlePattern);
        profile.splitMode = CurrentSplitMode();
        const auto context = ::SendDlgItemMessageW(window, SplitContextField, CB_GETCURSEL, 0, 0);
        if (context >= 0) profile.splitContext = static_cast<SplitContext>(context);
        profile.splitCover = CurrentSplitCover();
        profile.depth = static_cast<unsigned>((std::min)(profileDepth, size_t{999999}));
        if (const auto bytes = SplitTargetBytes()) profile.sizeMiB = static_cast<unsigned>(bytes / (1024 * 1024));
        profile.links = profileLinks;
    } else {
        const auto destination = Text(Destination);
        profile.folder = Parent(destination);
        if (profile.folder.empty()) profile.folder = mergeFolder;
        if (IsFb2Zip(destination) || (destination.empty() && mergeZip)) profile.pattern = L".fb2.zip";
        profile.sort = profileSort;
        profile.mergeLayout = CurrentMergeLayout();
        profile.metadata = metadataOptions;
        profile.renumberNotes = ::IsDlgButtonChecked(window, RenumberNotes) == BST_CHECKED;
        const auto title = Text(ResultTitle);
        auto& titleEdit = profile.metadata.edits[static_cast<size_t>(MetadataField::Title)];
        if (title.empty()) titleEdit.reset();
        else titleEdit = title;
        profile.mergeCover = coverOptions.mode;
        profile.otherCovers = coverOptions.otherCovers;
        profile.styles = stylesheetOptions.policy;
        profile.deduplicate = deduplicateBinaries;
    }
    return profile;
}

void Dialog::ChangeProfiles(const std::wstring& selected, const std::function<void(std::vector<Profile>&)>& edit)
{
    if (!profilesValid) return;
    const std::wstring path = Join(settings, L"Fb2OperationsProfiles.json");
    // Different editor windows can save the same profile store concurrently.
    const SettingsStoreLock lock(path);
    if (!lock.locked) throw Error{Tr(L"profile_busy", L"The profile store is in use. Try again.")};
    std::vector<Profile> updated;
    std::wstring revision;
    if (!ReadProfiles(path, updated, revision))
        throw Error{Tr(L"profile_corrupt", L"The profile store is unreadable or damaged.")};
    if (revision != profileRevision)
        throw Error{Tr(L"profile_changed", L"Another window changed the profiles. Reopen this dialog to reload them.")};
    edit(updated);
    if (updated.size() > kMaxProfiles) throw Error{Tr(L"profile_limit", L"The profile store is full.")};
    const std::wstring document = SerializeProfiles(updated);
    if (document.size() > kProfileStoreLimit) throw Error{Tr(L"profile_limit", L"The profile store is full.")};
    const int result = ::SHCreateDirectoryExW(nullptr, settings.c_str(), nullptr);
    if (result != ERROR_SUCCESS && result != ERROR_ALREADY_EXISTS && result != ERROR_FILE_EXISTS)
        throw _com_error(HRESULT_FROM_WIN32(result));
    WriteText(path, document, !revision.empty());
    profileRevision = document;
    profiles = std::move(updated);
    RefillProfiles(selected);
    Text(Status, selected.empty() ? Tr(L"profile_removed", L"Profile deleted.") : Tr(L"profile_saved", L"Profile saved."));
}

void Dialog::SaveNamedProfile(const std::wstring& name, bool createOnly)
{
    CString trimmed(name.c_str());
    trimmed.Trim();
    if (trimmed.IsEmpty() || trimmed.GetLength() > 80)
        throw Error{Tr(L"profile_required", L"Enter a name for the profile.")};
    auto profile = CaptureProfile(trimmed.GetString());
    const auto normalized = profile.name;
    ChangeProfiles(normalized, [&](std::vector<Profile>& updated) {
        auto existing = std::find_if(updated.begin(), updated.end(), [&](const Profile& entry) {
            return entry.split == split && WindowsEqual(entry.name, normalized);
        });
        if (existing == updated.end()) updated.push_back(std::move(profile));
        else if (createOnly) throw Error{Tr(L"profile_duplicate", L"A profile with that name already exists.")};
        else *existing = std::move(profile);
    });
}

void Dialog::EditProfiles()
{
    enum : UINT { Create = 1, Rename, Copy, RemoveSaved, Reset, Overwrite, BatchFolder, BatchSeries, BatchSeparate,
        BatchClear, SaveCurrent, SavedBase = 100 };
    const auto selected = Text(ProfileName);
    const bool exists = profilesValid && std::any_of(profiles.begin(), profiles.end(), [&](const Profile& profile) {
        return profile.split == split && WindowsEqual(profile.name, selected);
    });
    CMenu menu(::CreatePopupMenu());
    if (!menu.m_hMenu) throw _com_error(HRESULT_FROM_WIN32(::GetLastError()));
    const auto add = [&](UINT id, LPCWSTR key, LPCWSTR fallback, UINT flags = MF_ENABLED) {
        ::AppendMenuW(menu, MF_STRING | flags, id, Tr(key, fallback).c_str());
    };
    add(Reset, L"profile_standard_name", L"Standard", selected.empty() ? MF_CHECKED : MF_ENABLED);
    for (size_t index = 0; index < profiles.size(); ++index) {
        const auto& profile = profiles[index];
        if (profile.split != split) continue;
        CString label(profile.name.c_str());
        label.Replace(L"&", L"&&");
        ::AppendMenuW(menu, MF_STRING | (WindowsEqual(selected, profile.name) ? MF_CHECKED : MF_ENABLED),
            SavedBase + index, label);
    }
    ::AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    add(SaveCurrent, L"save_profile", L"Save profile", exists ? MF_ENABLED : MF_GRAYED);
    add(Create, L"profile_new", L"New profile…", profilesValid ? MF_ENABLED : MF_GRAYED);
    add(Rename, L"profile_rename", L"Rename profile…", exists ? MF_ENABLED : MF_GRAYED);
    add(Copy, L"profile_copy", L"Copy profile…", exists ? MF_ENABLED : MF_GRAYED);
    add(RemoveSaved, L"profile_delete", L"Delete profile…", exists ? MF_ENABLED : MF_GRAYED);
    ::AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    add(Overwrite, L"profile_overwrite", L"Allow replacing files with confirmation", confirmOverwrite ? MF_CHECKED : MF_UNCHECKED);
    ::AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    if (split) add(BatchSeparate, L"batch_split", L"Batch split from folder…", exists ? MF_ENABLED : MF_GRAYED);
    else {
        add(BatchFolder, L"batch_by_folder", L"Batch merge by folder…", exists ? MF_ENABLED : MF_GRAYED);
        add(BatchSeries, L"batch_by_series", L"Batch merge by series…", exists ? MF_ENABLED : MF_GRAYED);
    }
    if (batchActive) add(BatchClear, L"batch_clear", L"Close batch preview");
    RECT button{};
    ::GetWindowRect(ControlWindow(ProfileName), &button);
    const auto choice = ThemeManager::TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_LEFTALIGN,
        button.left, button.bottom, window);
    if (!choice) return;
    if (choice >= SavedBase) {
        Text(ProfileName, profiles.at(choice - SavedBase).name);
        LoadNamedProfile();
        return;
    }
    if (choice == SaveCurrent) {
        SaveNamedProfile(selected);
        return;
    }
    if (choice == BatchClear) {
        ClearBatch();
        return;
    }
    if (choice == BatchFolder || choice == BatchSeries || choice == BatchSeparate) {
        ChooseBatch(selected, choice == BatchFolder ? BatchGrouping::Folder :
            choice == BatchSeries ? BatchGrouping::Series : BatchGrouping::Separate);
        return;
    }
    if (choice == Reset) {
        Profile defaults;
        defaults.split = split;
        defaults.folder = split ? Text(Destination) : Parent(Text(Destination));
        if (!split && defaults.folder.empty()) defaults.folder = mergeFolder;
        ApplyProfile(defaults);
        Text(ProfileName, L"");
        Text(Status, Tr(L"profile_defaults_restored", L"Default settings restored."));
        return;
    }
    if (choice == Overwrite) {
        confirmOverwrite = !confirmOverwrite;
        return;
    }
    CString input;
    if (choice == Rename) input = selected.c_str();
    if (choice == RemoveSaved) {
        if (ThemeManager::MessageBox(window, (Tr(L"profile_delete_confirm", L"Delete this saved profile?") + L"\r\n" + selected).c_str(),
            Tr(L"manage_profiles", L"Profiles…").c_str(), MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES) return;
    } else {
        if (AU::InputBoxOwned(input, Tr(L"manage_profiles", L"Profiles…").c_str(),
            Tr(L"profile_required", L"Enter a name for the profile.").c_str(), window) != IDYES) return;
        input.Trim();
        if (input.IsEmpty() || input.GetLength() > 80)
            throw Error{Tr(L"profile_required", L"Enter a name for the profile.")};
    }
    const std::wstring name(input.GetString());
    if (choice == Create) {
        SaveNamedProfile(name, true);
        return;
    }
    EditSavedProfile(selected, name, choice == Copy);
}

void Dialog::EditSavedProfile(const std::wstring& selected, const std::wstring& name, bool copy)
{
    ChangeProfiles(name, [&](std::vector<Profile>& updated) {
        const auto matches = [&](const Profile& entry, const std::wstring& value) {
            return entry.split == split && WindowsEqual(entry.name, value);
        };
        const auto original = std::find_if(updated.begin(), updated.end(), [&](const Profile& entry) { return matches(entry, selected); });
        if (original == updated.end()) throw Error{Tr(L"choose_profile", L"Choose a saved profile.")};
        if (name.empty()) {
            updated.erase(original);
            return;
        }
        if (std::any_of(updated.begin(), updated.end(), [&](const Profile& entry) {
            return (copy || &entry != &*original) && matches(entry, name);
        })) throw Error{Tr(L"profile_duplicate", L"A profile with that name already exists.")};
        if (!copy) original->name = name;
        else {
            auto duplicate = *original;
            duplicate.name = name;
            updated.push_back(std::move(duplicate));
        }
    });
}

void Dialog::ChooseBatch(const std::wstring& profileName, BatchGrouping grouping)
{
    const auto& selected = BatchProfile(profiles, profileName, split);
    ModernFileDialog::Request request;
    request.pickFolders = true;
    request.pathMustExist = true;
    request.title = Tr(L"batch_source_folder", L"Choose the source folder");
    const auto sourceFolder = ModernFileDialog::Show(window, request);
    if (sourceFolder.outcome == ModernFileDialog::Outcome::Failed) throw _com_error(sourceFolder.error);
    if (sourceFolder.outcome != ModernFileDialog::Outcome::Accepted) return;
    request.initialFolder = selected.folder;
    request.title = Tr(L"batch_destination", L"Choose the output folder");
    const auto destination = ModernFileDialog::Show(window, request);
    if (destination.outcome == ModernFileDialog::Outcome::Failed) throw _com_error(destination.error);
    if (destination.outcome != ModernFileDialog::Outcome::Accepted) return;
    StartBatchPlan(selected, grouping, sourceFolder.paths.front(), destination.paths.front());
}

void Dialog::StartBatchPlan(const Profile& profile, BatchGrouping grouping, const std::wstring& sourceFolder,
    const std::wstring& destination)
{
    batchJobs.clear();
    batchPreview.clear();
    batchActive = true;
    batchReady = false;
    report.clear();
    progressNames = {sourceFolder};
    phase = Phase::Scan;
    StartJob(Job::BatchPlan, [this, profile, grouping, sourceFolder, destination](const Cancel& cancel) {
        batchJobs = PlanBatch(sourceFolder, destination, schema, profile, grouping, cancel, cancelled,
            [this](Phase currentPhase) { phase = currentPhase; }, &batchRoots);
    });
    UpdatePreview();
}

void Dialog::StartBatchRun()
{
    if (!batchReady) return;
    batchReady = false;
    progressNames.clear();
    for (const auto& entry : batchJobs) progressNames.push_back(entry.name);
    phase = Phase::Analyze;
    StartJob(Job::BatchRun, [this](const Cancel& cancel) {
        RunBatchJobs(batchRoots, batchJobs, schema, split, cancel, cancelled,
            [this](Phase currentPhase) { phase = currentPhase; },
            [this](size_t index) { step = index; }, [this]() { ++completedSteps; });
    });
}

void Dialog::ClearBatch()
{
    batchJobs.clear();
    batchPreview.clear();
    batchActive = false;
    batchReady = false;
    UpdatePreview();
}

void Dialog::OnCommand(WPARAM wParam)
{
    const int id = LOWORD(wParam);
    const int notification = HIWORD(wParam);
    if (initializing) return;
    if (id == IDCANCEL) {
        if (draggedOutline) EndOutlineDrag();
        else CancelOrClose();
        return;
    }
    if (job != Job::None) return;
    switch (id)
    {
    case AddFiles: AddSources(false); break;
    case AddFolder: ChooseSourceFolder(); break;
    case Advanced:
        advanced = !advanced;
        Text(Advanced, advanced ? Tr(L"hide_advanced_settings", L"Hide advanced settings") :
            Tr(L"advanced_settings", L"Advanced settings…"));
        if (advanced && ready && !split && TabCtrl_GetCurSel(ControlWindow(AdvancedTabs)) == 0) PopulateSections();
        LayoutControls();
        break;
    case FixIssues: RepairIssues(); break;
    case DeduplicateBooks: deduplicateBinaries = ::IsDlgButtonChecked(window, DeduplicateBooks) == BST_CHECKED; break;
    case SaveResultReport: SaveReport(); break;
    case OpenResultBook: OpenResult(); break;
    case RevealResult: RevealPublishedResult(); break;
    case ShowDiagnostics: ShowOperationDiagnostics(); break;
    case RetryNotes: RetryWithoutNoteNumbering(); break;
    case ToggleBooks:
        SetBooksIncluded(std::any_of(sources.begin(), sources.end(), [&](const Source& source) {
            return !drafts.at(DraftKey(source)).included;
        }));
        break;
    case LinkStrict: SelectSplitLinkPolicy(ProfileLinks::Strict); break;
    case LinkCombine: SelectSplitLinkPolicy(ProfileLinks::Combine); break;
    case LinkExclude: SelectSplitLinkPolicy(ProfileLinks::Exclude); break;
    case LinkUnlink: SelectSplitLinkPolicy(ProfileLinks::ReviewRemovals); break;
    case LinkGroups: OpenSplitGroupEditor(); break;
    case LinkConfirm: ConfirmSplitLinkChange(); break;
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
    case MergeLinks: StartMergeLinkReview(); break;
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
            if (id == SplitDepthField) profileDepth = CurrentSplitDepth();
            PopulateSplitOutline(SelectedOutline());
            UpdatePreview();
        }
        break;
    case ResultTitle: case Destination:
        if (notification == EN_CHANGE) {
            if (id == Destination && destinationNeedsReview) {
                destinationNeedsReview = false;
                summary.error.clear();
            }
            UpdatePreview();
        }
        break;
    case Template: case SplitTitlePattern:
        if (notification == CBN_EDITCHANGE) editedPatterns[id == Template ? 0 : 1] = true;
        if (notification == CBN_KILLFOCUS) RememberSplitPattern(id);
        if (notification == CBN_EDITCHANGE || notification == CBN_SELCHANGE) {
            if (id == SplitTitlePattern) checkedParts.clear();
            UpdatePreview();
        }
        break;
    case SplitCoverField:
        if (notification == CBN_SELCHANGE)
        {
            sizedSplitParts.clear();
            checkedParts.clear();
            ForgetLinkReview();
            UpdatePreview();
        }
        break;
    case SplitSizeField:
        if (notification == EN_CHANGE && ready)
        {
            sizedSplitParts.clear();
            checkedParts.clear();
            ForgetLinkReview();
            UpdatePreview();
        }
        break;
    case Browse: ChooseDestination(); break;
    case AnalyzeButton: StartAnalysis(); break;
    case CheckParts: CheckSplitParts(); break;
    case SplitLinks: EditSplitLinks(); break;
    case RunButton: StartExport(); break;
    case LoadProfile: LoadNamedProfile(); break;
    case SaveProfile: SaveNamedProfile(Text(ProfileName)); break;
    case ProfileName: EditProfiles(); break;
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
    data.dialog.style = WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME | WS_MAXIMIZEBOX |
        WS_CLIPCHILDREN | DS_SETFONT | DS_CENTER;
    data.dialog.cx = kDialogWidth;
    data.dialog.cy = kDialogHeight;
    const INT_PTR result = ::DialogBoxIndirectParamW(_Module.GetResourceInstance(), &data.dialog,
        owner, &Proc, reinterpret_cast<LPARAM>(this));
    if (result == -1) throw _com_error(HRESULT_FROM_WIN32(::GetLastError()));
    return opened;
}

bool Dialog::TestBatch(HWND owner, const std::wstring& folder, const std::wstring& schemaPath,
    const std::wstring& firstXml, const std::wstring& secondXml)
{
    const auto inputs = Join(folder, L"inputs");
    const auto destination = Join(inputs, L"outputs");
    const auto make = [](const std::wstring& path) {
        const auto result = ::SHCreateDirectoryExW(nullptr, path.c_str(), nullptr);
        if (result != ERROR_SUCCESS && result != ERROR_ALREADY_EXISTS) throw _com_error(HRESULT_FROM_WIN32(result));
    };
    make(destination);
    for (const auto* name : {L"Alpha", L"Beta", L"Broken"}) make(Join(inputs, name));
    const auto putBook = [&](const std::wstring& path, std::wstring xml, const std::wstring& series, unsigned number) {
        const auto close = xml.find(L"</title-info>");
        if (close == std::wstring::npos) throw _com_error(E_UNEXPECTED);
        xml.insert(close, L"<sequence name='" + series + L"' number='" + std::to_wstring(number) + L"'/>");
        WriteText(path, xml, false);
    };
    for (const auto* group : {L"Alpha", L"Beta"}) {
        const auto groupPath = Join(inputs, group);
        const auto series = std::wstring(L"Series ") + group;
        putBook(Join(groupPath, L"b.fb2"), firstXml, series, 1);
        putBook(Join(groupPath, L"a.fb2"), secondXml, series, 2);
    }
    WriteText(Join(Join(inputs, L"Broken"), L"bad.fb2"), L"<invalid>", false);
    bool passed = false;
    Dialog dialog(false, {}, schemaPath, {});
    dialog.sourceListProbe = [&](Dialog& probe) {
        const auto wait = [&] {
            const auto deadline = ::GetTickCount64() + 15000;
            while (probe.job != Job::None && ::GetTickCount64() < deadline) {
                probe.Poll();
                ::Sleep(10);
            }
            return probe.job == Job::None;
        };
        Profile profile;
        profile.sort = BookSort::SeriesNumber;
        // The worker must keep its own inputs after the caller's copies expire.
        probe.StartBatchPlan(Profile(profile), BatchGrouping::Folder,
            std::wstring(inputs), std::wstring(destination));
        if (!wait() || !probe.batchReady || probe.batchJobs.size() != 3) return;
        const auto& first = probe.batchJobs[0];
        const auto& second = probe.batchJobs[1];
        if (first.status != BatchStatus::Ready || second.status != BatchStatus::Ready ||
            probe.batchJobs[2].status != BatchStatus::Blocked || Leaf(first.inputs[0].path) != L"b.fb2" ||
            ::GetFileAttributesW(first.outputs[0].path.c_str()) != INVALID_FILE_ATTRIBUTES ||
            ::GetFileAttributesW(second.outputs[0].path.c_str()) != INVALID_FILE_ATTRIBUTES ||
            probe.Text(Preview).find(first.outputs[0].path) == std::wstring::npos) return;
        const auto existing = first.outputs[0].path;
        WriteText(existing, L"existing result", false);
        probe.OnCommand(RunButton);
        if (!wait() || probe.batchJobs[0].status != BatchStatus::Failed || probe.batchJobs[1].status != BatchStatus::Done ||
            probe.published.size() != 1 || probe.report.find(existing) == std::wstring::npos) return;
        std::wstring untouched;
        if (!FbeRuntimeLocalization::ReadUtf8TextFile(existing.c_str(), untouched) || untouched != L"existing result") return;
        Validate(Load({probe.published.front(), {}}), schemaPath);
        probe.StartBatchPlan(profile, BatchGrouping::Series, inputs, destination);
        if (!wait() || !probe.batchReady || probe.batchJobs.size() != 3 ||
            std::count_if(probe.batchJobs.begin(), probe.batchJobs.end(), [](const BatchJob& entry) {
                return entry.status == BatchStatus::Ready && entry.inputs.size() == 2;
            }) != 2) return;
        Profile splitProfile;
        splitProfile.split = true;
        splitProfile.splitMode = SplitPickMode::Depth;
        splitProfile.depth = 1;
        std::atomic_bool stop = false;
        BatchRoots depthRoots;
        auto depth = PlanBatch(inputs, destination, schemaPath, splitProfile, BatchGrouping::Separate,
            [] { return false; }, stop, [](Phase) {}, &depthRoots);
        splitProfile.splitMode = SplitPickMode::BySize;
        splitProfile.sizeMiB = 1;
        const auto sized = PlanBatch(inputs, destination, schemaPath, splitProfile, BatchGrouping::Separate,
            [] { return false; }, stop, [](Phase) {});
        const auto readyWith = [](const std::vector<BatchJob>& jobs, size_t parts) {
            return std::count_if(jobs.begin(), jobs.end(), [&](const BatchJob& entry) {
                return entry.status == BatchStatus::Ready && entry.outputs.size() == parts;
            });
        };
        if (depth.size() != 5 || sized.size() != 5 || readyWith(depth, 2) != 4 || readyWith(sized, 1) != 4) return;
        const auto interrupted = std::find_if(depth.begin(), depth.end(), [](const BatchJob& entry) {
            return entry.status == BatchStatus::Ready;
        });
        try {
            const BatchExecution execution(depthRoots);
            ExecuteBatchJob(*interrupted, schemaPath, true, [&] { return stop.load(); }, stop,
                [&](Phase currentPhase) { if (currentPhase == Phase::Publish) stop = true; }, &execution);
        } catch (const _com_error& error) {
            if (error.Error() != HRESULT_FROM_WIN32(ERROR_CANCELLED)) throw;
            passed = interrupted->published.empty() && std::all_of(interrupted->outputs.begin(), interrupted->outputs.end(),
                [](const Output& output) { return ::GetFileAttributesW(output.path.c_str()) == INVALID_FILE_ATTRIBUTES; });
        }
        if (!passed) return;
        wchar_t zipFixture[MAX_PATH]{};
        const auto zipLength = ::GetEnvironmentVariableW(L"FBE_FB2_OPERATIONS_ZIP_FIXTURE", zipFixture, _countof(zipFixture));
        if (!zipLength || zipLength >= _countof(zipFixture)) return;
        passed = false;
        const auto archived = Join(folder, L"archived");
        make(archived);
        const auto archiveInput = Join(archived, L"books.fb2.zip");
        if (!::CopyFileW(zipFixture, archiveInput.c_str(), TRUE)) return;
        splitProfile.pattern = L"{number:02}_{title}.fb2.zip";
        stop = false;
        BatchRoots zipRoots;
        auto zipJobs = PlanBatch(archived, destination, schemaPath, splitProfile, BatchGrouping::Separate,
            [] { return false; }, stop, [](Phase) {}, &zipRoots);
        if (zipJobs.size() != 3 || readyWith(zipJobs, 1) != 3) return;
        for (auto& entry : zipJobs) {
            if (entry.inputs.size() != 1 || !entry.inputs.front().archiveEntry || !IsFb2Zip(entry.outputs.front().path)) return;
            const BatchExecution execution(zipRoots);
            ExecuteBatchJob(entry, schemaPath, true, [] { return false; }, stop, [](Phase) {}, &execution);
            if (entry.published.size() != 1 || ListZipSources(entry.published.front()).size() != 1) return;
        }
        passed = true;
    };
    dialog.Show(owner);
    return passed;
}

// Use the real modal window so both accepting and denying exercise the dialog command.
bool AnswerProbeDialog(HWND owner, int answer, const std::function<void()>& command)
{
    struct Response {
        HWND owner;
        int button;
        ULONGLONG deadline;
        bool answered = false;
    };
    constexpr LPCWSTR property = L"FBE.Fb2Operations.TestModalResponse";
    struct Driver {
        static void CALLBACK Tick(HWND owner, UINT, UINT_PTR, DWORD)
        {
            auto* response = reinterpret_cast<Response*>(::GetPropW(owner, L"FBE.Fb2Operations.TestModalResponse"));
            if (!response || response->answered) return;
            ::EnumThreadWindows(::GetCurrentThreadId(), &FindDialog, reinterpret_cast<LPARAM>(response));
        }
        static BOOL CALLBACK FindDialog(HWND dialog, LPARAM parameter)
        {
            auto& response = *reinterpret_cast<Response*>(parameter);
            if (::GetWindow(dialog, GW_OWNER) != response.owner || !::IsWindowVisible(dialog)) return TRUE;
            if (const auto button = ::GetDlgItem(dialog, response.button)) {
                response.answered = ::PostMessageW(dialog, WM_COMMAND, MAKEWPARAM(response.button, BN_CLICKED),
                    reinterpret_cast<LPARAM>(button)) != FALSE;
                return FALSE;
            }
            if (::GetTickCount64() >= response.deadline) ::PostMessageW(dialog, WM_CLOSE, 0, 0);
            return TRUE;
        }
    };
    constexpr UINT_PTR timer = 0xFB56;
    Response response{owner, answer, ::GetTickCount64() + 2000};
    if (!::SetPropW(owner, property, reinterpret_cast<HANDLE>(&response))) return false;
    struct TimerScope {
        HWND owner;
        LPCWSTR property;
        UINT_PTR timer;
        ~TimerScope() {
            if (timer) ::KillTimer(owner, timer);
            ::RemovePropW(owner, property);
        }
    } scope{owner, property, ::SetTimer(owner, timer, 20, &Driver::Tick)};
    if (!scope.timer) return false;
    ::ShowWindow(owner, SW_SHOWNOACTIVATE);
    command();
    return response.answered;
}

CString ProbeFileSha256(const std::wstring& path)
{
    CAtlFile file;
    CheckError(file.Create(path.c_str(), GENERIC_READ, FILE_SHARE_READ, OPEN_EXISTING));
    ULONGLONG size = 0;
    CheckError(file.GetSize(size));
    if (!size || size > INT_MAX) return {};
    std::vector<BYTE> bytes(static_cast<size_t>(size));
    DWORD read = 0;
    CheckError(file.Read(bytes.data(), static_cast<DWORD>(size), read));
    return read == size ? FCCrypt::Get_SHA256(bytes.data(), static_cast<int>(size)) : CString{};
}

void SaveProbeReport(LPCWSTR name, const std::wstring& report)
{
    wchar_t directory[MAX_PATH]{};
    const DWORD length = ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_ARTIFACT_DIR", directory, _countof(directory));
    if (length && length < _countof(directory)) WriteText(Join(directory, name), report, true);
}

bool Dialog::TestLayout(HWND owner, bool splitMode, std::wstring& failure, const DialogCapture& capture,
    const std::wstring& splitXml)
{
    bool passed = false;
    Dialog dialog(splitMode, {}, {}, {});
    dialog.sourceListProbe = [&](Dialog& probe) {
        if (capture && !splitMode) {
            ::ShowWindow(probe.window, SW_SHOWNORMAL);
            if (!capture(probe.window, L"merge")) {
                failure = L"capture";
                return;
            }
        }
        const auto center = probe.baseWindow;
        const HWND tree = probe.ControlWindow(splitMode ? Sections : Books);
        const HWND close = probe.ControlWindow(IDCANCEL);
        if (!::SendMessageW(probe.window, WM_GETICON, ICON_SMALL, 0) ||
            !::SendMessageW(probe.window, WM_GETICON, ICON_BIG, 0)) {
            failure = L"caption icons";
            return;
        }
        std::vector<int> tooltipControls{AddCurrent, Sections, Preview, AnalyzeButton};
        if (splitMode) tooltipControls.push_back(SplitModeField);
        else tooltipControls.insert(tooltipControls.end(), {MergeLayoutField, RenumberNotes, Advanced, Books});
        for (const int id : tooltipControls) {
            wchar_t text[256]{};
            TOOLINFOW info{};
            info.cbSize = sizeof(info);
            info.hwnd = probe.window;
            info.uId = reinterpret_cast<UINT_PTR>(probe.ControlWindow(id));
            info.lpszText = text;
            if (!::SendMessageW(probe.tooltips, TTM_GETTOOLINFOW, 0, reinterpret_cast<LPARAM>(&info))) {
                failure = L"tooltip missing for control " + std::to_wstring(id);
                return;
            }
        }
        const auto visible = [&](int id) {
            return (::GetWindowLongPtrW(probe.ControlWindow(id), GWL_STYLE) & WS_VISIBLE) != 0;
        };
        if (visible(AdvancedTabs) || visible(Sections) != splitMode) {
            failure = L"initial view";
            return;
        }
        const auto bounds = [](HWND handle) {
            RECT rect{};
            ::GetWindowRect(handle, &rect);
            return rect;
        };
        const auto verifyGeometry = [&](UINT testDpi, LPCWSTR scenario) {
            std::vector<std::pair<HWND, RECT>> rectangles;
            RECT client{};
            ::GetClientRect(probe.window, &client);
            const auto context = L" at " + std::to_wstring(testDpi) + L" DPI (" + scenario + L")";
            const auto describe = [](HWND control, const RECT& rect) {
                wchar_t title[128]{}, className[32]{};
                ::GetWindowTextW(control, title, _countof(title));
                ::GetClassNameW(control, className, _countof(className));
                return std::to_wstring(::GetDlgCtrlID(control)) + L" " + className + L" [" + title +
                    L"] (" + std::to_wstring(rect.left) + L"," + std::to_wstring(rect.top) +
                    L")–(" + std::to_wstring(rect.right) + L"," + std::to_wstring(rect.bottom) + L")";
            };
            for (const auto& widget : probe.widgets) {
                const auto control = widget.handle;
                if (!(::GetWindowLongPtrW(control, GWL_STYLE) & WS_VISIBLE)) continue;
                auto rect = bounds(control);
                ::MapWindowPoints(HWND_DESKTOP, probe.window, reinterpret_cast<POINT*>(&rect), 2);
                if (::IsRectEmpty(&rect) || rect.left < client.left || rect.top < client.top ||
                    rect.right > client.right || rect.bottom > client.bottom) {
                    failure += L" Control outside the client area: " + describe(control, rect) + context;
                    return false;
                }
                for (const auto& other : rectangles) {
                    RECT intersection{};
                    if (::IntersectRect(&intersection, &rect, &other.second)) {
                        failure += L" Controls intersect: " + describe(other.first, other.second) +
                            L" and " + describe(control, rect) + context;
                        return false;
                    }
                }
                rectangles.emplace_back(control, rect);
            }
            return true;
        };
        const auto verifyTabs = [&](bool canRun) {
            std::vector<HWND> expected;
            const HWND run = probe.ControlWindow(RunButton);
            for (const int id : probe.visualOrder) {
                const auto control = probe.ControlWindow(id);
                const auto style = ::GetWindowLongPtrW(control, GWL_STYLE);
                if ((style & WS_VISIBLE) && (style & WS_TABSTOP) && ::IsWindowEnabled(control)) expected.push_back(control);
            }
            if (expected.empty() || expected.back() != close ||
                (std::find(expected.begin(), expected.end(), run) != expected.end()) != canRun) return false;
            HWND next = close;
            HWND previous = expected.front();
            for (size_t index = 0; index < expected.size(); ++index) {
                next = ::GetNextDlgTabItem(probe.window, next, FALSE);
                previous = ::GetNextDlgTabItem(probe.window, previous, TRUE);
                if (next != expected[index] || previous != expected[expected.size() - 1 - index]) return false;
            }
            return true;
        };
        if (!verifyTabs(false) || (splitMode &&
            (::GetWindowLongPtrW(probe.ControlWindow(SplitSizeField), GWL_STYLE) & WS_VISIBLE))) {
            failure = L"initial Tab order";
            return;
        }
        if (!splitMode) {
            for (int index = 1; index <= 128; ++index)
                probe.sources.push_back({L"Book " + std::to_wstring(index) + L".fb2", {}});
            probe.PopulateBooks(127);
            if (probe.SelectedBook() != 127 || ListView_GetItemCount(probe.ControlWindow(Books)) != 128)
                return;
        }
        const auto verifyText = [&](UINT testDpi, LPCWSTR scenario) {
            for (const auto& control : probe.widgets) {
                const auto style = ::GetWindowLongPtrW(control.handle, GWL_STYLE);
                if (!(style & WS_VISIBLE)) continue;
                wchar_t className[16]{}, title[256]{};
                ::GetClassNameW(control.handle, className, _countof(className));
                const bool button = WindowsEqual(className, L"Button");
                if (!button && !WindowsEqual(className, L"Static")) continue;
                if (!::GetWindowTextW(control.handle, title, _countof(title))) continue;
                RECT textRect{}, area{};
                ::GetClientRect(control.handle, &area);
                const auto dc = ::GetDC(control.handle);
                if (!dc) {
                    failure = L"GetDC at " + std::to_wstring(testDpi) + L" DPI: " + title;
                    return false;
                }
                const auto type = style & BS_TYPEMASK;
                const int reservedWidth = button && type == BS_AUTOCHECKBOX ? ::MulDiv(17, testDpi, 96) : 0;
                const bool multiline = button && (style & BS_MULTILINE);
                if (multiline) textRect.right = area.right - reservedWidth;
                const auto previous = ::SelectObject(dc, probe.font);
                ::DrawTextW(dc, title, -1, &textRect, DT_CALCRECT | (multiline ? DT_WORDBREAK : DT_SINGLELINE) |
                    (button ? 0 : DT_NOPREFIX));
                if (previous) ::SelectObject(dc, previous);
                ::ReleaseDC(control.handle, dc);
                if (textRect.right > area.right - reservedWidth || textRect.bottom > area.bottom) {
                    if (!failure.empty()) failure += L" | ";
                    failure += std::wstring(title) + L" at " + std::to_wstring(testDpi) + L" DPI (" + scenario + L")";
                }
            }
            return true;
        };
        struct DisplayCase { UINT dpi; int workWidth; int workHeight; };
        constexpr DisplayCase displays[] = {{96, 1280, 760}, {144, 1920, 1040}, {192, 2560, 1400}};
        for (const auto& display : displays) {
            const UINT testDpi = display.dpi;
            const int width = ::MulDiv(center.right - center.left, testDpi, probe.layoutDpi);
            const int height = ::MulDiv(center.bottom - center.top, testDpi, probe.layoutDpi);
            if (width > display.workWidth || height > display.workHeight) {
                failure = L"minimum " + std::to_wstring(width) + L"x" + std::to_wstring(height) +
                    L" exceeds the work area at " + std::to_wstring(testDpi) + L" DPI";
                return;
            }
            RECT requested{center.left, center.top, center.left + width, center.top + height};
            probe.LayoutForDpi(MAKEWPARAM(testDpi, testDpi), reinterpret_cast<LPARAM>(&requested));
            if (!verifyGeometry(testDpi, L"minimum")) return;
            const auto frame = bounds(probe.window);
            const auto footer = bounds(close);
            const auto outline = bounds(tree);
            if (outline.bottom <= outline.top || footer.top <= outline.bottom ||
                footer.right >= frame.right || footer.bottom >= frame.bottom ||
                !verifyTabs(false)) {
                failure = L"tree, footer or Tab at " + std::to_wstring(testDpi) + L" DPI";
                return;
            }
            if (!verifyText(testDpi, L"main view")) return;
            probe.OnCommand(Advanced);
            for (int page = 0; page < 3; ++page) {
                TabCtrl_SetCurSel(probe.ControlWindow(AdvancedTabs), page);
                probe.LayoutControls();
                if ((!splitMode && visible(Sections) != (page == 0)) ||
                    !verifyGeometry(testDpi, L"advanced tab") || !verifyText(testDpi, L"advanced tab")) return;
            }
            const auto tabs = probe.ControlWindow(AdvancedTabs);
            RECT tabArea{};
            ::GetClientRect(tabs, &tabArea);
            for (int page = 0; page < TabCtrl_GetItemCount(tabs); ++page) {
                RECT item{};
                if (!TabCtrl_GetItemRect(tabs, page, &item) || item.left < 0 || item.right > tabArea.right) {
                    failure += L"Tab title exceeds the available width at " + std::to_wstring(testDpi) + L" DPI";
                    return;
                }
            }
            TabCtrl_SetCurSel(probe.ControlWindow(AdvancedTabs), 0);
            probe.OnCommand(Advanced);
            const auto beforeResize = bounds(probe.window);
            // The test supplies its own display sizes. The CI desktop must not
            // clamp the artificial resize to the runner's actual dimensions.
            const BOOL resized = ::SetWindowPos(probe.window, nullptr, 0, 0,
                beforeResize.right - beforeResize.left + 80, beforeResize.bottom - beforeResize.top + 120,
                SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOSENDCHANGING);
            const auto expanded = bounds(tree);
            if (!resized || expanded.right - expanded.left <= outline.right - outline.left ||
                expanded.bottom - expanded.top <= outline.bottom - outline.top || !verifyTabs(false)) {
                failure += L" resize, tree or Tab after expansion at " + std::to_wstring(testDpi) + L" DPI";
                return;
            }
            if (!verifyGeometry(testDpi, L"expanded")) return;
            if (splitMode) {
                for (const auto mode : {SplitPickMode::Depth, SplitPickMode::Manual, SplitPickMode::Groups, SplitPickMode::BySize}) {
                    ::SendDlgItemMessageW(probe.window, SplitModeField, CB_SETCURSEL, static_cast<WPARAM>(mode), 0);
                    probe.UpdateButtons();
                    if (visible(SplitDepthField) != (mode == SplitPickMode::Depth) ||
                        visible(SplitSizeField) != (mode == SplitPickMode::BySize) ||
                        !verifyGeometry(testDpi, L"split method") || !verifyText(testDpi, L"split method")) return;
                }
                ::SendDlgItemMessageW(probe.window, SplitModeField, CB_SETCURSEL, 0, 0);
                probe.UpdateButtons();
            }
            if (!::SetWindowPos(probe.window, nullptr, 0, 0, display.workWidth, display.workHeight,
                SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOSENDCHANGING) ||
                !verifyGeometry(testDpi, L"full work area")) return;
        }
        passed = failure.empty();
    };
    dialog.Show(owner);
    if (splitMode && capture && !splitXml.empty()) {
        bool captured = false;
        Dialog example(true, {{}, splitXml}, {}, {});
        example.sourceListProbe = [&](Dialog& probe) {
            const auto deadline = ::GetTickCount64() + 15000;
            while (probe.job != Job::None && ::GetTickCount64() < deadline) {
                probe.Poll();
                ::Sleep(10);
            }
            if (!probe.ready) return;
            ::ShowWindow(probe.window, SW_SHOWNORMAL);
            captured = capture(probe.window, L"split");
            probe.OnCommand(Advanced);
            TabCtrl_SetCurSel(probe.ControlWindow(AdvancedTabs), 2);
            probe.EditSplitLinks();
            while (probe.job != Job::None && ::GetTickCount64() < deadline) {
                probe.Poll();
                ::Sleep(10);
            }
            captured = captured && probe.splitLinkInspection.has_value() &&
                capture(probe.window, L"split-links");
        };
        example.Show(owner);
        if (!captured) {
            if (!failure.empty()) failure += L" | ";
            failure += L"split capture";
        }
        passed = passed && captured;
    }
    return passed;
}

bool Dialog::TestMergeLinkReview(HWND owner, const std::wstring& broken, const std::wstring& valid,
    const std::wstring& schemaPath, const DialogCapture& capture)
{
    bool passed = false, presented = false;
    Dialog dialog(false, {}, schemaPath, {});
    dialog.captureMergeLinkReview = [&](HWND hwnd, LPCWSTR name) {
        presented = true;
        return !capture || capture(hwnd, name);
    };
    dialog.sourceListProbe = [&](Dialog& probe) {
        const auto wait = [&] {
            const auto deadline = ::GetTickCount64() + 15000;
            while (probe.job != Job::None && ::GetTickCount64() < deadline) {
                probe.Poll();
                ::Sleep(10);
            }
            return probe.job == Job::None;
        };
        probe.sources = {{broken, {}}, {valid, {}}};
        probe.StartAnalysis();
        if (!wait() || !probe.ready || !probe.CanMerge() || !probe.HasPendingMergeLinks()) return;
        probe.Text(Destination, broken + L".result.fb2");
        if (::IsWindowEnabled(probe.ControlWindow(RunButton)) || !::IsWindowEnabled(probe.ControlWindow(MergeLinks)) ||
            !probe.Plan().empty()) return;
        if (capture) {
            ::ShowWindow(probe.window, SW_SHOWNORMAL);
            if (!capture(probe.window, L"merge-blocked")) return;
        }
        probe.StartMergeLinkReview();
        if (!wait() || !presented || probe.mergeReview.size() != 1 || !probe.Plan().empty()) return;
        const auto& item = probe.mergeReview.front();
        if (item.book != 0 || item.issue.target != L"c0_70" || item.issue.excerpt != L"70") return;
        probe.StartMergeLinkReview(std::make_pair(item.book,
            MergeLinkRepair{item.issue.index, item.issue.originalXml, std::wstring(L"c5_70")}));
        if (!wait() || !probe.summary.error.empty()) return;
        passed = !probe.HasPendingMergeLinks() && ::IsWindowEnabled(probe.ControlWindow(RunButton)) &&
            probe.Plan().size() == 1 && probe.BuildMergePlan().books.front().linkRepairs.size() == 1;
    };
    dialog.Show(owner);
    return passed;
}

bool Dialog::TestFolder(HWND owner, const std::wstring& root, const std::wstring& valid,
    const std::wstring& invalid, const std::wstring& brokenLink, const std::wstring& archive,
    const std::wstring& schemaPath, const DialogCapture& capture)
{
    const auto booksFolder = Join(root, L"Collection");
    const auto damagedFolder = Join(root, L"Damaged");
    const auto repairFolder = Join(root, L"Repair");
    const auto emptyFolder = Join(root, L"Empty");
    std::filesystem::create_directories(Join(booksFolder, L"nested"));
    std::filesystem::create_directories(damagedFolder);
    std::filesystem::create_directories(repairFolder);
    std::filesystem::create_directories(emptyFolder);
    const auto first = Join(booksFolder, L"Book 2.fb2"), second = Join(booksFolder, L"Book 10.fb2");
    const auto archivePath = Join(booksFolder, L"Book 3.fb2.zip");
    const auto brokenInFolder = Join(repairFolder, L"Book 10.fb2");
    if (!::CopyFileW(valid.c_str(), first.c_str(), TRUE) || !::CopyFileW(valid.c_str(), second.c_str(), TRUE) ||
        !::CopyFileW(archive.c_str(), archivePath.c_str(), TRUE) ||
        !::CopyFileW(valid.c_str(), Join(booksFolder, L"nested\\Book 1.fb2").c_str(), TRUE) ||
        !::CopyFileW(valid.c_str(), Join(damagedFolder, L"Book 2.fb2").c_str(), TRUE) ||
        !::CopyFileW(invalid.c_str(), Join(damagedFolder, L"Book 7.fb2").c_str(), TRUE) ||
        !::CopyFileW(invalid.c_str(), Join(damagedFolder, L"Book 10.fb2.zip").c_str(), TRUE) ||
        !::CopyFileW(valid.c_str(), Join(repairFolder, L"Book 2.fb2").c_str(), TRUE) ||
        !::CopyFileW(brokenLink.c_str(), brokenInFolder.c_str(), TRUE)) return false;
    const auto firstRevision = SourceGuard({first, {}}).revision;
    const auto secondRevision = SourceGuard({second, {}}).revision;
    const auto destination = Join(root, L"Collection.fb2");
    bool passed = false;
    Dialog dialog(false, {}, schemaPath, {});
    dialog.sourceListProbe = [&](Dialog& probe) {
        const auto settle = [&] {
            const auto deadline = ::GetTickCount64() + 15000;
            while (probe.job != Job::None && ::GetTickCount64() < deadline) {
                probe.Poll();
                ::Sleep(10);
            }
            return probe.job == Job::None;
        };
        const auto start = [&](const std::wstring& folder) {
            probe.pendingFolder = folder;
            probe.folderReplace = true;
            probe.ScanSourceFolder(folder, false);
            return settle();
        };
        if (!start(emptyFolder) || probe.advanced || !probe.sources.empty()) return;
        if (!start(damagedFolder) || probe.advanced || !probe.HaveSourceErrors() ||
            probe.books.size() != 3 || probe.books[1].error.empty() || probe.books[2].error.empty() ||
            ::IsWindowEnabled(probe.ControlWindow(RunButton))) return;
        if (!start(repairFolder) || probe.advanced || !probe.HasPendingMergeLinks() ||
            ::IsWindowEnabled(probe.ControlWindow(RunButton))) return;
        if (probe.sources.size() != 2 || probe.sources.back().path != brokenInFolder ||
            !::IsWindowEnabled(probe.ControlWindow(FixIssues))) return;
        if (!start(booksFolder) || probe.advanced || probe.sources.size() != 5 ||
            probe.sources.front().path != first || probe.sources.back().path != second ||
            probe.sources[1].path != archivePath || probe.sources[2].path != archivePath || probe.sources[3].path != archivePath ||
            probe.books[1].title != L"Archive first" || probe.books[2].title != L"Archive duplicate" ||
            probe.books[3].title != L"Archive second" ||
            probe.Text(Destination) != destination || probe.Text(ResultTitle) != L"Collection" ||
            !::IsWindowEnabled(probe.ControlWindow(RunButton)) ||
            ::GetFileAttributesW(destination.c_str()) != INVALID_FILE_ATTRIBUTES) return;
        if (capture) {
            ::ShowWindow(probe.window, SW_SHOWNORMAL);
            if (!capture(probe.window, L"merge-folder")) return;
        }
        probe.OnCommand(ToggleBooks);
        if (std::any_of(probe.sources.begin(), probe.sources.end(), [&](const Source& source) {
            return probe.drafts.at(DraftKey(source)).included;
        })) return;
        probe.OnCommand(ToggleBooks);
        if (!probe.Draft(1).included || !probe.Draft(4).included) return;
        const HWND list = probe.ControlWindow(Books);
        RECT row{};
        probe.SelectBook(0);
        if (!ListView_GetItemRect(list, 1, &row, LVIR_BOUNDS)) return;
        POINT point{row.left + 25, row.top + 2};
        ::ClientToScreen(list, &point);
        probe.PrepareBookMenu(point);
        if (probe.SelectedBook() != 1) return;
        const auto keyboardAnchor = probe.PrepareBookMenu({-1, -1});
        POINT expectedAnchor{row.left, row.bottom};
        ::ClientToScreen(list, &expectedAnchor);
        if (probe.SelectedBook() != 1 || keyboardAnchor.x != expectedAnchor.x || keyboardAnchor.y != expectedAnchor.y) return;
        ListView_SetCheckState(list, 1, FALSE);
        if (probe.Draft(1).included) return;
        probe.OnCommand(Advanced);
        if (!probe.advanced || probe.Draft(1).included ||
            !(::GetWindowLongPtrW(probe.ControlWindow(Sections), GWL_STYLE) & WS_VISIBLE)) return;
        if (capture && !capture(probe.window, L"merge-advanced")) return;
        probe.OnCommand(Advanced);
        if (probe.advanced || probe.Draft(1).included || ListView_GetCheckState(probe.ControlWindow(Books), 1)) return;
        ListView_SetCheckState(probe.ControlWindow(Books), 1, TRUE);
        if (!probe.Draft(1).included) return;
        if (!start(booksFolder) || !::CopyFileW(invalid.c_str(), destination.c_str(), TRUE)) return;
        bool existingBlocked = false, originalBlocked = false;
        try { CheckOutputTarget(destination, probe.sources, false); } catch (const Error&) { existingBlocked = true; }
        try { CheckOutputTarget(first, probe.sources, true); } catch (const Error&) { originalBlocked = true; }
        if (!existingBlocked || !originalBlocked || !::DeleteFileW(destination.c_str())) return;
        probe.Text(Destination, first);
        probe.OnCommand(RunButton);
        if (!settle() || !probe.destinationNeedsReview || !probe.published.empty() ||
            !(::GetWindowLongPtrW(probe.ControlWindow(FixIssues), GWL_STYLE) & WS_VISIBLE) ||
            !(::GetWindowLongPtrW(probe.ControlWindow(SaveResultReport), GWL_STYLE) & WS_VISIBLE) ||
            probe.Text(Status).find(L" — ") == std::wstring::npos ||
            !(SourceGuard({first, {}}).revision == firstRevision)) return;
        probe.Text(Destination, destination);
        if (probe.destinationNeedsReview ||
            (::GetWindowLongPtrW(probe.ControlWindow(FixIssues), GWL_STYLE) & WS_VISIBLE)) return;
        // Keep the worker active until the actual Cancel command is dispatched.
        probe.pendingFolder = booksFolder;
        probe.progressNames = {booksFolder};
        probe.phase = Phase::Scan;
        probe.StartJob(Job::FolderScan, [](const Cancel& cancelled) {
            while (!cancelled()) ::Sleep(10);
        });
        const bool progressShown = (::GetWindowLongPtrW(probe.ControlWindow(Progress), GWL_STYLE) & WS_VISIBLE) &&
            probe.Text(Status).find(Tr(L"scanning_folder", L"Scanning folder")) != std::wstring::npos &&
            probe.Text(IDCANCEL) == Tr(L"cancel", L"Cancel");
        probe.OnCommand(IDCANCEL);
        if (!settle() || !progressShown || (::GetWindowLongPtrW(probe.ControlWindow(Progress), GWL_STYLE) & WS_VISIBLE) ||
            ::GetFileAttributesW(destination.c_str()) != INVALID_FILE_ATTRIBUTES || probe.sources.size() != 5) return;
        probe.OnCommand(RunButton);
        if (!settle() || probe.published.size() != 1 || probe.published.front() != destination ||
            probe.report.empty() || !(::GetWindowLongPtrW(probe.ControlWindow(SaveResultReport), GWL_STYLE) & WS_VISIBLE) ||
            probe.Text(Status) != Tr(L"merge_success", L"The collection was created.")) return;
        if (!(::GetWindowLongPtrW(probe.ControlWindow(OpenResultBook), GWL_STYLE) & WS_VISIBLE) ||
            !(::GetWindowLongPtrW(probe.ControlWindow(RevealResult), GWL_STYLE) & WS_VISIBLE) ||
            probe.report.find(first) >= probe.report.find(second) || probe.report.find(archivePath) == std::wstring::npos ||
            probe.report.find(L"books/one.fb2") == std::wstring::npos || probe.report.find(destination) == std::wstring::npos ||
            probe.report.find(Tr(L"report_success", L"Successful")) == std::wstring::npos) return;
        if (capture && !capture(probe.window, L"merge-complete")) return;
        SaveProbeReport(L"merge-success.txt", probe.report);
        const auto merged = Load({destination, {}});
        Validate(merged, schemaPath);
        std::vector<std::wstring> warnings;
        ValidateSemantics(merged, {}, warnings);
        if (Analyze({destination, {}}).title != L"Collection" ||
            !(SourceGuard({first, {}}).revision == firstRevision && SourceGuard({second, {}}).revision == secondRevision)) return;

        const std::wstring xml(static_cast<LPCWSTR>(_bstr_t(Load({valid, {}})->xml)));
        const auto writeNotes = [&](const std::wstring& path, LPCWSTR marker, LPCWSTR title, LPCWSTR language) {
            auto fixture = xml;
            const auto body = fixture.find(L"</body>");
            const auto paragraph = fixture.find(L"<p>Original source file.</p>");
            if (body == std::wstring::npos || paragraph == std::wstring::npos) return false;
            fixture.insert(body + 7, L"<body name='notes'><section id='n_2'><title><p>2</p></title><p>Note</p></section></body>");
            fixture.replace(paragraph, std::wstring_view(L"<p>Original source file.</p>").size(),
                std::wstring(L"<p>Note <a type='note' xmlns:ln='http://www.w3.org/1999/xlink' ln:href='#n_2'>") +
                marker + L"</a>.</p>");
            const auto titleAt = fixture.find(L"<book-title>Fixture</book-title>");
            const auto languageAt = fixture.find(L"<lang>en</lang>");
            if (titleAt == std::wstring::npos || languageAt == std::wstring::npos) return false;
            fixture.replace(languageAt, std::wstring_view(L"<lang>en</lang>").size(), std::wstring(L"<lang>") + language + L"</lang>");
            fixture.replace(titleAt, std::wstring_view(L"<book-title>Fixture</book-title>").size(),
                std::wstring(L"<book-title>") + title + L"</book-title>");
            WriteText(path, fixture, false);
            return true;
        };
        const auto firstNote = Join(root, L"Notes-one.fb2"), secondNote = Join(root, L"Notes-two.fb2");
        const auto failedPath = Join(root, L"Notes-collection.fb2");
        if (!writeNotes(firstNote, L"[2]", L"First source", L"en") ||
            !writeNotes(secondNote, L"editorial note", L"Second source", L"de")) return;
        const auto firstHash = ProbeFileSha256(firstNote), secondHash = ProbeFileSha256(secondNote);
        if (firstHash.IsEmpty() || secondHash.IsEmpty()) return;
        probe.sources = {{firstNote, {}}, {secondNote, {}}};
        probe.ResetAnalysis(0);
        probe.StartAnalysis();
        if (!settle() || !probe.CanMerge()) return;
        probe.SelectBook(1);
        probe.UpdateButtons();
        probe.OnCommand(UseMetadata);
        if (probe.metadata != 1) return;
        probe.Text(ResultTitle, L"Retry collection");
        probe.Text(Destination, failedPath);
        ::CheckDlgButton(probe.window, RenumberNotes, BST_CHECKED);
        probe.OnCommand(RunButton);
        if (!settle() || !probe.noteRetryAvailable || !probe.published.empty() ||
            probe.report.find(L"#fb2_2_n_2") == std::wstring::npos ||
            probe.report.find(Tr(L"report_error_source", L"Source of the error") + L": " + secondNote) == std::wstring::npos ||
            probe.report.find(L"1. Retry collection — " + Tr(L"error", L"Error") + L" · " +
                Tr(L"report_not_created", L"Not created") + L"\r\n    " + failedPath) == std::wstring::npos ||
            ::GetFileAttributesW(failedPath.c_str()) != INVALID_FILE_ATTRIBUTES ||
            !(::GetWindowLongPtrW(probe.ControlWindow(SaveResultReport), GWL_STYLE) & WS_VISIBLE) ||
            !(::GetWindowLongPtrW(probe.ControlWindow(ShowDiagnostics), GWL_STYLE) & WS_VISIBLE) ||
            (::GetWindowLongPtrW(probe.ControlWindow(OpenResultBook), GWL_STYLE) & WS_VISIBLE)) return;
        SaveProbeReport(L"merge-note-error.txt", probe.report);
        if (capture && !capture(probe.window, L"merge-error")) return;

        const auto retry = [&] {
            ::SendMessageW(probe.window, WM_COMMAND, MAKEWPARAM(RetryNotes, BN_CLICKED),
                reinterpret_cast<LPARAM>(probe.ControlWindow(RetryNotes)));
        };
        const auto failureReport = probe.report;
        if (!AnswerProbeDialog(probe.window, IDNO, retry) || probe.job != Job::None ||
            !probe.noteRetryAvailable || ::IsDlgButtonChecked(probe.window, RenumberNotes) != BST_CHECKED ||
            probe.report != failureReport || !probe.published.empty() ||
            ::GetFileAttributesW(failedPath.c_str()) != INVALID_FILE_ATTRIBUTES) return;
        if (!AnswerProbeDialog(probe.window, IDYES, retry) || !settle() ||
            probe.published != std::vector<std::wstring>{failedPath} || probe.Text(Destination) != failedPath ||
            probe.noteRetryAvailable || ::IsDlgButtonChecked(probe.window, RenumberNotes) != BST_UNCHECKED ||
            probe.metadata != 1 || probe.report.find(Tr(L"report_success", L"Successful")) == std::wstring::npos) return;

        const auto retryBook = Load({failedPath, {}});
        Validate(retryBook, schemaPath);
        warnings.clear();
        ValidateSemantics(retryBook, {}, warnings);
        retryBook->setProperty(L"SelectionNamespaces",
            L"xmlns:f='http://www.gribuser.ru/xml/fictionbook/2.0' xmlns:l='http://www.w3.org/1999/xlink'");
        const auto has = [&](LPCWSTR xpath) { return retryBook->selectNodes(xpath)->length == 1; };
        if (!has(L"/f:FictionBook/f:description/f:title-info[f:book-title='Retry collection'][f:lang='de']") ||
            !has(L"/f:FictionBook/f:body[1]/f:section[1][f:title='First source']//f:a[@l:href='#n_2'][.='[2]']") ||
            !has(L"/f:FictionBook/f:body[1]/f:section[2][f:title='Second source']//f:a[@l:href='#fb2_2_n_2'][.='editorial note']") ||
            !has(L"/f:FictionBook/f:body[@name='notes']/f:section[@id='n_2'][f:title='2']") ||
            !has(L"/f:FictionBook/f:body[@name='notes']/f:section[@id='fb2_2_n_2'][f:title='2']") ||
            ProbeFileSha256(firstNote) != firstHash || ProbeFileSha256(secondNote) != secondHash) return;
        SaveProbeReport(L"merge-note-retry-success.txt", probe.report);
        passed = !capture || capture(probe.window, L"merge-retry-complete");
    };
    dialog.Show(owner);
    if (!dialog.probeError.empty()) throw Error{L"Folder merge runtime probe: " + dialog.probeError};
    return passed;
}

bool Dialog::TestSourceList(HWND owner, const std::wstring& folder, const std::wstring& invalid, const DialogCapture& capture)
{
    bool passed = false;
    Dialog dialog(false, {}, {}, folder);
    dialog.sourceListProbe = [&](Dialog& probe) {
        const auto showsBibliography = [&](SourceMetadataMode mode, size_t works, size_t authors) {
            SourceMetadataSummary expected;
            expected.mode = mode;
            expected.books = works;
            expected.authors = authors;
            return probe.Text(Preview).find(SourceMetadataText(expected)) != std::wstring::npos;
        };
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
        if (!settle() || probe.books.size() != 1 || probe.books.front().title != L"Second" ||
            !showsBibliography(SourceMetadataMode::None, 1, 1)) return;
        probe.ScanSourceFolder(folder, true);
        if (!settle() || probe.books.size() != 2 || probe.books.back().title != L"First" ||
            probe.books.back().series != L"Example" || probe.books.back().seriesNumber != L"2" ||
            !showsBibliography(SourceMetadataMode::None, 2, 2)) return;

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
        probe.OnCommand(Advanced);
        const auto tree = probe.ControlWindow(Sections);
        TreeView_SelectItem(tree, probe.outlineBooks[2]);
        probe.OnCommand(ToggleOutline);
        if (!::IsWindowEnabled(probe.ControlWindow(RunButton)) || probe.BuildMergePlan().books.size() != 2) return;
        probe.OnCommand(ToggleOutline);
        if (::IsWindowEnabled(probe.ControlWindow(RunButton))) return;
        probe.OnCommand(Remove);
        if (probe.books.size() != 2 || !::IsWindowEnabled(probe.ControlWindow(RunButton))) return;
        RECT beforeTree{}, afterTree{}, frame{};
        ::GetClientRect(tree, &beforeTree);
        ::GetWindowRect(probe.window, &frame);
        ::SetWindowPos(probe.window, nullptr, 0, 0, frame.right - frame.left + 80, frame.bottom - frame.top + 120,
            SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        ::GetClientRect(tree, &afterTree);
        if (afterTree.right <= beforeTree.right || afterTree.bottom <= beforeTree.bottom) return;

        const auto dragBefore = [&](HTREEITEM from, HTREEITEM target) {
            TreeView_EnsureVisible(tree, target);
            RECT row{};
            if (!TreeView_GetItemRect(tree, target, &row, TRUE)) return false;
            POINT point{row.left + 1, row.top + 1};
            ::MapWindowPoints(tree, probe.window, &point, 1);
            NMTREEVIEWW notification{};
            notification.hdr.idFrom = Sections;
            notification.hdr.code = TVN_BEGINDRAGW;
            notification.itemNew.hItem = from;
            probe.OutlineNotify(notification.hdr);
            if (!probe.draggedOutline) return false;
            probe.TrackOutlineDrag(point, true);
            return true;
        };
        auto first = TreeView_GetChild(tree, probe.outlineBooks[1]);
        auto second = TreeView_GetNextSibling(tree, first);
        if (!first || !second || !dragBefore(second, first) ||
            probe.BuildMergePlan().books[1].sections != std::vector<size_t>{1, 2, 3, 0}) return;
        first = TreeView_GetChild(tree, probe.outlineBooks[1]);
        second = TreeView_GetNextSibling(tree, first);
        if (!dragBefore(TreeView_GetChild(tree, first), second) ||
            probe.BuildMergePlan().books[1].sections != std::vector<size_t>{1, 2, 3, 0}) return;
        if (!dragBefore(second, first) ||
            probe.BuildMergePlan().books[1].sections != std::vector<size_t>{0, 1, 2, 3}) return;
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
        if (!probe.CanEditMetadata() || !MetadataEditor::Test(probe.window, {&probe.books[0], &probe.books[1]}, capture)) return;
        Profile portable;
        portable.mergeLayout = MergeLayout::DirectSections;
        portable.metadata.annotation = AnnotationMode::Combined;
        portable.metadata.sourceBooks = SourceMetadataMode::Detailed;
        portable.metadata.edits[static_cast<size_t>(MetadataField::Title)] = L"Profile title";
        portable.metadata.edits[static_cast<size_t>(MetadataField::Authors)] =
            L"<author><nickname>Profile author &amp; editor</nickname></author>";
        portable.mergeCover = CoverMode::OtherBook;
        portable.otherCovers = OtherCoverMode::DropUnused;
        portable.styles = StylesheetPolicy::OtherBook;
        portable.deduplicate = true;
        portable.sort = BookSort::SeriesNumber;
        probe.ApplyProfile(portable);
        probe.SaveNamedProfile(L"Portable");
        probe.ApplyProfile(Profile{});
        probe.Text(ProfileName, L"Portable");
        probe.LoadNamedProfile();
        const auto restored = probe.CaptureProfile(L"Portable");
        const auto cover = probe.ResultCoverOptions();
        const auto style = probe.ResultStylesheetOptions();
        if (restored.mergeLayout != portable.mergeLayout || restored.sort != portable.sort ||
            restored.metadata.annotation != AnnotationMode::Combined ||
            restored.metadata.edits[static_cast<size_t>(MetadataField::Authors)] !=
                portable.metadata.edits[static_cast<size_t>(MetadataField::Authors)] ||
            probe.Text(ResultTitle) != L"Profile title" ||
            cover.mode != CoverMode::OtherBook || cover.otherCovers != OtherCoverMode::DropUnused ||
            style.policy != StylesheetPolicy::OtherBook || style.source == NoSection || style.source == probe.metadata ||
            !restored.deduplicate || !showsBibliography(SourceMetadataMode::Detailed, 2, 2)) return;
        const auto bibliography = PreviewSourceMetadata({&probe.books[0], &probe.books[1]}, SourceMetadataMode::Detailed);
        if (bibliography.warnings.empty() || probe.Text(Preview).find(bibliography.warnings.front()) == std::wstring::npos) return;
        TreeView_SelectItem(tree, probe.outlineBooks[1]);
        probe.OnCommand(ToggleOutline);
        if (!showsBibliography(SourceMetadataMode::Detailed, 1, 1)) return;
        probe.OnCommand(ToggleOutline);
        if (!showsBibliography(SourceMetadataMode::Detailed, 2, 2)) return;
        probe.OnCommand(ClearBooks);
        passed = probe.sources.empty() && probe.books.empty() &&
            ListView_GetItemCount(probe.ControlWindow(Books)) == 0;
    };
    dialog.Show(owner);
    return passed;
}

bool Dialog::TestSplitSelection(HWND owner, const std::wstring& sourceXml, const std::wstring& schemaPath,
    const std::wstring& testSettings)
{
    const auto created = ::SHCreateDirectoryExW(nullptr, testSettings.c_str(), nullptr);
    if (created != ERROR_SUCCESS && created != ERROR_ALREADY_EXISTS) throw _com_error(HRESULT_FROM_WIN32(created));
    const auto file = Join(testSettings, L"Fb2OperationsProfiles.json");
    WriteText(file, LR"({"schemaVersion":1,"profiles":[{"name":"Legacy","mode":"split","folder":"","pattern":"{n}_{title}","links":"relative"}]})", false);
    bool passed = false;
    Dialog dialog(true, {{}, sourceXml}, schemaPath, testSettings);
    dialog.sourceListProbe = [&](Dialog& probe) {
        const auto wait = [&] {
            const auto deadline = ::GetTickCount64() + 15000;
            while (probe.job != Job::None && ::GetTickCount64() < deadline)
            {
                probe.Poll();
                ::Sleep(10);
            }
            return probe.job == Job::None;
        };
        if (!wait()) return;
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
        probe.CheckSplitParts();
        if (!wait() || !probe.HaveSplitPartErrors() || ::IsWindowEnabled(probe.ControlWindow(RunButton)) ||
            !(::GetWindowLongPtrW(probe.ControlWindow(FixIssues), GWL_STYLE) & WS_VISIBLE)) return;
        probe.OnCommand(RunButton);
        if (probe.job != Job::None) return;
        probe.AdjustPartLinks(SplitLinkAction::Exclude);
        if (!wait() || probe.adjustedLinks.excluded.size() != 1 || probe.Plan().size() != 2 ||
            probe.SplitDiagnostics().find(probe.adjustedLinks.excluded.front()) == std::wstring::npos ||
            probe.Text(Preview).find(probe.adjustedLinks.excluded.front()) != std::wstring::npos ||
            ::IsWindowEnabled(probe.ControlWindow(RunButton))) return;
        const auto confirmLinks = [&] { probe.OnCommand(LinkConfirm); };
        if (!AnswerProbeDialog(probe.window, IDCANCEL, confirmLinks) ||
            probe.adjustedLinks.excluded.size() != 1 || probe.Plan().size() != 2) return;
        if (!AnswerProbeDialog(probe.window, IDYES, confirmLinks) ||
            probe.excludedOutputs.size() != 1 || probe.excludedOutputs.front().first != 1 || probe.Plan().size() != 1) return;
        const auto exclusionFolder = Join(testSettings, L"exclusion");
        std::filesystem::create_directory(exclusionFolder);
        probe.Text(Destination, exclusionFolder);
        probe.OnCommand(RunButton);
        if (!wait() || probe.published.size() != 1 || probe.report.find(Tr(L"report_success", L"Successful")) == std::wstring::npos ||
            probe.report.find(L"1. " + probe.reportOutputs.front().splitSelection.title + L" — " + Tr(L"report_created", L"Created")) == std::wstring::npos ||
            probe.report.find(L"2. " + byDepth.back().splitSelection.title + L" — " + Tr(L"report_skipped", L"Skipped")) == std::wstring::npos ||
            probe.report.find(Join(exclusionFolder, Leaf(byDepth.back().path))) == std::wstring::npos ||
            probe.report.find(Tr(L"split_links_exclude", L"Exclude parts with conflicting links"), probe.report.find(L"2. ")) == std::wstring::npos) return;
        SaveProbeReport(L"split-exclusion.txt", probe.report);
        probe.splitGroups.clear();
        probe.SelectSplitLinkPolicy(ProfileLinks::Strict);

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
        const auto firstGroup = probe.ChangeSplitGroup(AddGroup, {}, NoSection, L"Nested group");
        const auto secondGroup = probe.ChangeSplitGroup(AddGroup, {}, NoSection, L"Second group");
        if (!probe.SetSplitGroup(2, firstGroup.group) || !probe.SetSplitGroup(3, firstGroup.group) ||
            probe.SetSplitGroup(1, secondGroup.group)) return;
        if (probe.Plan().size() != 1) return;

        auto moved = probe.ChangeSplitGroup(AssignGroup, {0, 3}, secondGroup.group, {});
        if (probe.Plan().size() != 2 || probe.GroupOf(3) != secondGroup.group) return;
        auto active = probe.ChangeSplitGroup(GroupUp, {0, NoSection, moved.group}, NoSection, {});
        auto plan = probe.Plan();
        if (plan[0].path.find(L"Second group") == std::wstring::npos ||
            plan[0].splitSelection.sections != std::vector<size_t>{3}) return;
        active = probe.ChangeSplitGroup(RenameGroup, active, NoSection, L"Renamed group");
        active = probe.ChangeSplitGroup(CombineGroups, active, 1, {});
        plan = probe.Plan();
        if (plan.size() != 1 || plan[0].splitSelection.title != L"Renamed group" ||
            plan[0].splitSelection.sections != std::vector<size_t>{2, 3}) return;

        moved = probe.ChangeSplitGroup(DivideGroup, {0, 3, active.group}, NoSection, L"New part");
        probe.PopulateSplitOutline(moved);
        const auto selection = probe.SelectedOutline();
        plan = probe.Plan();
        if (plan.size() != 2 || plan[0].splitSelection.sections != std::vector<size_t>{2} ||
            plan[1].splitSelection.sections != std::vector<size_t>{3} ||
            plan[1].splitSelection.title != L"New part" || selection.section != 3 || selection.group != moved.group) return;
        probe.OnCommand(CheckParts);
        if (!wait() || probe.checkedParts.size() != 2 || !probe.checkedParts[0].error.empty() ||
            probe.checkedParts[1].error.find(L"#one") == std::wstring::npos ||
            probe.SplitDiagnostics().find(L"#one") == std::wstring::npos ||
            probe.Text(Preview).find(L"#one") != std::wstring::npos) return;
        probe.AdjustPartLinks(SplitLinkAction::Unlink);
        if (!wait() || probe.adjustedLinks.removals.size() != 1 ||
            !probe.Plan()[1].splitSelection.unlink.empty() ||
            ::IsWindowEnabled(probe.ControlWindow(RunButton))) return;
        if (!AnswerProbeDialog(probe.window, IDCANCEL, confirmLinks) ||
            probe.adjustedLinks.removals.size() != 1 || !probe.Plan()[1].splitSelection.unlink.empty()) return;
        if (!AnswerProbeDialog(probe.window, IDYES, confirmLinks)) return;
        if (probe.Plan()[1].splitSelection.unlink.size() != 1) return;
        probe.OnCommand(CheckParts);
        if (!wait() || probe.checkedParts.size() != 2 || !probe.checkedParts[1].error.empty() ||
            probe.checkedParts[1].warnings.empty()) return;
        probe.ChangeSplitGroup(UnassignGroup, moved, NoSection, {});
        probe.ChangeSplitGroup(DeleteGroup, {0, NoSection, moved.group}, NoSection, {});
        if (probe.splitGroups.size() != 1 || probe.Plan().size() != 1 || probe.GroupOf(3) != NoSection) return;
        probe.PopulateSplitOutline();
        if (!probe.checkedParts.empty() || !probe.approvedUnlinks.empty()) return;
        probe.SelectSplitLinkPolicy(ProfileLinks::Strict);
        probe.OnCommand(CheckParts);
        if (!wait() || probe.checkedParts.size() != 1) return;
        const auto& checked = probe.checkedParts.front();
        const auto preview = probe.Text(Preview);
        if (!(checked.error.empty() && checked.sections == 1 && checked.notes != 0 &&
            checked.images != 0 && checked.bytes > 0 &&
            preview.find(L"Renamed group.fb2") != std::wstring::npos &&
            preview.find(probe.books.front().outline[2].title) != std::wstring::npos &&
            preview.find(std::to_wstring(checked.bytes)) != std::wstring::npos)) return;

        choose(SplitModeField, static_cast<WPARAM>(SplitPickMode::BySize));
        probe.Text(SplitSizeField, L"0");
        if (::IsWindowEnabled(probe.ControlWindow(CheckParts)) || !probe.Plan().empty()) return;
        probe.Text(SplitSizeField, L"1");
        if (!::IsWindowEnabled(probe.ControlWindow(CheckParts))) return;
        probe.OnCommand(CheckParts);
        if (!wait()) return;
        plan = probe.Plan();
        if (plan.size() != 1 || plan[0].splitSelection.sections != std::vector<size_t>{0, 1} ||
            !plan[0].estimatedBytes || plan[0].exceedsTarget ||
            probe.Text(Preview).find(std::to_wstring(plan[0].estimatedBytes)) == std::wstring::npos) return;
        probe.Text(SplitSizeField, L"2");
        if (!probe.Plan().empty() || ::IsWindowEnabled(probe.ControlWindow(RunButton))) return;

        choose(SplitModeField, static_cast<WPARAM>(SplitPickMode::Top));
        choose(Template, 1);
        choose(SplitTitlePattern, 2);
        choose(SplitCoverField, 1);
        plan = probe.Plan();
        if (plan.size() != 2 || plan[0].splitSelection.title != L"First — Chapter one" ||
            Leaf(plan[0].path) != L"01_First — Chapter one.fb2" ||
            !plan[0].splitSelection.keepCover || plan[1].splitSelection.keepCover) return;

        probe.SetSplitPattern(SplitTitlePattern, L"{book-title} / {part}");
        probe.SetSplitPattern(Template, L"{author}_{title}.fb2");
        probe.OnCommand(MAKEWPARAM(Template, CBN_EDITCHANGE));
        plan = probe.Plan();
        if (!(plan.size() == 2 && plan[1].splitSelection.title == L"First / 2" &&
            Leaf(plan[1].path) == L"Alice Smith_First _ 2.fb2" &&
            probe.Text(Preview).find(L"First / 2") != std::wstring::npos)) return;
        if (!probe.profilesValid || probe.profiles.size() != 1 || probe.profiles.front().links != ProfileLinks::Strict) return;
        probe.confirmOverwrite = false;
        probe.profileLinks = ProfileLinks::ReviewRemovals;
        probe.SaveNamedProfile(L"Current", true);
        std::vector<Profile> saved;
        std::wstring revision;
        if (!ReadProfiles(file, saved, revision) || saved.size() != 2 || saved[0].links != ProfileLinks::Strict ||
            saved[0].pattern != L"{n}_{title}" || revision.find(L"\"schemaVersion\":2") == std::wstring::npos) return;
        probe.EditSavedProfile(L"Current", L"Copy", true);
        probe.EditSavedProfile(L"Current", L"Renamed", false);
        probe.EditSavedProfile(L"Copy", L"", false);
        probe.Text(ProfileName, L"Legacy");
        probe.LoadNamedProfile();
        if (probe.profileLinks != ProfileLinks::Strict || !probe.confirmOverwrite ||
            probe.PatternText(Template) != L"{n}_{title}") return;
        probe.Text(ProfileName, L"Renamed");
        probe.LoadNamedProfile();
        plan = probe.Plan();
        if (plan.size() != 2 || probe.confirmOverwrite || probe.CurrentSplitCover() != SplitCoverMode::FirstPart ||
            Leaf(plan[1].path) != L"Alice Smith_First _ 2.fb2" || probe.profiles.size() != 2 ||
            probe.profileLinks != ProfileLinks::ReviewRemovals || !probe.pendingProfileLinks ||
            !plan[1].splitSelection.unlink.empty()) return;
        Profile defaults;
        defaults.split = true;
        probe.ApplyProfile(defaults);
        if (!probe.confirmOverwrite || probe.profileLinks != ProfileLinks::Strict || probe.pendingProfileLinks ||
            probe.PatternText(Template) != kDefaultPattern || probe.profiles.size() != 2) return;
        auto concurrent = probe.profiles;
        concurrent.front().name = L"Other window changed this profile";
        const auto concurrentDocument = SerializeProfiles(concurrent);
        WriteText(file, concurrentDocument, true);
        bool savedOverConcurrent = true;
        try { probe.SaveNamedProfile(L"Stale"); }
        catch (const Error&) { savedOverConcurrent = false; }
        if (savedOverConcurrent || !ReadProfiles(file, saved, revision) || revision != concurrentDocument) return;
        probe.Text(Destination, testSettings);
        probe.OnCommand(RunButton);
        if (!wait() || probe.published.size() != 2 || probe.report.find(Tr(L"report_success", L"Successful")) == std::wstring::npos ||
            probe.report.find(Tr(L"unsaved_book", L"Current unsaved book")) == std::wstring::npos ||
            probe.report.find(Tr(L"snapshot_unsaved", L"Unsaved editor snapshot")) == std::wstring::npos ||
            probe.report.find(probe.published[1]) == std::wstring::npos) return;
        SaveProbeReport(L"split-success.txt", probe.report);

        // Only the second active output was published. An exclusion occupied the middle slot.
        const auto original = Join(testSettings, L"snapshot-original.fb2");
        const auto actualOutput = Join(testSettings, L"partial-second.fb2");
        const auto pendingOutput = Join(testSettings, L"pending-test.fb2");
        WriteText(original, sourceXml, false);
        probe.sources.front().path = original;
        probe.sources.front().unsavedSnapshot = true;
        probe.reportOutputs[0].path = pendingOutput;
        probe.reportOutputs[1].path = actualOutput;
        auto skipped = probe.reportOutputs.front();
        skipped.path = L"skipped-middle.fb2";
        skipped.splitSelection.title = L"Skipped middle";
        probe.excludedOutputs = {{1, std::move(skipped)}};
        probe.progressNames = {Leaf(pendingOutput), Leaf(actualOutput)};
        probe.StartJob(Job::Export, [&](const Cancel& cancel) {
            auto part = Split(probe.sources.front(), probe.reportOutputs.back().splitSelection, cancel);
            WriteOutput(part, actualOutput, probe.sources, schemaPath, false, cancel);
            probe.summary.prepared = 1;
            probe.summary.preparedSections = part.sectionCount;
            probe.summary.preparedNotes = part.noteCount;
            probe.summary.preparedImages = part.imageCount;
            probe.summary.Saved(part, Join(testSettings, L".\\PARTIAL-SECOND.FB2"));
            probe.cancelled = true;
        });
        if (!wait()) return;
        const auto row = [&](LPCWSTR prefix, const std::wstring& title, const std::wstring& status, const std::wstring& path) {
            return probe.report.find(std::wstring(prefix) + title + L" — " + status + L"\r\n    " + path + L"\r\n");
        };
        const auto pendingRow = row(L"1. ", probe.reportOutputs.front().splitSelection.title,
            Tr(L"report_not_created", L"Not created"), pendingOutput);
        const auto skippedRow = row(L"2. ", L"Skipped middle", Tr(L"report_skipped", L"Skipped"),
            Join(testSettings, L"skipped-middle.fb2"));
        const auto createdRow = row(L"3. ", probe.reportOutputs.back().splitSelection.title,
            Tr(L"report_created", L"Created"), actualOutput);
        passed = probe.ExistingResults().size() == 1 && pendingRow < skippedRow && skippedRow < createdRow &&
            probe.report.find(original) != std::wstring::npos &&
            probe.report.find(Tr(L"snapshot_unsaved", L"Unsaved editor snapshot")) != std::wstring::npos &&
            probe.report.find(Tr(L"report_partial", L"Partially completed")) != std::wstring::npos &&
            createdRow < probe.report.find(Tr(L"cancelled", L"Operation cancelled.")) &&
            (::GetWindowLongPtrW(probe.ControlWindow(OpenResultBook), GWL_STYLE) & WS_VISIBLE) &&
            (::GetWindowLongPtrW(probe.ControlWindow(SaveResultReport), GWL_STYLE) & WS_VISIBLE);
        if (!passed) return;
        SaveProbeReport(L"split-partial-cancelled.txt", probe.report);
        probe.excludedOutputs.clear();
        probe.reportOutputs.pop_back();
        probe.progressNames.pop_back();
        probe.StartJob(Job::Export, [&](const Cancel&) { probe.cancelled = true; });
        if (!wait()) { passed = false; return; }
        passed = probe.published.empty() && probe.report.find(Tr(L"report_cancelled", L"Cancelled")) != std::wstring::npos &&
            probe.report.find(pendingOutput) != std::wstring::npos &&
            !(::GetWindowLongPtrW(probe.ControlWindow(OpenResultBook), GWL_STYLE) & WS_VISIBLE);
        if (passed) SaveProbeReport(L"split-cancelled.txt", probe.report);
        probe.SetSplitPattern(Template, L"Saved-{n}-{title}.fb2");
        probe.OnCommand(MAKEWPARAM(Template, CBN_EDITCHANGE));
        probe.SetSplitPattern(SplitTitlePattern, L"Saved title {part}");
        probe.OnCommand(MAKEWPARAM(SplitTitlePattern, CBN_EDITCHANGE));
        probe.SaveSplitPatterns();
    };
    dialog.Show(owner);
    return passed;
}

bool Dialog::TestSplitHistory(HWND owner, const std::wstring& testSettings)
{
    bool restored = false;
    Dialog reopened(true, {}, {}, testSettings);
    reopened.sourceListProbe = [&](Dialog& probe) {
        const auto chooseSaved = [&](int id, LPCWSTR expected) {
            const auto row = ::SendDlgItemMessageW(probe.window, id, CB_FINDSTRINGEXACT, static_cast<WPARAM>(-1),
                reinterpret_cast<LPARAM>(expected));
            if (row == CB_ERR) return false;
            ::SendDlgItemMessageW(probe.window, id, CB_SETCURSEL, row, 0);
            return probe.PatternText(id) == expected;
        };
        if (probe.PatternText(Template) != kDefaultPattern ||
            !chooseSaved(Template, L"Saved-{n}-{title}.fb2") ||
            !chooseSaved(SplitTitlePattern, L"Saved title {part}")) return;
        probe.Text(ProfileName, L"Renamed");
        probe.LoadNamedProfile();
        restored = probe.PatternText(Template) == L"{author}_{title}.fb2" &&
            probe.PatternText(SplitTitlePattern) == L"{book-title} / {part}";
    };
    reopened.Show(owner);
    return restored;
}
}

bool TryRunBatchCommandLine(int& exitCode)
{
    int count = 0;
    const std::unique_ptr<LPWSTR, decltype(&::LocalFree)> args(::CommandLineToArgvW(::GetCommandLineW(), &count), ::LocalFree);
    if (count < 2 || !args || std::wstring_view(args.get()[1]) != L"--fb2-batch") return false;

    exitCode = 2;
    std::atomic_bool cancelled{false};
    try {
        if (count != 9) throw Error{L"Invalid FB2 batch arguments."};
        const auto values = args.get();
        const std::unique_ptr<void, decltype(&::CloseHandle)> stop(::OpenEventW(SYNCHRONIZE, FALSE, values[8]), ::CloseHandle);
        if (!stop) throw Error{L"Could not open the FB2 batch cancellation event."};
        const std::wstring_view groupingName(values[4]), action(values[7]);
        const bool split = groupingName == L"split";
        if (!split && groupingName != L"folders" && groupingName != L"series")
            throw Error{L"Specify folders, series or split grouping."};
        if (action != L"preview" && action != L"run") throw Error{L"Specify preview or run."};
        if (!std::filesystem::is_directory(values[5]) || !std::filesystem::is_directory(values[6]))
            throw Error{L"The source and destination must be existing directories."};
        const auto schema = Join(Parent(U::GetModulePath().GetString()), L"FictionBook.xsd");
        if (!std::filesystem::is_regular_file(schema)) throw Error{L"FictionBook.xsd is missing beside FBE.exe."};
        std::vector<Profile> profiles;
        std::wstring revision;
        if (!std::filesystem::is_regular_file(values[2]) || !ReadProfiles(values[2], profiles, revision))
            throw Error{L"The FB2 operations profiles file could not be read or has an unsupported format."};
        const auto& profile = BatchProfile(profiles, values[3], split);
        const auto grouping = split ? BatchGrouping::Separate :
            groupingName == L"series" ? BatchGrouping::Series : BatchGrouping::Folder;
        const auto com = ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        if (FAILED(com)) throw _com_error(com);
        struct ComScope { ~ComScope() { ::CoUninitialize(); } } comScope;
        exitCode = 1;
        const Cancel cancel = [&] {
            if (::WaitForSingleObject(stop.get(), 0) == WAIT_OBJECT_0) cancelled = true;
            return cancelled.load();
        };
        const OperationProgress progress = [](Phase) {};
        BatchRoots roots;
        auto jobs = PlanBatch(values[5], values[6], schema, profile, grouping, cancel, cancelled, progress, &roots);
        if (cancel()) throw Error{Tr(L"cancelled", L"Operation cancelled.")};
        if (jobs.empty()) throw Error{L"No FB2 batch jobs were found."};
        const bool publish = action == L"run";
        if (publish) {
            try { RunBatchJobs(roots, jobs, schema, split, cancel, cancelled, progress, [](size_t) {}, [] {}); }
            catch (const BatchDirectoryError& error) {
                exitCode = BatchDirectoryExitCode(jobs);
                if (exitCode == 1) WriteBatchMessage(STD_OUTPUT_HANDLE, BatchReport(jobs));
                WriteBatchMessage(STD_ERROR_HANDLE, error.message + L"\r\n");
                return true;
            }
        }
        if (!WriteBatchMessage(STD_OUTPUT_HANDLE, BatchReport(jobs))) throw Error{L"Could not write the FB2 batch report."};
        const auto expected = publish ? BatchStatus::Done : BatchStatus::Ready;
        if (std::all_of(jobs.begin(), jobs.end(), [expected](const BatchJob& entry) { return entry.status == expected; }))
            exitCode = 0;
    } catch (const BatchDirectoryError& error) {
        exitCode = 2;
        WriteBatchMessage(STD_ERROR_HANDLE, error.message + L"\r\n");
    } catch (const Error& error) {
        WriteBatchMessage(STD_ERROR_HANDLE, error.message + L"\r\n");
    } catch (const _com_error& error) {
        WriteBatchMessage(STD_ERROR_HANDLE, ComError(error) + L"\r\n");
    } catch (const std::exception&) {
        WriteBatchMessage(STD_ERROR_HANDLE, L"The FB2 batch operation could not be completed.\r\n");
    }
    if (exitCode == 1 && cancelled) exitCode = 3;
    return true;
}

std::wstring ShowDialog(HWND owner, bool split, const std::wstring& snapshotXml,
    const std::wstring& snapshotPath, bool unsavedSnapshot, const std::wstring& snapshotArchiveMember,
    const std::wstring& schemaPath, const std::wstring& settingsDir)
{
    Dialog dialog(split, {snapshotPath, snapshotXml, {}, unsavedSnapshot, snapshotArchiveMember}, schemaPath, settingsDir);
    return dialog.Show(owner);
}

bool TestDialogLayout(HWND owner, bool split, std::wstring& failure, const DialogCapture& capture,
    const std::wstring& splitXml)
{
    return Dialog::TestLayout(owner, split, failure, capture, splitXml);
}

bool TestMergeLinkReviewDialog(HWND owner, const std::wstring& broken, const std::wstring& valid,
    const std::wstring& schema, const DialogCapture& capture)
{
    return Dialog::TestMergeLinkReview(owner, broken, valid, schema, capture);
}

bool TestBatchDirectoryChanges(const std::wstring& folder, const std::wstring& schemaPath)
{
    const auto source = Join(folder, L"source");
    const auto original = Join(folder, L"original");
    const auto alternate = Join(folder, L"alternate");
    const auto move = [](const std::wstring& from, const std::wstring& to) {
        if (!::MoveFileExW(from.c_str(), to.c_str(), 0))
            throw _com_error(HRESULT_FROM_WIN32(::GetLastError()));
    };
    const auto swapLink = [&](const std::wstring& path) {
        move(path, path + L"-old");
        move(path + L"-next", path);
    };
    const std::atomic_bool noCancellation{false};
    const Cancel keepRunning = [] { return false; };
    const auto noProgress = [](Phase) {};
    Profile profile;
    profile.split = true;
    const auto preview = [&](const std::wstring& input, const std::wstring& output, BatchRoots& roots, const wchar_t* label) {
        profile.pattern = std::wstring(label) + L"-{n}";
        auto jobs = PlanBatch(input, output, schemaPath, profile, BatchGrouping::Separate, keepRunning,
            noCancellation, noProgress, &roots);
        if (jobs.size() != 2 || !std::all_of(jobs.begin(), jobs.end(), [](const BatchJob& entry) {
            return entry.status == BatchStatus::Ready && entry.outputs.size() == 2;
        })) throw _com_error(E_UNEXPECTED);
        return jobs;
    };
    const auto run = [&](const BatchRoots& roots, std::vector<BatchJob>& jobs, const OperationProgress& progress,
        const Cancel& cancel = [] { return false; }) {
        RunBatchJobs(roots, jobs, schemaPath, true, cancel, noCancellation, progress, [](size_t) {}, [] {});
    };
    const auto rejected = [&](const BatchRoots& roots, std::vector<BatchJob>& jobs) {
        try { run(roots, jobs, noProgress); }
        catch (const BatchDirectoryError& error) {
            return error.message.find(Tr(L"batch_directory_changed",
                L"A batch folder changed after analysis. Analyze the batch again.")) == 0 &&
                BatchDirectoryExitCode(jobs) == 2;
        }
        return false;
    };
    for (const auto* name : {L"out-source", L"out-other"}) {
        BatchRoots roots;
        const auto output = Join(folder, name);
        auto jobs = preview(source, output, roots, name);
        swapLink(output);
        if (!rejected(roots, jobs)) return false;
    }
    {
        BatchRoots roots;
        const auto input = Join(folder, L"source-link");
        auto jobs = preview(input, original, roots, L"changed-source");
        swapLink(input);
        if (!rejected(roots, jobs)) return false;
    }
    {
        BatchRoots roots;
        const auto output = Join(folder, L"recreated");
        auto jobs = preview(source, output, roots, L"recreated");
        if (!::RemoveDirectoryW(output.c_str()) || !::CreateDirectoryW(output.c_str(), nullptr) ||
            !rejected(roots, jobs)) return false;
    }
    {
        BatchRoots roots;
        auto jobs = preview(source, original, roots, L"stable");
        run(roots, jobs, noProgress);
        if (!std::all_of(jobs.begin(), jobs.end(), [](const BatchJob& entry) {
            return entry.status == BatchStatus::Done && entry.published.size() == 2;
        })) return false;
    }
    {
        BatchRoots roots;
        auto jobs = preview(source, original, roots, L"cancelled");
        bool stop = false;
        run(roots, jobs, [&](Phase current) { if (current == Phase::Publish) stop = true; }, [&] { return stop; });
        if (jobs[0].status != BatchStatus::Cancelled || jobs[1].status != BatchStatus::NotRun ||
            !jobs[0].published.empty()) return false;
    }
    BatchRoots roots;
    const auto output = Join(folder, L"partial");
    auto jobs = preview(source, output, roots, L"partial");
    size_t publication = 0;
    try {
        run(roots, jobs, [&](Phase current) {
            if (current == Phase::Publish && ++publication == 2) swapLink(output);
        });
    } catch (const BatchDirectoryError&) {
        const auto report = BatchReport(jobs);
        return BatchDirectoryExitCode(jobs) == 1 && publication == 2 &&
            jobs[0].status == BatchStatus::Failed && jobs[0].published.size() == 1 &&
            jobs[1].status == BatchStatus::NotRun && jobs[1].published.empty() &&
            report.find(Tr(L"published_files", L"Published files") + L" — " + jobs[0].published.front()) != std::wstring::npos &&
            report.find(Tr(L"unpublished_files", L"Unpublished files") + L" — " + jobs[0].outputs[1].path) != std::wstring::npos &&
            ::GetFileAttributesW(Join(alternate, Leaf(jobs[0].outputs[1].path)).c_str()) == INVALID_FILE_ATTRIBUTES;
    }
    return false;
}

bool TestDialogHelpers()
{
    if (!(SeriesInteger(L"-12") < SeriesInteger(L"-2")) || !(SeriesInteger(L"+0") < SeriesInteger(L"02")) ||
        !(SeriesInteger(L"12") < SeriesInteger(L"1000000000000000000000")) ||
        !(SeriesInteger(L"10") < SeriesInteger(L"")) || SeriesInteger(L"+02") < SeriesInteger(L"2") ||
        SeriesInteger(L"2") < SeriesInteger(L"+02"))
        return false;
    const std::wstring title = L"\u041C\u0438\u0440";
    BookInfo namingBook;
    namingBook.author = L"Author";
    namingBook.series = L"Series";
    namingBook.seriesNumber = L"9";
    const auto unsafeTitle = title + L": /?";
    const SplitNames tokens{namingBook, title, unsafeTitle, 2, 1};
    if (FileStem(ExpandName(L"{n} - {title}.FB2", tokens)) != L"2 - " + title + L"_ __" ||
        ExpandName(L"{number:02}_{author}_{series}_{series-number}.fb2", tokens) != L"01_Author_Series_9" ||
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
    OutputNames limited;
    const std::wstring folder = L"C:\\" + std::wstring(240, L'a');
    const auto capacity = OutputNameCapacity(folder);
    const auto longName = std::wstring(180, L'b');
    const auto firstName = UniqueFileName(longName, limited, capacity);
    const auto secondName = UniqueFileName(longName, limited, capacity);
    if (firstName.empty() || secondName.empty() || firstName == secondName ||
        Join(folder, firstName).size() >= MAX_PATH || Join(folder, secondName).size() >= MAX_PATH ||
        OutputNameCapacity(folder + L"long") != 0 ||
        UniqueFileName(L"CON", limited, 7) != L"_CO.fb2")
        return false;
    Profile splitProfile;
    splitProfile.name = title;
    splitProfile.split = true;
    splitProfile.pattern = L"{n} \"{title}\"";
    splitProfile.folder = L"C:\\Books";
    splitProfile.titlePattern = L"{book-title} — {part}";
    splitProfile.splitMode = SplitPickMode::BySize;
    splitProfile.splitContext = SplitContext::Shells;
    splitProfile.splitCover = SplitCoverMode::FirstPart;
    splitProfile.depth = 3;
    splitProfile.sizeMiB = 15;
    splitProfile.links = ProfileLinks::ReviewRemovals;
    splitProfile.confirmOverwrite = false;
    Profile mergeProfile;
    mergeProfile.name = title;
    mergeProfile.sort = BookSort::SeriesNumber;
    mergeProfile.mergeLayout = MergeLayout::DirectSections;
    mergeProfile.metadata.annotation = AnnotationMode::Contents;
    mergeProfile.metadata.sourceBooks = SourceMetadataMode::Detailed;
    mergeProfile.metadata.edits[static_cast<size_t>(MetadataField::Title)] = title;
    mergeProfile.metadata.edits[static_cast<size_t>(MetadataField::Keywords)] = L"";
    mergeProfile.metadata.edits[static_cast<size_t>(MetadataField::DocumentAuthors)] = L"Collection editor";
    mergeProfile.mergeCover = CoverMode::External;
    mergeProfile.otherCovers = OtherCoverMode::KeepBinary;
    mergeProfile.styles = StylesheetPolicy::Compatible;
    mergeProfile.deduplicate = true;
    mergeProfile.renumberNotes = true;
    const std::vector<Profile> input{splitProfile, mergeProfile};
    const std::wstring json = SerializeProfiles(input);
    std::vector<Profile> output;
    auto legacy = SerializeProfiles({mergeProfile});
    for (const std::wstring field : {L",\"sourceBooks\":2", L",\"renumberNotes\":1"})
        legacy.erase(legacy.find(field), field.size());
    if (!ParseProfiles(legacy, output) || output.size() != 1 ||
        output.front().metadata.sourceBooks != SourceMetadataMode::None || output.front().renumberNotes) return false;
    return ParseProfiles(json, output) && output.size() == input.size() &&
        SerializeProfiles(output) == json && !ParseProfiles(json + L"x", output) &&
        !ParseProfiles(L"{\"schemaVersion\":3,\"profiles\":[]}", output) &&
        !ParseProfiles(SerializeProfiles({input.front(), input.front()}), output);
}

bool TestSourceListDialog(HWND owner, const std::wstring& folder, const std::wstring& invalid, const DialogCapture& capture)
{
    return Dialog::TestSourceList(owner, folder, invalid, capture);
}

bool TestFolderDialog(HWND owner, const std::wstring& root, const std::wstring& valid,
    const std::wstring& invalid, const std::wstring& brokenLink, const std::wstring& archive,
    const std::wstring& schema, const DialogCapture& capture)
{
    return Dialog::TestFolder(owner, root, valid, invalid, brokenLink, archive, schema, capture);
}

bool TestBatchDialog(HWND owner, const std::wstring& folder, const std::wstring& schemaPath,
    const std::wstring& firstXml, const std::wstring& secondXml)
{
    return Dialog::TestBatch(owner, folder, schemaPath, firstXml, secondXml);
}

bool TestSplitDialog(HWND owner, const std::wstring& sourceXml, const std::wstring& schemaPath, const std::wstring& testSettings)
{
    return Dialog::TestSplitSelection(owner, sourceXml, schemaPath, testSettings);
}

bool TestSplitPatternHistory(HWND owner, const std::wstring& testSettings)
{
    return Dialog::TestSplitHistory(owner, testSettings);
}
}
