#include "PrintProfile.h"
#include "../common/conversion/ConversionProfile.h"

#include <charconv>
#include <cmath>
#include <set>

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

bool ApplyValue(const std::wstring& name, const std::wstring& source,
    std::size_t first, std::size_t last, BookLayoutOptions& options)
{
    auto raw = std::wstring_view(source).substr(first, last - first);
    if (name == L"PagePreset" || name == L"BodyFontFamily" || name == L"ChapterBreak" ||
        name == L"ImageQuality" || name == L"ExternalLinks" || name == L"TocTitle" ||
        name == L"PageNumberPosition" || name == L"NotesMode") {
        std::wstring value;
        if (!JsonParseString(source, first, value) || first != last)
            return false;
        if (name == L"PagePreset")
            return PagePreset(value, options.page.format);
        if (name == L"NotesMode") {
            if (value == L"source") options.notes = PrintNotesMode::SourceOrder;
            else if (value == L"endnotes") options.notes = PrintNotesMode::Endnotes;
            else if (value == L"footnotes") options.notes = PrintNotesMode::Footnotes;
            else return false;
            return true;
        }
        if (name == L"TocTitle") {
            if (value.empty() || value.size() > 200 || value.find_first_not_of(L" \t\r\n") == value.npos ||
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
        if (name == L"BodyFontFamily") {
            if (value.empty() || value.size() > 128 || value.find(L'\0') != value.npos)
                return false;
            options.text.family = std::move(value);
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
    if (name == L"IncludeToc") return Boolean(raw, options.navigation.includeToc);
    if (name == L"IncludePageNumbers") return Boolean(raw, options.navigation.includePageNumbers);

    double value = 0;
    if (!Number(raw, value) || value < 0)
        return false;
    if (name == L"PageWidthMm") options.page.custom.width = value;
    else if (name == L"PageHeightMm") options.page.custom.height = value;
    else if (name == L"TopMarginMm") options.page.margins.top = value;
    else if (name == L"BottomMarginMm") options.page.margins.bottom = value;
    else if (name == L"InnerMarginMm") options.page.margins.inner = value;
    else if (name == L"OuterMarginMm") options.page.margins.outer = value;
    else if (name == L"GutterMm") options.page.margins.gutter = value;
    else if (name == L"BodyFontPt" && value >= 4 && value <= 144)
        options.text.fontPoints = static_cast<float>(value);
    else if (name == L"LineSpacing" && value >= 1 && value <= 3)
        options.text.lineSpacing = value;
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
        if (!JsonSkipValue(settings, pos) || !ApplyValue(name, settings, start, pos, result))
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

}
