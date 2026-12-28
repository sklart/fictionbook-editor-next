#include "../../src/import-mobi/MobiOptionsDialog.h"
#include "../../src/import-mobi/MobiOptionsResource.h"
#include "../../src/import-mobi/MobiProgressDialog.h"
#include "../../src/import-mobi/MobiSettings.h"

#include <cstdio>
#include <cstdlib>
#include <chrono>
#include <filesystem>
#include <memory>
#include <share.h>
#include <string>
#include <thread>
#include <vector>

namespace {

using FbeMobi::BookKind;
using FbeMobi::ProbeStatus;

enum class Action { Confirm, Remember, Cancel, Protected, FixedLayout, Hybrid, PalmDoc };
Action action;
bool passed = false;
unsigned attempts = 0;
RECT savedBounds{};

std::wstring Text(HWND window)
{
    wchar_t text[256]{};
    GetWindowTextW(window, text, _countof(text));
    return text;
}

void CALLBACK CheckDialog(HWND, UINT, UINT_PTR, DWORD)
{
    if (++attempts > 100)
        std::exit(3);
    const auto dialog = FindWindowW(L"#32770", L"Импорт Mobipocket и Kindle");
    if (!dialog)
        return;
    const auto cover = GetDlgItem(dialog, IDC_MOBI_COVER);
    const auto images = GetDlgItem(dialog, IDC_MOBI_IMAGES);
    const auto metadata = GetDlgItem(dialog, IDC_MOBI_METADATA);
    const auto fallback = GetDlgItem(dialog, IDC_MOBI_KF7_FALLBACK);
    const auto log = GetDlgItem(dialog, IDC_MOBI_WRITE_LOG);
    const auto copy = GetDlgItem(dialog, IDC_MOBI_SAVE_COPY);
    const auto import = GetDlgItem(dialog, IDOK);
    const auto sections = GetDlgItem(dialog, IDC_MOBI_SECTIONS);
    const auto svg = GetDlgItem(dialog, IDC_MOBI_SVG);
    const auto hint = GetDlgItem(dialog, IDC_MOBI_OPTIONS_HINT);
    if (action == Action::PalmDoc) {
        RECT bounds{};
        passed = GetWindowRect(dialog, &bounds) && EqualRect(&bounds, &savedBounds) &&
            Text(GetDlgItem(dialog, IDC_MOBI_KIND)) == L"PalmDOC" &&
            Text(hint) == L"PalmDOC содержит простой текст. Можно также импортировать название книги." &&
            IsWindowEnabled(import) && IsWindowEnabled(metadata) &&
            !IsWindowEnabled(cover) && !IsWindowEnabled(images) && !IsWindowEnabled(sections) &&
            !IsWindowEnabled(GetDlgItem(dialog, IDC_MOBI_SECTION_LABEL)) &&
            !IsWindowEnabled(GetDlgItem(dialog, IDC_MOBI_NOTES)) && !IsWindowEnabled(GetDlgItem(dialog, IDC_MOBI_LINKS)) &&
            !IsWindowEnabled(svg) && !IsWindowEnabled(GetDlgItem(dialog, IDC_MOBI_SVG_LABEL)) && !IsWindowEnabled(fallback);
        SendMessageW(metadata, BM_CLICK, 0, 0);
        SendMessageW(dialog, WM_COMMAND, IDOK, 0);
        return;
    }
    if (action == Action::Protected || action == Action::FixedLayout) {
        const auto expected = action == Action::Protected ?
            L"Книга защищена." : L"Книги с фиксированной вёрсткой не поддерживаются.";
        passed = !IsWindowEnabled(import) && !IsWindowEnabled(cover) && !IsWindowEnabled(sections) &&
            !IsWindowEnabled(svg) && !IsWindowEnabled(metadata) && !IsWindowEnabled(fallback) &&
            !IsWindowEnabled(log) && !IsWindowEnabled(copy) &&
            Text(GetDlgItem(dialog, IDC_MOBI_STATUS)) == expected &&
            Text(GetDlgItem(dialog, IDC_MOBI_BOOK_TITLE)).empty() &&
            Text(GetDlgItem(dialog, IDC_MOBI_BOOK_COUNTS)).empty();
        SendMessageW(dialog, WM_COMMAND, IDOK, 0);
        passed = passed && IsWindow(dialog);
        SendMessageW(dialog, WM_COMMAND, IDCANCEL, 0);
        return;
    }
    if (action == Action::Hybrid) {
        passed = (GetWindowLongPtrW(fallback, GWL_STYLE) & WS_VISIBLE) && IsWindowEnabled(fallback) && Text(hint).find(L"Сначала используется KF8.") != std::wstring::npos && IsDlgButtonChecked(dialog, IDC_MOBI_KF7_FALLBACK) == BST_UNCHECKED;
        if (!passed)
            std::fwprintf(stderr, L"Hybrid control: visible=%d enabled=%d checked=%u hint=%ls\n",
                IsWindowVisible(fallback), IsWindowEnabled(fallback),
                IsDlgButtonChecked(dialog, IDC_MOBI_KF7_FALLBACK), Text(hint).c_str());
        SendMessageW(fallback, BM_CLICK, 0, 0);
        SendMessageW(dialog, WM_COMMAND, IDOK, 0);
        return;
    }

    passed = Text(GetDlgItem(dialog, IDC_MOBI_KIND)) == L"Kindle (KF8)" &&
        Text(GetDlgItem(dialog, IDC_MOBI_STATUS)) == L"Защита DRM не обнаружена." && Text(GetDlgItem(dialog, IDC_MOBI_SOURCE)) == L"kf8.azw3" &&
        Text(GetDlgItem(dialog, IDC_MOBI_BOOK_TITLE)) == L"Название: FBE Probe" &&
        Text(GetDlgItem(dialog, IDC_MOBI_BOOK_AUTHORS)) == L"Авторы: FBE Test" &&
        Text(GetDlgItem(dialog, IDC_MOBI_BOOK_LANGUAGE)) == L"Язык: ru" &&
        Text(GetDlgItem(dialog, IDC_MOBI_BOOK_COUNTS)) ==
            L"Текстовых записей: 1  ·  Записей с растровыми изображениями: 0" &&
        Text(GetDlgItem(dialog, IDC_MOBI_SECTION_LABEL)) == L"Вложенность разделов" &&
        IsWindowEnabled(import) && !(GetWindowLongPtrW(fallback, GWL_STYLE) & WS_VISIBLE) && !IsWindowEnabled(fallback) &&
        IsWindowEnabled(log) && IsWindowEnabled(copy) && Text(log) == L"Записать &журнал импорта" &&
        IsDlgButtonChecked(dialog, IDC_MOBI_WRITE_LOG) == BST_UNCHECKED &&
        IsDlgButtonChecked(dialog, IDC_MOBI_SAVE_COPY) == BST_UNCHECKED &&
        Text(hint).empty() &&
        IsDlgButtonChecked(dialog, IDC_MOBI_COVER) == BST_UNCHECKED &&
        SendMessageW(sections, CB_GETCURSEL, 0, 0) == 1;
    SendMessageW(dialog, WM_COMMAND, IDC_MOBI_DEFAULTS, 0);
    passed = passed && IsDlgButtonChecked(dialog, IDC_MOBI_COVER) == BST_CHECKED &&
        IsDlgButtonChecked(dialog, IDC_MOBI_METADATA) == BST_CHECKED &&
        SendMessageW(sections, CB_GETCURSEL, 0, 0) == 0 &&
        SendMessageW(svg, CB_GETCURSEL, 0, 0) == 1;
    SendMessageW(sections, CB_SETCURSEL, 2, 0);
    SendMessageW(svg, CB_SETCURSEL, 3, 0);
    SendMessageW(images, BM_CLICK, 0, 0);
    SendMessageW(metadata, BM_CLICK, 0, 0);
    SendMessageW(cover, BM_CLICK, 0, 0);
    passed = passed && !IsWindowEnabled(svg) &&
        Text(hint).find(L"Настройки SVG доступны при импорте обложки или иллюстраций.") == 0;
    SendMessageW(cover, BM_CLICK, 0, 0);
    passed = passed && IsWindowEnabled(svg);
    if (action == Action::Remember || action == Action::Cancel) {
        CheckDlgButton(dialog, IDC_MOBI_REMEMBER, BST_CHECKED);
        SendMessageW(log, BM_CLICK, 0, 0);
        SendMessageW(copy, BM_CLICK, 0, 0);
    }
    if (action == Action::Cancel) {
        MONITORINFO monitor{sizeof(monitor)};
        RECT bounds{};
        passed = passed && GetWindowRect(dialog, &bounds) &&
            GetMonitorInfoW(MonitorFromWindow(dialog, MONITOR_DEFAULTTONEAREST), &monitor) &&
            SetWindowPos(dialog, nullptr, monitor.rcWork.left, monitor.rcWork.top, 0, 0,
                SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE) && GetWindowRect(dialog, &savedBounds);
    }
    SendMessageW(dialog, WM_COMMAND, action == Action::Cancel ? IDCANCEL : IDOK, 0);
}

bool Probe(const std::filesystem::path& path, FbeMobi::FormatProbeResult& probe, FbeMobi::BookMetadata& metadata)
{
    const std::unique_ptr<FILE, decltype(&std::fclose)> file(
        _wfsopen(path.c_str(), L"rb", _SH_DENYWR), std::fclose);
    if (!file || _fseeki64(file.get(), 3, SEEK_SET) != 0)
        return false;
    probe = FbeMobi::ProbeFormat(file.get(), &metadata);
    return _ftelli64(file.get()) == 3;
}

bool Exercise(Action next, const std::filesystem::path& fixtures)
{
    action = next;
    attempts = 0;
    passed = false;
    FbeMobi::FormatProbeResult probe{ProbeStatus::IoError};
    FbeMobi::BookMetadata metadata;
    const auto source = action == Action::Protected ? L"hybrid-marker.mobi" :
        action == Action::FixedLayout ? L"fixed-layout.azw3" :
        action == Action::Hybrid ? L"hybrid-damaged-kf8.mobi" : action == Action::PalmDoc ? L"palm.pdb" : L"kf8.azw3";
    if (!Probe(fixtures / source, probe, metadata))
        return false;
    const auto timer = SetTimer(nullptr, 0, 50, CheckDialog);
    if (!timer)
        return false;
    FbeMobi::ImportOptions options;
    FbeMobi::MobiSettings settings;
    options.cover = false;
    options.sections = FbeMobi::SectionMode::Flat;
    const auto result = FbeMobi::ShowMobiOptions(GetModuleHandleW(nullptr), nullptr, probe, metadata, options, settings, source);
    KillTimer(nullptr, timer);
    if (action == Action::Hybrid)
        return passed && result == S_OK && options.allowKf7Fallback;
    if (action == Action::PalmDoc)
        return passed && result == S_OK && !options.metadata && !options.cover && options.images &&
            options.sections == FbeMobi::SectionMode::Flat && options.svg == FbeMobi::SvgMode::Png;
    if (action == Action::Confirm || action == Action::Remember)
        return passed && result == S_OK && options.cover && !options.images && !options.metadata && options.notes && options.links &&
            options.writeImportLog == (action == Action::Remember) && options.saveFb2Copy == (action == Action::Remember) &&
            options.sections == FbeMobi::SectionMode::FromToc && options.svg == FbeMobi::SvgMode::Skip;
    return passed && result == HRESULT_FROM_WIN32(ERROR_CANCELLED) && !options.cover &&
        options.images && options.metadata && options.notes && options.links && !options.writeImportLog && !options.saveFb2Copy &&
        options.sections == FbeMobi::SectionMode::Flat && options.svg == FbeMobi::SvgMode::Png;
}

bool CheckMetadata(const std::filesystem::path& fixtures)
{
    FbeMobi::FormatProbeResult probe{ProbeStatus::IoError};
    FbeMobi::BookMetadata metadata;
    return Probe(fixtures / L"cover.mobi", probe, metadata) && probe.kind == BookKind::Kf7 &&
        metadata.title == L"FBE Probe" && metadata.authors == L"FBE Test" && metadata.language == L"ru" &&
        metadata.textRecords == 1 && metadata.rasterImages == 1u &&
        Probe(fixtures / L"kf7-cp1252.azw", probe, metadata) && probe.kind == BookKind::Kf7 &&
        metadata.title == L"Café" && metadata.authors == L"Émile Test" &&
        Probe(fixtures / L"hybrid.mobi", probe, metadata) && probe.kind == BookKind::Hybrid &&
        metadata.title == L"Ёж KF8" && metadata.textRecords == 1 &&
        Probe(fixtures / L"fixed-layout.azw3", probe, metadata) && probe.status == ProbeStatus::FixedLayout &&
        probe.kind == BookKind::Kf8 && metadata.title.empty() && metadata.authors.empty() &&
        !metadata.textRecords && !metadata.rasterImages &&
        Probe(fixtures / L"hybrid-marker.mobi", probe, metadata) && probe.status == ProbeStatus::Protected &&
        metadata.title.empty() && metadata.authors.empty() && metadata.language.empty() &&
        !metadata.textRecords && !metadata.rasterImages &&
        Probe(fixtures / L"palm.pdb", probe, metadata) && probe.kind == BookKind::PalmDoc &&
        metadata.title == L"FBE Probe" && metadata.authors.empty() && metadata.language.empty() &&
        metadata.textRecords == 1 && metadata.rasterImages == 0u;
}

bool TextFits(HWND dialog, int id, UINT format, int inset = 0)
{
    const auto control = GetDlgItem(dialog, id);
    const auto text = Text(control);
    if (text.empty())
        return false;
    RECT measured{};
    if (!GetClientRect(control, &measured))
        return false;
    measured.right -= inset;
    const auto available = measured;
    const auto dc = GetDC(control);
    if (!dc)
        return false;
    const auto font = reinterpret_cast<HFONT>(SendMessageW(control, WM_GETFONT, 0, 0));
    const auto oldFont = font ? SelectObject(dc, font) : nullptr;
    const auto height = DrawTextW(dc, text.c_str(), -1, &measured, format | DT_CALCRECT);
    if (oldFont)
        SelectObject(dc, oldFont);
    ReleaseDC(control, dc);
    if (!height || height > available.bottom || measured.right > available.right) {
        std::fwprintf(stderr, L"MOBI control %d clips its label (%ld × %ld of %ld × %ld): %ls\n",
            id, measured.right, measured.bottom, available.right, available.bottom, text.c_str());
        return false;
    }
    return true;
}

bool SelectLongMetadata(HWND control)
{
    const auto original = Text(control);
    if (original.size() < 150 || (GetWindowLongPtrW(control, GWL_STYLE) & ES_READONLY) == 0)
        return false;
    SetFocus(control);
    SendMessageW(control, WM_KEYDOWN, VK_END, 0);
    DWORD first = 0, last = 0;
    SendMessageW(control, EM_GETSEL, reinterpret_cast<WPARAM>(&first), reinterpret_cast<LPARAM>(&last));
    if (first != original.size() || last != first)
        return false;
    SendMessageW(control, EM_SETSEL, 0, -1);
    SendMessageW(control, EM_GETSEL, reinterpret_cast<WPARAM>(&first), reinterpret_cast<LPARAM>(&last));
    SendMessageW(control, WM_CHAR, L'X', 1);
    return first == 0 && last == original.size() && Text(control) == original;
}

BOOL CALLBACK FindOptions(HWND window, LPARAM output)
{
    if (!GetDlgItem(window, IDC_MOBI_BOOK_COUNTS))
        return TRUE;
    *reinterpret_cast<HWND*>(output) = window;
    return FALSE;
}

void CALLBACK CheckLocalizedOptions(HWND, UINT, UINT_PTR, DWORD)
{
    if (++attempts > 100)
        std::exit(3);
    HWND dialog = nullptr;
    EnumThreadWindows(GetCurrentThreadId(), FindOptions, reinterpret_cast<LPARAM>(&dialog));
    if (!dialog)
        return;
    const auto title = GetDlgItem(dialog, IDC_MOBI_BOOK_TITLE);
    const auto authors = GetDlgItem(dialog, IDC_MOBI_BOOK_AUTHORS);
    RECT statusBounds{}, titleBounds{};
    passed = GetWindowRect(GetDlgItem(dialog, IDC_MOBI_STATUS), &statusBounds) &&
        GetWindowRect(title, &titleBounds) && statusBounds.bottom <= titleBounds.top &&
        TextFits(dialog, IDC_MOBI_STATUS, DT_WORDBREAK) &&
        TextFits(dialog, IDCANCEL, DT_SINGLELINE, 8);
    if (IsWindowEnabled(GetDlgItem(dialog, IDOK))) {
        for (const int id : {IDOK, IDC_MOBI_DEFAULTS, IDC_MOBI_SECTION_LABEL, IDC_MOBI_SVG_LABEL, IDC_MOBI_BOOK_COUNTS})
            passed = TextFits(dialog, id, DT_SINGLELINE, 8) && passed;
        const auto inset = GetSystemMetrics(SM_CXMENUCHECK) + 4;
        for (const int id : {IDC_MOBI_COVER, IDC_MOBI_IMAGES, IDC_MOBI_NOTES, IDC_MOBI_LINKS,
             IDC_MOBI_METADATA, IDC_MOBI_KF7_FALLBACK, IDC_MOBI_WRITE_LOG, IDC_MOBI_SAVE_COPY, IDC_MOBI_REMEMBER})
            passed = TextFits(dialog, id, DT_SINGLELINE, inset) && passed;
        passed = TextFits(dialog, IDC_MOBI_OPTIONS_HINT, DT_WORDBREAK | DT_NOPREFIX) &&
            GetNextDlgTabItem(dialog, title, FALSE) == authors &&
            SelectLongMetadata(title) && SelectLongMetadata(authors) && passed;
    } else {
        passed = !IsWindowEnabled(title) && !IsWindowEnabled(authors) && passed;
    }
    SendMessageW(dialog, WM_COMMAND, IDCANCEL, 0);
}

bool ExerciseLocalizedOptions()
{
    FbeMobi::BookMetadata metadata;
    metadata.title = std::wstring(180, L'W') + L" final title";
    metadata.authors = std::wstring(180, L'W') + L" final author";
    metadata.language = L"en";
    metadata.textRecords = 65534;
    metadata.rasterImages = 4096;
    const FbeMobi::BookMetadata empty;
    for (const auto* locale : {L"en-US", L"ru-RU", L"uk-UA", L"de-DE", L"fr-FR", L"es-ES",
         L"it-IT", L"nl-NL", L"pl-PL", L"pt-PT", L"cs-CZ", L"bg-BG"}) {
        SetEnvironmentVariableW(L"FBE_NEXT_UI_LOCALE", locale);
        for (const auto status : {ProbeStatus::Ok, ProbeStatus::FixedLayout, ProbeStatus::InvalidHeader,
             ProbeStatus::InvalidRecordTable, ProbeStatus::UnsupportedEncoding}) {
            attempts = 0;
            passed = false;
            const auto timer = SetTimer(nullptr, 0, 30, CheckLocalizedOptions);
            if (!timer)
                return false;
            FbeMobi::ImportOptions options;
            options.cover = options.images = false;
            FbeMobi::MobiSettings settings;
            const auto result = FbeMobi::ShowMobiOptions(GetModuleHandleW(nullptr), nullptr,
                {status, BookKind::Kf8, 65001}, status == ProbeStatus::Ok ? metadata : empty, options, settings);
            KillTimer(nullptr, timer);
            if (!passed || result != HRESULT_FROM_WIN32(ERROR_CANCELLED)) {
                std::fwprintf(stderr, L"MOBI localized layout failed for %ls (status %d)\n", locale, static_cast<int>(status));
                return false;
            }
        }
    }
    return true;
}

bool CheckInstalledSettings()
{
    const auto root = DeploymentContext::TestRegistryPath();
    if (root.empty() || !DeploymentContext::RegistryPersistenceAllowed())
        return false;
    const auto path = root + L"\\Software\\FBETeam\\FictionBook Editor Next\\ImportMOBI";
    ATL::CRegKey key;
    if (key.Open(HKEY_CURRENT_USER, root.c_str(), KEY_READ) != ERROR_FILE_NOT_FOUND)
        return false;
    FbeMobi::ImportOptions options;
    FbeMobi::MobiSettings settings;
    if (settings.Load(options) != S_OK || !options.cover ||
        key.Open(HKEY_CURRENT_USER, path.c_str(), KEY_READ) != ERROR_FILE_NOT_FOUND)
        return false;
    options.cover = false;
    options.sections = FbeMobi::SectionMode::Flat;
    options.svg = FbeMobi::SvgMode::Jpeg;
    options.allowKf7Fallback = true;
    FbeMobi::ImportOptions reloaded;
    const bool saved = settings.Save(options) == S_OK && FbeMobi::MobiSettings().Load(reloaded) == S_OK &&
        !reloaded.cover && reloaded.allowKf7Fallback && reloaded.sections == options.sections &&
        reloaded.svg == options.svg;
    DWORD cover = 1;
    const bool registry = key.Open(HKEY_CURRENT_USER, path.c_str(), KEY_READ) == ERROR_SUCCESS &&
        key.QueryDWORDValue(L"ImportCover", cover) == ERROR_SUCCESS && cover == 0;
    key.Close();
    return saved && registry && !std::filesystem::exists(
        std::filesystem::path(DeploymentContext::SettingsDirectory()) / L"Plugins/import-mobi.json");
}

BOOL CALLBACK FindProgress(HWND window, LPARAM data)
{
    if (!GetDlgItem(window, IDC_MOBI_PROGRESS_STATUS))
        return TRUE;
    *reinterpret_cast<HWND*>(data) = window;
    return FALSE;
}

bool CheckProgress(bool cancel)
{
    using FbeMobi::ImportPhase;
    const auto uiThread = GetCurrentThreadId();
    bool workerStopped = false;
    bool dialogCancelled = false;
    bool onUi = true;
    std::vector<ImportPhase> reported;
    const auto result = FbeMobi::RunMobiImportWithProgress(GetModuleHandleW(nullptr), nullptr,
        [&](const FbeMobi::IsCancelled& stop, const FbeMobi::ImportProgress& report) {
            if (GetCurrentThreadId() == uiThread)
                return E_UNEXPECTED;
            const auto apartment = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            if (SUCCEEDED(apartment))
                CoUninitialize();
            if (apartment != RPC_E_CHANGED_MODE)
                return E_UNEXPECTED;
            report(ImportPhase::Extracting);
            report(ImportPhase::Converting);
            if (!cancel)
                return S_OK;
            const auto deadline = GetTickCount64() + 15000;
            while (!stop() && GetTickCount64() < deadline)
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            workerStopped = stop();
            return workerStopped ? HRESULT_FROM_WIN32(ERROR_CANCELLED) : E_FAIL;
        },
        [&] {
            onUi = onUi && GetCurrentThreadId() == uiThread;
            return false;
        },
        [&](ImportPhase phase) {
            onUi = onUi && GetCurrentThreadId() == uiThread;
            reported.push_back(phase);
            if (cancel && phase == ImportPhase::Converting) {
                HWND dialog = nullptr;
                EnumThreadWindows(uiThread, FindProgress, reinterpret_cast<LPARAM>(&dialog));
                if (dialog) {
                    SendMessageW(dialog, WM_COMMAND, IDCANCEL, 0);
                    dialogCancelled = !IsWindowEnabled(GetDlgItem(dialog, IDCANCEL)) &&
                        Text(GetDlgItem(dialog, IDC_MOBI_PROGRESS_STATUS)) == L"Отмена импорта…";
                }
            }
        });
    const bool ok = cancel ? result == HRESULT_FROM_WIN32(ERROR_CANCELLED) && workerStopped && dialogCancelled && onUi :
        result == S_OK && onUi && reported == std::vector<ImportPhase>{
            ImportPhase::Reading, ImportPhase::Extracting, ImportPhase::Converting};
    if (!ok)
        std::fprintf(stderr, "MOBI progress: cancel=%d result=%08lX reported=%zu stopped=%d dialog=%d onUi=%d\n",
            cancel, static_cast<unsigned long>(result), reported.size(), workerStopped, dialogCancelled, onUi);
    return ok;
}

}

int wmain(int argc, wchar_t** argv)
{
    if (argc == 2 && std::wstring_view(argv[1]) == L"--installed") {
        if (!CheckInstalledSettings()) {
            std::fputs("Isolated installed MOBI settings check failed\n", stderr);
            return 1;
        }
        std::puts("MOBI settings in isolated installed registry: PASS");
        return 0;
    }
    if (argc != 2 || !CheckMetadata(argv[1])) {
        std::fputs("MOBI metadata probe failed\n", stderr);
        return 1;
    }
    const auto original = GetThreadDesktop(GetCurrentThreadId());
    const auto name = L"FBE MOBI options test " + std::to_wstring(GetCurrentProcessId());
    const auto desktop = CreateDesktopW(name.c_str(), nullptr, nullptr, 0,
        DESKTOP_CREATEWINDOW | DESKTOP_READOBJECTS | DESKTOP_WRITEOBJECTS, nullptr);
    if (!desktop || !SetThreadDesktop(desktop)) {
        std::fprintf(stderr, "Cannot use a private desktop: %lu\n", GetLastError());
        if (desktop)
            CloseDesktop(desktop);
        return 2;
    }
    SetEnvironmentVariableW(L"FBE_NEXT_UI_LOCALE", L"ru-RU");
    const std::filesystem::path fixtures(argv[1]);
    const auto saved = std::filesystem::path(DeploymentContext::SettingsDirectory()) / L"Plugins/import-mobi.json";
    FbeMobi::MobiSettings stale;
    FbeMobi::ImportOptions defaults, reloaded;
    const bool ok = stale.Load(defaults) == S_OK && defaults.images &&
        Exercise(Action::Confirm, fixtures) && Exercise(Action::Cancel, fixtures) && Exercise(Action::PalmDoc, fixtures) &&
        Exercise(Action::Protected, fixtures) && Exercise(Action::FixedLayout, fixtures) &&
        Exercise(Action::Hybrid, fixtures) && !std::filesystem::exists(saved) &&
        Exercise(Action::Remember, fixtures) && std::filesystem::exists(saved) &&
        stale.Save(defaults) == HRESULT_FROM_WIN32(ERROR_REVISION_MISMATCH) &&
        FbeMobi::MobiSettings().Load(reloaded) == S_OK && reloaded.cover && !reloaded.images && !reloaded.metadata &&
        !reloaded.writeImportLog && !reloaded.saveFb2Copy &&
        reloaded.sections == FbeMobi::SectionMode::FromToc && reloaded.svg == FbeMobi::SvgMode::Skip &&
        CheckProgress(false) && CheckProgress(true) && ExerciseLocalizedOptions();
    SetThreadDesktop(original);
    CloseDesktop(desktop);
    if (!ok) {
        std::fprintf(stderr, "MOBI options case failed: %d\n", static_cast<int>(action));
        return 1;
    }
    std::puts("MOBI metadata, options, portable save, background STA progress and cancellation: PASS");
    std::puts("Selectable long metadata and option labels in all 12 locales: PASS");
    return 0;
}
