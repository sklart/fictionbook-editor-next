#include "../../src/import-mobi/MobiOptionsDialog.h"
#include "../../src/import-mobi/MobiOptionsResource.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <share.h>
#include <string>

namespace {

using FbeMobi::BookKind;
using FbeMobi::ProbeStatus;

enum class Action { Confirm, Cancel, Protected };
Action action;
bool passed = false;
unsigned attempts = 0;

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
    const auto import = GetDlgItem(dialog, IDOK);
    const auto sections = GetDlgItem(dialog, IDC_MOBI_SECTIONS);
    const auto svg = GetDlgItem(dialog, IDC_MOBI_SVG);
    if (action == Action::Protected) {
        passed = !IsWindowEnabled(import) && !IsWindowEnabled(cover) && !IsWindowEnabled(sections) &&
            !IsWindowEnabled(svg) &&
            Text(GetDlgItem(dialog, IDC_MOBI_STATUS)) == L"Книга защищена." &&
            Text(GetDlgItem(dialog, IDC_MOBI_BOOK_TITLE)).empty() &&
            Text(GetDlgItem(dialog, IDC_MOBI_BOOK_COUNTS)).empty();
        SendMessageW(dialog, WM_COMMAND, IDOK, 0);
        passed = passed && IsWindow(dialog);
        SendMessageW(dialog, WM_COMMAND, IDCANCEL, 0);
        return;
    }

    passed = Text(GetDlgItem(dialog, IDC_MOBI_KIND)) == L"Kindle (KF8)" &&
        Text(GetDlgItem(dialog, IDC_MOBI_STATUS)) == L"Защита DRM не обнаружена." &&
        Text(GetDlgItem(dialog, IDC_MOBI_BOOK_TITLE)) == L"Название: FBE Probe" &&
        Text(GetDlgItem(dialog, IDC_MOBI_BOOK_AUTHORS)) == L"Авторы: FBE Test" &&
        Text(GetDlgItem(dialog, IDC_MOBI_BOOK_LANGUAGE)) == L"Язык: ru" &&
        Text(GetDlgItem(dialog, IDC_MOBI_BOOK_COUNTS)) ==
            L"Текстовых записей: 1  ·  Записей с растровыми изображениями: 0" &&
        Text(GetDlgItem(dialog, IDC_MOBI_SECTION_LABEL)) == L"Вложенность разделов" &&
        IsWindowEnabled(import) && IsDlgButtonChecked(dialog, IDC_MOBI_COVER) == BST_UNCHECKED &&
        SendMessageW(sections, CB_GETCURSEL, 0, 0) == 1;
    SendMessageW(dialog, WM_COMMAND, IDC_MOBI_DEFAULTS, 0);
    passed = passed && IsDlgButtonChecked(dialog, IDC_MOBI_COVER) == BST_CHECKED &&
        SendMessageW(sections, CB_GETCURSEL, 0, 0) == 0 &&
        SendMessageW(svg, CB_GETCURSEL, 0, 0) == 1;
    SendMessageW(sections, CB_SETCURSEL, 2, 0);
    SendMessageW(svg, CB_SETCURSEL, 3, 0);
    SendMessageW(images, BM_CLICK, 0, 0);
    SendMessageW(cover, BM_CLICK, 0, 0);
    passed = passed && !IsWindowEnabled(svg);
    SendMessageW(cover, BM_CLICK, 0, 0);
    passed = passed && IsWindowEnabled(svg);
    SendMessageW(dialog, WM_COMMAND, action == Action::Confirm ? IDOK : IDCANCEL, 0);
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
    if (!Probe(fixtures / (action == Action::Protected ? L"hybrid-marker.mobi" : L"kf8.azw3"), probe, metadata))
        return false;
    const auto timer = SetTimer(nullptr, 0, 50, CheckDialog);
    if (!timer)
        return false;
    FbeMobi::ImportOptions options;
    options.cover = false;
    options.sections = FbeMobi::SectionMode::Flat;
    const auto result = FbeMobi::ShowMobiOptions(GetModuleHandleW(nullptr), nullptr, probe, metadata, options);
    KillTimer(nullptr, timer);
    if (action == Action::Confirm)
        return passed && result == S_OK && options.cover && !options.images && options.notes && options.links &&
            options.sections == FbeMobi::SectionMode::FromToc && options.svg == FbeMobi::SvgMode::Skip;
    return passed && result == HRESULT_FROM_WIN32(ERROR_CANCELLED) && !options.cover &&
        options.images && options.notes && options.links &&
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
        Probe(fixtures / L"hybrid-marker.mobi", probe, metadata) && probe.status == ProbeStatus::Protected &&
        metadata.title.empty() && metadata.authors.empty() && metadata.language.empty() &&
        !metadata.textRecords && !metadata.rasterImages &&
        Probe(fixtures / L"palm.pdb", probe, metadata) && probe.kind == BookKind::PalmDoc &&
        metadata.title == L"FBE Probe" && metadata.authors.empty() && metadata.language.empty() &&
        metadata.textRecords == 1 && metadata.rasterImages == 0u;
}

}

int wmain(int argc, wchar_t** argv)
{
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
    const bool ok = Exercise(Action::Confirm, fixtures) && Exercise(Action::Cancel, fixtures) &&
        Exercise(Action::Protected, fixtures);
    SetThreadDesktop(original);
    CloseDesktop(desktop);
    if (!ok) {
        std::fprintf(stderr, "MOBI options case failed: %d\n", static_cast<int>(action));
        return 1;
    }
    std::puts("MOBI metadata, options, defaults, cancellation and DRM refusal: PASS");
    return 0;
}
