#include "MobiOptionsDialog.h"
#include "MobiDiagnostics.h"
#include "MobiOptionsResource.h"
#include "MobiSettings.h"
#include "../common/PluginWindowPlacement.h"
#include "../common/RuntimeLocalizationCommon.h"

namespace FbeMobi {
namespace {

struct DialogState {
    FormatProbeResult probe;
    const BookMetadata& metadata;
    MobiSettings& settings;
    ImportOptions options;
    const wchar_t* source;
    std::map<std::wstring, ATL::CStringW> strings;
};

struct Check {
    int id;
    bool ImportOptions::*field;
    const wchar_t* key;
};

struct Choice {
    const wchar_t* key;
    const wchar_t* fallback;
};

constexpr Choice Sections[] = {
    {L"import_epub.option.sections_auto", L"Automatic"},
    {L"import_epub.option.sections_flat", L"Flat"},
    {L"fbe.import_mobi.sections_toc", L"Follow table of contents"},
};

constexpr Choice SvgModes[] = {
    {L"import_epub.options.svg_keep", L"Keep SVG as is"},
    {L"import_epub.options.svg_png", L"Convert SVG to PNG"},
    {L"import_epub.options.svg_jpeg", L"Convert SVG to JPEG"},
    {L"import_epub.options.svg_skip", L"Skip SVG"},
};

constexpr Check Checks[] = {
    {IDC_MOBI_COVER, &ImportOptions::cover, L"fbe.import_mobi.cover"},
    {IDC_MOBI_IMAGES, &ImportOptions::images, L"fbe.import_mobi.images"},
    {IDC_MOBI_NOTES, &ImportOptions::notes, L"fbe.import_mobi.notes"},
    {IDC_MOBI_LINKS, &ImportOptions::links, L"fbe.import_mobi.links"},
    {IDC_MOBI_METADATA, &ImportOptions::metadata, L"fbe.import_mobi.metadata"},
    {IDC_MOBI_KF7_FALLBACK, &ImportOptions::allowKf7Fallback, L"fbe.import_mobi.kf7_fallback"},
    {IDC_MOBI_WRITE_LOG, &ImportOptions::writeImportLog, L"fbe.import_mobi.write_log"},
    {IDC_MOBI_SAVE_COPY, &ImportOptions::saveFb2Copy, L"fbe.import_mobi.save_copy"},
};

const wchar_t* Text(const DialogState& state, const wchar_t* key, const wchar_t* fallback = L"")
{
    const auto found = state.strings.find(key);
    return found == state.strings.end() ? fallback : found->second.GetString();
}

void ApplyOptions(HWND dialog, const ImportOptions& options)
{
    for (const auto& check : Checks)
        ::CheckDlgButton(dialog, check.id, options.*check.field ? BST_CHECKED : BST_UNCHECKED);
    ::SendDlgItemMessageW(dialog, IDC_MOBI_SECTIONS, CB_SETCURSEL, static_cast<WPARAM>(options.sections), 0);
    ::SendDlgItemMessageW(dialog, IDC_MOBI_SVG, CB_SETCURSEL, static_cast<WPARAM>(options.svg), 0);
}

void UpdateSvgAvailability(HWND dialog, const DialogState& state)
{
    const bool available = state.probe.status == ProbeStatus::Ok;
    const bool palm = state.probe.kind == BookKind::PalmDoc;
    const bool svg = available && !palm &&
        (::IsDlgButtonChecked(dialog, IDC_MOBI_COVER) == BST_CHECKED ||
         ::IsDlgButtonChecked(dialog, IDC_MOBI_IMAGES) == BST_CHECKED);
    ::EnableWindow(::GetDlgItem(dialog, IDC_MOBI_SVG), svg);
    ::EnableWindow(::GetDlgItem(dialog, IDC_MOBI_SVG_LABEL), svg);
    std::wstring hint;
    if (available && palm) {
        hint = Text(state, L"fbe.import_mobi.hint_palm", L"PalmDOC contains plain text. You can also import the book title.");
    } else if (available) {
        if (!svg)
            hint = Text(state, L"fbe.import_mobi.hint_svg", L"SVG settings require cover or illustration import.");
        if (state.probe.kind == BookKind::Hybrid) {
            if (!hint.empty())
                hint += L" ";
            hint += Text(state, L"fbe.import_mobi.hybrid_preference", L"KF8 is preferred.");
        }
    }
    ::SetDlgItemTextW(dialog, IDC_MOBI_OPTIONS_HINT, hint.c_str());
}

void RememberWindow(HWND dialog, const DialogState& state, bool save)
{
    FbePluginUi::ReportWindowPlacement(dialog, L"ImportMOBI", save,
        Text(state, L"import_epub.settings.window_error", L"Could not restore or remember the window position."));
}

const wchar_t* FormatName(BookKind kind)
{
    switch (kind) {
    case BookKind::PalmDoc: return L"PalmDOC";
    case BookKind::Kf7: return L"Mobipocket (KF7)";
    case BookKind::Kf8: return L"Kindle (KF8)";
    case BookKind::Hybrid: return L"Mobipocket / Kindle (KF7 + KF8)";
    default: return L"";
    }
}

void ShowBookMetadata(HWND dialog, const DialogState& state)
{
    const auto& book = state.metadata;
    const auto field = [&](int id, const wchar_t* key, const wchar_t* fallback, const std::wstring& value) {
        if (!value.empty()) {
            std::wstring text = Text(state, key, fallback);
            text += L": " + value;
            ::SetDlgItemTextW(dialog, id, text.c_str());
        }
    };
    field(IDC_MOBI_BOOK_TITLE, L"fbe.import_mobi.book_title", L"Title", book.title);
    field(IDC_MOBI_BOOK_AUTHORS, L"fbe.import_mobi.book_authors", L"Authors", book.authors);
    ::EnableWindow(::GetDlgItem(dialog, IDC_MOBI_BOOK_TITLE), !book.title.empty());
    ::EnableWindow(::GetDlgItem(dialog, IDC_MOBI_BOOK_AUTHORS), !book.authors.empty());
    field(IDC_MOBI_BOOK_LANGUAGE, L"fbe.import_mobi.book_language", L"Language", book.language);
    std::wstring counts;
    if (book.textRecords) {
        counts = Text(state, L"fbe.import_mobi.text_records", L"Text records");
        counts += L": " + std::to_wstring(book.textRecords);
    }
    if (book.rasterImages) {
        if (!counts.empty())
            counts += L"  ·  ";
        counts += Text(state, L"fbe.import_mobi.raster_images", L"Raster image records");
        counts += L": " + std::to_wstring(*book.rasterImages);
    }
    ::SetDlgItemTextW(dialog, IDC_MOBI_BOOK_COUNTS, counts.c_str());
}

INT_PTR CALLBACK DialogProc(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam)
try
{
    auto* state = reinterpret_cast<DialogState*>(::GetWindowLongPtrW(dialog, DWLP_USER));
    if (message == WM_INITDIALOG) {
        state = reinterpret_cast<DialogState*>(lParam);
        ::SetWindowLongPtrW(dialog, DWLP_USER, reinterpret_cast<LONG_PTR>(state));
        ::SetWindowTextW(dialog, Text(*state, L"fbe.import_mobi.options_title", L"Import Mobipocket / Kindle"));
        ::SetDlgItemTextW(dialog, IDC_MOBI_SOURCE_LABEL, Text(*state, L"fbe.import_mobi.source", L"Source"));
        ::SetDlgItemTextW(dialog, IDC_MOBI_SOURCE, state->source ? state->source : L"");
        ::EnableWindow(::GetDlgItem(dialog, IDC_MOBI_SOURCE), state->source != nullptr);
        ::SetDlgItemTextW(dialog, IDC_MOBI_CONTENT_GROUP,
            Text(*state, L"fbe.import_mobi.content_group", L"Contents"));
        ::SetDlgItemTextW(dialog, IDC_MOBI_CONVERSION_GROUP,
            Text(*state, L"fbe.import_mobi.conversion_group", L"Structure and conversion"));
        ::SetDlgItemTextW(dialog, IDC_MOBI_DIAGNOSTICS_GROUP,
            Text(*state, L"fbe.import_mobi.diagnostics_group", L"Diagnostics"));
        ::SetDlgItemTextW(dialog, IDC_MOBI_KIND, FormatName(state->probe.kind));
        ::ShowWindow(::GetDlgItem(dialog, IDC_MOBI_KF7_FALLBACK),
            state->probe.kind == BookKind::Hybrid ? SW_SHOW : SW_HIDE);
        const auto failure = DescribeProbeFailure(state->probe.status);
        const auto status = state->probe.status == ProbeStatus::Ok ?
            Text(*state, L"fbe.import_mobi.unprotected", L"No DRM detected.") :
            failure.key ? Text(*state, failure.key, failure.fallback) :
            Text(*state, L"fbe.import_mobi.invalid", L"The book is unreadable or has an unsupported format.");
        ::SetDlgItemTextW(dialog, IDC_MOBI_STATUS, status);
        const bool available = state->probe.status == ProbeStatus::Ok;
        const bool richContent = available && state->probe.kind != BookKind::PalmDoc;
        if (available)
            ShowBookMetadata(dialog, *state);
        for (const auto& check : Checks) {
            if (const auto* label = Text(*state, check.key); *label)
                ::SetDlgItemTextW(dialog, check.id, label);
            const bool basic = check.id == IDC_MOBI_METADATA || check.id == IDC_MOBI_WRITE_LOG || check.id == IDC_MOBI_SAVE_COPY;
            ::EnableWindow(::GetDlgItem(dialog, check.id), (basic ? available : richContent) &&
                (check.id != IDC_MOBI_KF7_FALLBACK || state->probe.kind == BookKind::Hybrid));
        }
        ::SetDlgItemTextW(dialog, IDC_MOBI_SECTION_LABEL,
            Text(*state, L"import_epub.option.split_headings", L"Section nesting"));
        ::SetDlgItemTextW(dialog, IDC_MOBI_SVG_LABEL,
            Text(*state, L"import_epub.options.svg_label", L"SVG images"));
        for (const auto& choice : Sections)
            ::SendDlgItemMessageW(dialog, IDC_MOBI_SECTIONS, CB_ADDSTRING, 0,
                reinterpret_cast<LPARAM>(Text(*state, choice.key, choice.fallback)));
        for (const auto& choice : SvgModes)
            ::SendDlgItemMessageW(dialog, IDC_MOBI_SVG, CB_ADDSTRING, 0,
                reinterpret_cast<LPARAM>(Text(*state, choice.key, choice.fallback)));
        ::EnableWindow(::GetDlgItem(dialog, IDC_MOBI_SECTIONS), richContent);
        ::EnableWindow(::GetDlgItem(dialog, IDC_MOBI_SECTION_LABEL), richContent);
        if (const auto* label = Text(*state, L"fbe.import_mobi.defaults"); *label)
            ::SetDlgItemTextW(dialog, IDC_MOBI_DEFAULTS, label);
        if (const auto* label = Text(*state, L"fbe.import_mobi.confirm"); *label)
            ::SetDlgItemTextW(dialog, IDOK, label);
        if (const auto* label = Text(*state, L"fbe.import_mobi.cancel"); *label)
            ::SetDlgItemTextW(dialog, IDCANCEL, label);
        ::SetDlgItemTextW(dialog, IDC_MOBI_REMEMBER,
            Text(*state, L"fbe.import_mobi.remember", L"&Remember import settings"));
        ::EnableWindow(::GetDlgItem(dialog, IDOK), available);
        ::EnableWindow(::GetDlgItem(dialog, IDC_MOBI_REMEMBER), available);
        ::EnableWindow(::GetDlgItem(dialog, IDC_MOBI_DEFAULTS), available);
        ApplyOptions(dialog, state->options);
        UpdateSvgAvailability(dialog, *state);
        RememberWindow(dialog, *state, false);
        if (!available) {
            ::SendMessageW(dialog, DM_SETDEFID, IDCANCEL, 0);
            ::SetFocus(::GetDlgItem(dialog, IDCANCEL));
            return FALSE;
        }
        return TRUE;
    }
    if (message == WM_CLOSE && state) {
        RememberWindow(dialog, *state, true);
        ::EndDialog(dialog, IDCANCEL);
        return TRUE;
    }
    if (message == WM_COMMAND && state) {
        switch (LOWORD(wParam)) {
        case IDOK: {
            if (state->probe.status != ProbeStatus::Ok)
                return TRUE;
            const auto sections = ::SendDlgItemMessageW(dialog, IDC_MOBI_SECTIONS, CB_GETCURSEL, 0, 0);
            const auto svg = ::SendDlgItemMessageW(dialog, IDC_MOBI_SVG, CB_GETCURSEL, 0, 0);
            if (sections == CB_ERR || svg == CB_ERR) {
                ::EndDialog(dialog, IDABORT);
                return TRUE;
            }
            for (const auto& check : Checks)
                state->options.*check.field = ::IsDlgButtonChecked(dialog, check.id) == BST_CHECKED;
            state->options.sections = static_cast<SectionMode>(sections);
            state->options.svg = static_cast<SvgMode>(svg);
            if (::IsDlgButtonChecked(dialog, IDC_MOBI_REMEMBER) == BST_CHECKED &&
                FbePluginSettings::ShowSaveError(dialog, state->settings.Save(state->options),
                    Text(*state, L"import_epub.settings.save_error", L"Could not save plug-in settings. Try again."),
                    Text(*state, L"import_epub.settings.conflict", L"Settings changed. Reopen this dialog.")))
                return TRUE;
            RememberWindow(dialog, *state, true);
            ::EndDialog(dialog, IDOK);
            return TRUE;
        }
        case IDCANCEL:
            ::SendMessageW(dialog, WM_CLOSE, 0, 0);
            return TRUE;
        case IDC_MOBI_DEFAULTS:
            ApplyOptions(dialog, {});
            UpdateSvgAvailability(dialog, *state);
            return TRUE;
        case IDC_MOBI_COVER:
        case IDC_MOBI_IMAGES:
            UpdateSvgAvailability(dialog, *state);
            return TRUE;
        }
    }
    return FALSE;
} catch (...) {
    ::EndDialog(dialog, IDABORT);
    return TRUE;
}

}

HRESULT ShowMobiOptions(HINSTANCE instance, HWND owner, FormatProbeResult probe,
    const BookMetadata& metadata, ImportOptions& options, MobiSettings& settings, const wchar_t* source)
{
    DialogState state{probe, metadata, settings, options, source, {}};
    FbeRuntimeLocalization::LoadBundledPluginRuntimeStringFiles(instance, L"fbe.json", state.strings);
    std::map<std::wstring, ATL::CStringW> epubStrings;
    FbeRuntimeLocalization::LoadBundledPluginRuntimeStringFiles(instance, L"import-epub.json", epubStrings);
    state.strings.merge(epubStrings);
    const auto result = ::DialogBoxParamW(instance, MAKEINTRESOURCEW(IDD_MOBI_OPTIONS), owner,
        DialogProc, reinterpret_cast<LPARAM>(&state));
    if (result == IDOK) {
        options = state.options;
        return S_OK;
    }
    if (result == IDCANCEL)
        return HRESULT_FROM_WIN32(ERROR_CANCELLED);
    if (result == IDABORT)
        return E_FAIL;
    const auto error = ::GetLastError();
    return error ? HRESULT_FROM_WIN32(error) : E_FAIL;
}

}
