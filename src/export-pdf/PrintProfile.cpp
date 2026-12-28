#include "PrintProfile.h"
#include "PrintFrontMatter.h"
#include "PrintSettings.h"
#include "../common/conversion/ConversionProfile.h"

#include <charconv>
#include <cmath>
#include <set>
#include <type_traits>

namespace FbePrint {
namespace {

using namespace FbeRuntimeLocalization;

bool PagePreset(std::wstring_view value, PageFormat& format)
{
    constexpr struct { std::wstring_view name; PageFormat format; } formats[]{
        {L"a4", PageFormat::A4}, {L"a5", PageFormat::A5}, {L"a6", PageFormat::A6},
        {L"b5", PageFormat::B5Iso}, {L"letter", PageFormat::Letter},
        {L"6x9", PageFormat::SixByNine}, {L"custom", PageFormat::Custom}
    };
    for (const auto& candidate : formats) {
        if (value == candidate.name) {
            format = candidate.format;
            return true;
        }
    }
    return false;
}

bool ReadPrintPreset(const std::wstring& profile, std::size_t object, BookLayoutOptions& options)
{
    std::size_t position = 0;
    if (!JsonFindObjectMember(profile, object, L"PrintPreset", position))
        return true;
    std::wstring name;
    if (!JsonParseString(profile, position, name))
        return false;
    constexpr std::pair<std::wstring_view, PrintPreset> presets[]{
        {L"book-a5", PrintPreset::BookA5}, {L"office-a4", PrintPreset::OfficeA4},
        {L"book-6x9", PrintPreset::BookSixByNine}, {L"economy-gray", PrintPreset::EconomyGray},
    };
    for (const auto& preset : presets) {
        if (preset.first == name) {
            options = MakePrintPreset(preset.second);
            return true;
        }
    }
    return false;
}

bool Number(std::wstring_view value, double& number)
{
    if (value.empty() || value.size() > 40 || value.find_first_not_of(L"0123456789.eE+-") != value.npos)
        return false;
    std::string ascii;
    ascii.reserve(value.size());
    for (const wchar_t digit : value)
        ascii.push_back(static_cast<char>(digit));
    const auto parsed = std::from_chars(ascii.data(), ascii.data() + ascii.size(), number);
    return parsed.ec == std::errc{} && parsed.ptr == ascii.data() + ascii.size() && std::isfinite(number);
}

bool Boolean(std::wstring_view value, bool& boolean)
{
    if (value == L"0" || value == L"false") { boolean = false; return true; }
    if (value == L"1" || value == L"true") { boolean = true; return true; }
    return false;
}

constexpr struct FontStyleSetting {
    PrintFontStyle BookLayoutOptions::* style;
    const wchar_t* family;
    const wchar_t* size;
} FontStyleSettings[]{
    {&BookLayoutOptions::headingFont, L"HeadingFontFamily", L"HeadingFontPt"},
    {&BookLayoutOptions::quoteFont, L"QuoteFontFamily", L"QuoteFontPt"},
    {&BookLayoutOptions::footnoteFont, L"FootnoteFontFamily", L"FootnoteFontPt"},
};

bool ApplyValue(const std::wstring& name, const std::wstring& source,
    std::size_t first, std::size_t last, BookLayoutOptions& options)
{
    auto raw = std::wstring_view(source).substr(first, last - first);
    for (const auto& font : FontStyleSettings) {
        if (name != font.family)
            continue;
        std::wstring value;
        if (!JsonParseString(source, first, value) || first != last ||
            value.size() > 128 || value.find(L'\0') != value.npos)
            return false;
        (options.*font.style).family = std::move(value);
        return true;
    }
    if (name == L"PagePreset" || name == L"BodyFontFamily" || name == L"CodeFontFamily" || name == L"ChapterBreak" ||
        name == L"ImageQuality" || name == L"ExternalLinks" || name == L"TocTitle" ||
        name == L"PageNumberPosition" || name == L"NotesMode" || name == L"BodyAlignment" ||
        name == L"EvenPageHeader" || name == L"OddPageHeader") {
        std::wstring value;
        if (!JsonParseString(source, first, value) || first != last)
            return false;
        if (name == L"PagePreset")
            return PagePreset(value, options.page.format);
        if (name == L"EvenPageHeader" || name == L"OddPageHeader") {
            if (!IsPrintHeaderTemplate(value))
                return false;
            (name == L"EvenPageHeader" ? options.navigation.evenPageHeader : options.navigation.oddPageHeader) =
                std::move(value);
            return true;
        }
        if (name == L"BodyAlignment") {
            if (value != L"left" && value != L"justify")
                return false;
            options.justifyBody = value == L"justify";
            return true;
        }
        if (name == L"NotesMode") {
            if (value == L"source") options.notes = PrintNotesMode::SourceOrder;
            else if (value == L"endnotes") options.notes = PrintNotesMode::Endnotes;
            else if (value == L"footnotes") options.notes = PrintNotesMode::Footnotes;
            else return false;
            return true;
        }
        if (name == L"TocTitle") {
            if (value.size() > 200 || (!value.empty() && value.find_first_not_of(L" \t\r\n") == value.npos) ||
                value.find(L'\0') != value.npos)
                return false;
            options.navigation.tocTitle = std::move(value);
            return true;
        }
        if (name == L"PageNumberPosition") {
            if (value == L"bottom-center") options.navigation.folioPosition = FolioPosition::BottomCenter;
            else if (value == L"bottom-outer") options.navigation.folioPosition = FolioPosition::BottomOuter;
            else if (value == L"top-center") options.navigation.folioPosition = FolioPosition::TopCenter;
            else if (value == L"top-outer") options.navigation.folioPosition = FolioPosition::TopOuter;
            else return false;
            return true;
        }
        if (name == L"ExternalLinks") {
            if (value != L"active" && value != L"text")
                return false;
            options.activeExternalLinks = value == L"active";
            return true;
        }
        if (name == L"ImageQuality") {
            if (value == L"original") options.images.quality = PrintImageQuality::Original;
            else if (value == L"balanced") options.images.quality = PrintImageQuality::Balanced;
            else if (value == L"print") options.images.quality = PrintImageQuality::Print;
            else return false;
            return true;
        }
        if (name == L"BodyFontFamily" || name == L"CodeFontFamily") {
            if (value.empty() || value.size() > 128 || value.find(L'\0') != value.npos)
                return false;
            (name == L"CodeFontFamily" ? options.text.codeFamily : options.text.family) = std::move(value);
            return true;
        }
        if (value == L"none") options.chapterBreak = BreakBefore::None;
        else if (value == L"page") options.chapterBreak = BreakBefore::NewPage;
        else if (value == L"recto") options.chapterBreak = BreakBefore::Recto;
        else return false;
        return true;
    }
    std::wstring textValue;
    // The existing CLI encodes non-integer --set values as JSON strings.
    if (!raw.empty() && raw.front() == L'"') {
        if (!JsonParseString(source, first, textValue) || first != last)
            return false;
        raw = textValue;
    }
    if (name == L"MirrorMargins") return Boolean(raw, options.page.margins.mirror);
    if (name == L"Landscape") return Boolean(raw, options.page.landscape);
    if (name == L"IncludeCover") return Boolean(raw, options.images.includeCover);
    if (name == L"ImageGrayscale") return Boolean(raw, options.images.grayscale);
    if (name == L"ImageWhiteBackground") return Boolean(raw, options.images.whiteBackground);
    if (name == L"IncludeTitlePage") return Boolean(raw, options.navigation.includeTitlePage);
    if (name == L"IncludeAnnotation") return Boolean(raw, options.navigation.includeAnnotation);
    if (name == L"IncludeSeries") return Boolean(raw, options.navigation.includeSeries);
    if (name == L"IncludePublicationInfo") return Boolean(raw, options.navigation.includePublicationInfo);
    if (name == L"IncludeToc") return Boolean(raw, options.navigation.includeToc);
    if (name == L"IncludeBookmarks") return Boolean(raw, options.navigation.includeBookmarks);
    if (name == L"IncludePageNumbers") return Boolean(raw, options.navigation.includePageNumbers);
    if (name == L"HeaderOnChapterStart") return Boolean(raw, options.navigation.headerOnChapterStart);

    double value = 0;
    if (!Number(raw, value) || value < 0)
        return false;
    for (const auto& font : FontStyleSettings) {
        if (name != font.size)
            continue;
        if (value != 0 && (value < 4 || value > 144))
            return false;
        (options.*font.style).points = static_cast<float>(value);
        return true;
    }
    if (name == L"PageWidthMm") options.page.custom.width = value;
    else if (name == L"PageHeightMm") options.page.custom.height = value;
    else if (name == L"TopMarginMm") options.page.margins.top = value;
    else if (name == L"BottomMarginMm") options.page.margins.bottom = value;
    else if (name == L"InnerMarginMm") options.page.margins.inner = value;
    else if (name == L"OuterMarginMm") options.page.margins.outer = value;
    else if (name == L"GutterMm") options.page.margins.gutter = value;
    else if (name == L"BodyFontPt" && value >= 4 && value <= 144)
        options.text.fontPoints = static_cast<float>(value);
    else if (name == L"CodeFontPt" && (value == 0 || (value >= 4 && value <= 144)))
        options.text.codePoints = static_cast<float>(value);
    else if (name == L"LineSpacing" && value >= 1 && value <= 3)
        options.text.lineSpacing = value;
    else if (name == L"ParagraphIndentMm" && value >= 0 && value <= 50)
        options.paragraphIndentMm = value;
    else if (name == L"ParagraphSpacingPt" && value >= 0 && value <= 72)
        options.paragraphSpacingPt = value;
    else if (name == L"ChapterBreakLevel" && value >= 1 && value <= MaxChapterBreakLevel && std::floor(value) == value)
        options.chapterBreakLevel = static_cast<unsigned>(value);
    else if (name == L"TocDepth" && value >= 1 && value <= 12 && std::floor(value) == value)
        options.navigation.tocDepth = static_cast<unsigned>(value);
    else if (name == L"PageNumberStart" && value >= 1 && value <= 999999 && std::floor(value) == value)
        options.navigation.pageNumberStart = static_cast<unsigned>(value);
    else return false;
    return true;
}

}

BookLayoutOptions DefaultBookLayout()
{
    return {{}, {L"Segoe UI", L"ru-RU", 11.0f, 1.25, false}, 4096, 250000, BreakBefore::None};
}

BookLayoutOptions MakePrintPreset(PrintPreset preset)
{
    auto options = DefaultBookLayout();
    options.navigation.includeToc = true;
    options.navigation.includePageNumbers = true;
    switch (preset) {
    case PrintPreset::BookA5:
    case PrintPreset::BookSixByNine:
        if (preset == PrintPreset::BookSixByNine)
            options.page.format = PageFormat::SixByNine;
        options.text.family = L"Times New Roman";
        options.paragraphIndentMm = 5;
        options.navigation.folioPosition = FolioPosition::BottomOuter;
        break;
    case PrintPreset::OfficeA4:
    case PrintPreset::EconomyGray:
        options.page.format = PageFormat::A4;
        options.page.margins = {18, 18, 18, 18, 0, false};
        if (preset == PrintPreset::EconomyGray) {
            options.images.grayscale = true;
            options.images.whiteBackground = true;
            options.images.quality = PrintImageQuality::Balanced;
        }
        break;
    }
    return options;
}

bool ApplyPrintProfile(const std::wstring& settings, BookLayoutOptions& options)
{
    std::size_t end = 0, version = 0;
    if (!JsonSkipValue(settings, end))
        return false;
    JsonSkipWhitespace(settings, end);
    if (end != settings.size() || !JsonFindObjectMember(settings, 0, L"schemaVersion", version))
        return false;
    end = version;
    if (!JsonSkipValue(settings, end) || std::wstring_view(settings).substr(version, end - version) != L"1")
        return false;

    std::size_t pos = 0;
    if (!JsonFindObjectMember(settings, 0, L"values", pos) || pos >= settings.size() || settings[pos] != L'{')
        return false;
    auto result = options;
    if (!ReadPrintPreset(settings, pos, result))
        return false;
    std::set<std::wstring> keys;
    ++pos;
    JsonSkipWhitespace(settings, pos);
    while (pos < settings.size() && settings[pos] != L'}') {
        std::wstring name;
        if (!JsonParseString(settings, pos, name) || !keys.insert(name).second)
            return false;
        JsonSkipWhitespace(settings, pos);
        if (pos == settings.size() || settings[pos++] != L':')
            return false;
        JsonSkipWhitespace(settings, pos);
        const auto start = pos;
        if (!JsonSkipValue(settings, pos) || (name != L"PrintPreset" && !ApplyValue(name, settings, start, pos, result)))
            return false;
        JsonSkipWhitespace(settings, pos);
        if (pos == settings.size() || settings[pos] == L'}')
            break;
        if (settings[pos++] != L',')
            return false;
        JsonSkipWhitespace(settings, pos);
    }
    const auto geometry = MakePageGeometry(result.page, 1);
    if (pos == settings.size() || !geometry || !MakePageGeometry(result.page, 2) ||
        geometry->paper.width > 14400 || geometry->paper.height > 14400)
        return false;
    options = std::move(result);
    return true;
}

namespace {

template<typename Visit>
void VisitStoredSettings(const BookLayoutOptions& opt, Visit visit)
{
    constexpr const wchar_t* pages[]{L"a4", L"a5", L"a6", L"b5", L"letter", L"6x9", L"custom"};
    constexpr const wchar_t* breaks[]{L"none", L"page", L"recto"};
    constexpr const wchar_t* quality[]{L"original", L"balanced", L"print"};
    constexpr const wchar_t* folios[]{L"bottom-center", L"bottom-outer", L"top-center", L"top-outer"};
    constexpr const wchar_t* notes[]{L"source", L"endnotes", L"footnotes"};
    const auto& page = opt.page;
    visit(L"PagePreset", pages[static_cast<std::size_t>(page.format)]);
    visit(L"PageWidthMm", page.custom.width);
    visit(L"PageHeightMm", page.custom.height);
    visit(L"Landscape", page.landscape);
    visit(L"MirrorMargins", page.margins.mirror);
    visit(L"TopMarginMm", page.margins.top);
    visit(L"BottomMarginMm", page.margins.bottom);
    visit(L"InnerMarginMm", page.margins.inner);
    visit(L"OuterMarginMm", page.margins.outer);
    visit(L"GutterMm", page.margins.gutter);
    visit(L"BodyFontFamily", opt.text.family.c_str());
    visit(L"BodyFontPt", static_cast<double>(opt.text.fontPoints));
    visit(L"CodeFontFamily", opt.text.codeFamily.c_str());
    visit(L"CodeFontPt", static_cast<double>(opt.text.codePoints));
    for (const auto& font : FontStyleSettings) {
        const auto& style = opt.*font.style;
        visit(font.family, style.family.c_str());
        visit(font.size, static_cast<double>(style.points));
    }
    visit(L"LineSpacing", opt.text.lineSpacing);
    visit(L"ParagraphIndentMm", opt.paragraphIndentMm);
    visit(L"ParagraphSpacingPt", opt.paragraphSpacingPt);
    visit(L"BodyAlignment", opt.justifyBody ? L"justify" : L"left");
    visit(L"ChapterBreak", breaks[static_cast<std::size_t>(opt.chapterBreak)]);
    visit(L"ChapterBreakLevel", opt.chapterBreakLevel);
    visit(L"IncludeCover", opt.images.includeCover);
    visit(L"ImageQuality", quality[static_cast<std::size_t>(opt.images.quality)]);
    visit(L"ImageGrayscale", opt.images.grayscale);
    visit(L"ImageWhiteBackground", opt.images.whiteBackground);
    visit(L"ExternalLinks", opt.activeExternalLinks ? L"active" : L"text");
    const auto& navigation = opt.navigation;
    visit(L"IncludeTitlePage", navigation.includeTitlePage);
    visit(L"IncludeAnnotation", navigation.includeAnnotation);
    visit(L"IncludeSeries", navigation.includeSeries);
    visit(L"IncludePublicationInfo", navigation.includePublicationInfo);
    visit(L"IncludeToc", navigation.includeToc);
    visit(L"IncludeBookmarks", navigation.includeBookmarks);
    visit(L"TocDepth", navigation.tocDepth);
    visit(L"TocTitle", navigation.tocTitle.c_str());
    visit(L"IncludePageNumbers", navigation.includePageNumbers);
    visit(L"EvenPageHeader", navigation.evenPageHeader.c_str());
    visit(L"OddPageHeader", navigation.oddPageHeader.c_str());
    visit(L"HeaderOnChapterStart", navigation.headerOnChapterStart);
    visit(L"PageNumberStart", navigation.pageNumberStart);
    visit(L"PageNumberPosition", folios[static_cast<std::size_t>(navigation.folioPosition)]);
    visit(L"NotesMode", notes[static_cast<std::size_t>(opt.notes)]);
}

}

HRESULT LoadPrintProfile(const std::filesystem::path& path, BookLayoutOptions& options)
{
    std::wstring profile, settings;
    if (!ReadUtf8TextFile(path.c_str(), profile) ||
        !FbeConversion::ConverterProfile(profile, L"export-pdf", settings) || settings.empty())
        return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
    auto loaded = DefaultBookLayout();
    if (!ApplyPrintProfile(settings, loaded))
        return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
    options = std::move(loaded);
    return S_OK;
}

HRESULT SavePrintProfile(const std::filesystem::path& path, const BookLayoutOptions& options)
{
    std::wstring profile = L"{\"schemaVersion\":1,\"converters\":{\"export-pdf\":{";
    bool first = true;
    HRESULT status = S_OK;
    VisitStoredSettings(options, [&](const wchar_t* key, auto sample) {
        if (FAILED(status))
            return;
        std::wstring value;
        if constexpr (std::is_floating_point_v<decltype(sample)>) {
            char buffer[48];
            const auto number = std::to_chars(buffer, buffer + sizeof(buffer), sample);
            if (number.ec != std::errc{}) {
                status = E_INVALIDARG;
                return;
            }
            value.assign(buffer, number.ptr);
        } else if constexpr (std::is_integral_v<decltype(sample)>) {
            value = std::to_wstring(sample);
        } else {
            value = FbeConversion::ProfileString(sample);
        }
        if (!first)
            profile += L',';
        first = false;
        profile += FbeConversion::ProfileString(key) + L':' + value;
    });
    profile += L"}}}\n";
    return FAILED(status) ? status : FbeConversion::SaveProfile(profile, path);
}

HRESULT PrintSettings::Load(BookLayoutOptions& options)
{
    std::wstring profile = L"{\"schemaVersion\":1,\"values\":{";
    bool first = true;
    VisitStoredSettings(options, [&](const wchar_t* key, auto sample) {
        std::wstring value;
        if constexpr (std::is_integral_v<decltype(sample)>) {
            DWORD number = 0;
            if (store_.QueryDWORDValue(key, number) != ERROR_SUCCESS)
                return;
            value = std::to_wstring(number);
        } else {
            const auto text = FbePluginSettings::ReadString(store_, key);
            if (text.IsEmpty())
                return;
            value = FbeConversion::ProfileString(text.GetString());
        }
        if (!first)
            profile += L',';
        first = false;
        profile += FbeConversion::ProfileString(key) + L':' + value;
    });
    if (FAILED(store_.Error()))
        return store_.Error();
    profile += L"}}";
    return ApplyPrintProfile(profile, options) ? S_OK : HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
}

HRESULT PrintSettings::Save(const BookLayoutOptions& options)
{
    HRESULT status = S_OK;
    VisitStoredSettings(options, [&](const wchar_t* key, auto value) {
        if (FAILED(status))
            return;
        if constexpr (std::is_integral_v<decltype(value)>) {
            store_.SetDWORDValue(key, static_cast<DWORD>(value));
        } else if constexpr (std::is_floating_point_v<decltype(value)>) {
            char buffer[48];
            const auto number = std::to_chars(buffer, buffer + sizeof(buffer), value);
            if (number.ec != std::errc{}) {
                status = E_INVALIDARG;
                return;
            }
            const std::wstring text(buffer, number.ptr);
            store_.SetStringValue(key, text.c_str());
        } else if (*value) {
            store_.SetStringValue(key, value);
        } else {
            store_.DeleteValue(key);
        }
    });
    return FAILED(status) ? status : store_.Commit();
}

}
