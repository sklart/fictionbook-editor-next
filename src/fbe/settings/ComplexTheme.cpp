#include "stdafx.h"
#include "ComplexTheme.h"
#include "SettingsFileTransaction.h"
#include "../XmlSourceThemes.h"
#include "../../common/RuntimeLocalizationCommon.h"

#include <atlfile.h>
#include <algorithm>
#include <set>

namespace ComplexThemes
{
namespace
{
    constexpr auto kFormat = L"fbe-complex-theme";
    constexpr DWORD kMaxBytes = 64 * 1024;
    constexpr COLORREF kAutomatic = CLR_DEFAULT;

    bool ValidId(const std::wstring& value)
    {
        return !value.empty() && value.size() <= 64 &&
            std::all_of(value.begin(), value.end(), [](wchar_t ch) {
                return (ch >= L'a' && ch <= L'z') || (ch >= L'0' && ch <= L'9') || ch == L'-' || ch == L'_';
            });
    }

    class Reader
    {
        const std::wstring& m_text;
        size_t m_pos = 0;

        bool Take(wchar_t ch)
        {
            FbeRuntimeLocalization::JsonSkipWhitespace(m_text, m_pos);
            if(m_pos >= m_text.size() || m_text[m_pos] != ch) return false;
            ++m_pos;
            return true;
        }

    public:
        explicit Reader(const std::wstring& text) : m_text(text) {}

        template<class Member>
        bool Object(Member readMember, bool allowEmpty = false)
        {
            // Only objects declared by the schema are entered. Member handlers
            // are finite and never recurse into arbitrary JSON values.
            if(!Take(L'{')) return false;
            if(Take(L'}')) return allowEmpty;
            std::set<std::wstring> keys;
            do {
                std::wstring key;
                if(!Text(key, 64) || !keys.insert(key).second || !Take(L':') || !readMember(key))
                    return false;
            } while(Take(L','));
            return Take(L'}');
        }

        bool Text(std::wstring& value, size_t limit, bool multiline = false)
        {
            if(!FbeRuntimeLocalization::JsonParseString(m_text, m_pos, value) || value.size() > limit) return false;
            for(wchar_t ch : value) {
                if(multiline && (ch == L'\r' || ch == L'\n')) continue;
                if(ch < 0x20 || ch == 0x7f) return false;
            }
            return value.empty() || ::WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(),
                static_cast<int>(value.size()), nullptr, 0, nullptr, nullptr) > 0;
        }

        bool Number(int& value, int lower, int upper)
        {
            FbeRuntimeLocalization::JsonSkipWhitespace(m_text, m_pos);
            const size_t start = m_pos;
            value = 0;
            while(m_pos < m_text.size() && m_text[m_pos] >= L'0' && m_text[m_pos] <= L'9') {
                value = value * 10 + m_text[m_pos++] - L'0';
                if(value > upper) return false;
            }
            return m_pos != start && (m_pos - start == 1 || m_text[start] != L'0') && value >= lower;
        }

        bool Color(std::optional<COLORREF>& value, std::optional<COLORREF> automatic = std::nullopt)
        {
            std::wstring color;
            if(!Text(color, 9)) return false;
            if(automatic && color == L"automatic") {
                value = *automatic;
                return true;
            }
            if(color.size() != 7 || color.front() != L'#') return false;
            int channels[3] = {};
            for(size_t channel = 0; channel < 3; ++channel) {
                const int hi = FbeRuntimeLocalization::JsonHexValue(color[1 + 2 * channel]);
                const int lo = FbeRuntimeLocalization::JsonHexValue(color[2 + 2 * channel]);
                if(hi < 0 || lo < 0) return false;
                channels[channel] = hi * 16 + lo;
            }
            value = RGB(channels[0], channels[1], channels[2]);
            return true;
        }

        bool Finished()
        {
            FbeRuntimeLocalization::JsonSkipWhitespace(m_text, m_pos);
            return m_pos == m_text.size();
        }
    };

    const wchar_t* InterfaceRole(size_t i) { return ThemeManager::CustomPaletteRoleId(static_cast<ThemeColorRole>(i)); }
    const wchar_t* XmlRole(size_t i) { return XmlSourceThemes::StyleTokenId(static_cast<XmlSrcStyleToken>(i)); }

    template<size_t Count>
    bool ReadColors(Reader& reader, Colors<Count>& colors, const wchar_t* (*roleId)(size_t), bool isInterface = false)
    {
        return reader.Object([&](const std::wstring& name) {
            for(size_t i = 0; i < Count; ++i)
                if(name == roleId(i)) {
                    const bool calculated = isInterface && ThemeManager::SupportsAutomaticPaletteColor(static_cast<ThemeColorRole>(i));
                    return reader.Color(colors[i], calculated ? std::optional<COLORREF>(ThemeManager::AutomaticPaletteColor) : std::nullopt);
                }
            return false;
        }, isInterface);
    }

    bool ReadBody(Reader& reader, Body& body)
    {
        return reader.Object([&](const std::wstring& key) {
            if(key == L"text") return reader.Color(body.text, kAutomatic);
            if(key == L"background") return reader.Color(body.background, kAutomatic);
            return false;
        });
    }

    bool ReadXml(Reader& reader, Xml& xml)
    {
        return reader.Object([&](const std::wstring& key) {
            if(key == L"base") {
                auto& id = xml.baseId.emplace();
                return reader.Text(id, 64) && ValidId(id);
            }
            if(key == L"colors") return ReadColors(reader, xml.colors, XmlRole);
            return false;
        });
    }

    bool ReadFonts(Reader& reader, Fonts& fonts)
    {
        return reader.Object([&](const std::wstring& key) {
            if(key == L"bodyFamily") return reader.Text(fonts.bodyFamily.emplace(), LF_FACESIZE - 1);
            if(key == L"bodySize") return reader.Number(fonts.bodySize.emplace(), 6, 72);
            if(key == L"xmlSize") return reader.Number(fonts.xmlSize.emplace(), 6, 72);
            if(key == L"xmlFamily") return reader.Text(fonts.xmlFamily.emplace(), LF_FACESIZE - 1);
            return false;
        });
    }

    bool ReadVariant(Reader& reader, Variant& variant)
    {
        return reader.Object([&](const std::wstring& key) {
            // An empty interface component selects the variant's inherited palette.
            if(key == L"interface") return ReadColors(reader, variant.interfaceColors.emplace(), InterfaceRole, true);
            if(key == L"body") return ReadBody(reader, variant.body.emplace());
            if(key == L"xml") return ReadXml(reader, variant.xml.emplace());
            if(key == L"fonts") return ReadFonts(reader, variant.fonts.emplace());
            if(key == L"description") return reader.Object([&](const std::wstring& member) {
                std::wstring layout;
                if(member != L"layout" || !reader.Text(layout, 7)) return false;
                if(layout == L"classic") variant.descriptionLayout = DescriptionLayout::Classic;
                else if(layout == L"modern") variant.descriptionLayout = DescriptionLayout::Modern;
                else return false;
                return true;
            });
            return false;
        }, true);
    }

    class Writer
    {
        std::wstring& m_text;
        size_t m_depth;
        bool m_first = true;

        void Quote(const std::wstring& value)
        {
            m_text += L'"';
            for(wchar_t ch : value) {
                if(ch == L'"' || ch == L'\\') m_text += L'\\';
                if(ch == L'\n') m_text += L"\\n";
                else if(ch == L'\r') m_text += L"\\r";
                else m_text += ch;
            }
            m_text += L'"';
        }

        void Key(const wchar_t* name)
        {
            if(!m_first) m_text += L',';
            m_first = false;
            m_text += L'\n';
            m_text.append((m_depth + 1) * 2, L' ');
            Quote(name);
            m_text += L": ";
        }

    public:
        explicit Writer(std::wstring& text, size_t depth = 0) : m_text(text), m_depth(depth) { m_text += L'{'; }
        void Close()
        {
            if(!m_first) {
                m_text += L'\n';
                m_text.append(m_depth * 2, L' ');
            }
            m_text += L'}';
        }
        Writer(const Writer&) = delete;
        Writer& operator=(const Writer&) = delete;

        template<class Function>
        void Object(const wchar_t* name, Function write)
        {
            Key(name);
            Writer object(m_text, m_depth + 1);
            write(object);
            object.Close();
        }

        void Text(const wchar_t* name, const std::wstring& value) { Key(name); Quote(value); }
        void Number(const wchar_t* name, int value) { Key(name); m_text += std::to_wstring(value); }

        void Color(const wchar_t* name, std::optional<COLORREF> color, std::optional<COLORREF> automatic = std::nullopt)
        {
            if(!color) return;
            if(automatic && *color == *automatic) Text(name, L"automatic");
            else if(*color <= 0xffffff) {
                wchar_t hex[8] = {};
                swprintf_s(hex, L"#%02X%02X%02X", GetRValue(*color), GetGValue(*color), GetBValue(*color));
                Text(name, hex);
            } else Text(name, L"");
        }
    };

    template<size_t Count>
    void WriteColors(Writer& object, const Colors<Count>& colors, const wchar_t* (*roleId)(size_t))
    {
        for(size_t i = 0; i < Count; ++i) object.Color(roleId(i), colors[i]);
    }

    void WriteVariant(Writer& object, const Variant& variant)
    {
        if(variant.interfaceColors) object.Object(L"interface", [&](Writer& colors) {
            for(int role = 0; role < THEME_COLOR_COUNT; ++role) {
                const bool calculated = ThemeManager::SupportsAutomaticPaletteColor(static_cast<ThemeColorRole>(role));
                colors.Color(InterfaceRole(role), (*variant.interfaceColors)[role],
                    calculated ? std::optional<COLORREF>(ThemeManager::AutomaticPaletteColor) : std::nullopt);
            }
        });
        if(variant.body) object.Object(L"body", [&](Writer& body) {
            body.Color(L"text", variant.body->text, kAutomatic);
            body.Color(L"background", variant.body->background, kAutomatic);
        });
        if(variant.descriptionLayout) object.Object(L"description", [&](Writer& description) {
            switch(*variant.descriptionLayout) {
            case DescriptionLayout::Classic: description.Text(L"layout", L"classic"); break;
            case DescriptionLayout::Modern: description.Text(L"layout", L"modern"); break;
            }
        });
        if(variant.xml) object.Object(L"xml", [&](Writer& xml) {
            if(variant.xml->baseId) xml.Text(L"base", *variant.xml->baseId);
            if(std::any_of(variant.xml->colors.begin(), variant.xml->colors.end(), [](const auto& color) { return color.has_value(); }))
                xml.Object(L"colors", [&](Writer& colors) { WriteColors(colors, variant.xml->colors, XmlRole); });
        });
        if(variant.fonts) object.Object(L"fonts", [&](Writer& fonts) {
            if(variant.fonts->bodyFamily) fonts.Text(L"bodyFamily", *variant.fonts->bodyFamily);
            if(variant.fonts->bodySize) fonts.Number(L"bodySize", *variant.fonts->bodySize);
            if(variant.fonts->xmlSize) fonts.Number(L"xmlSize", *variant.fonts->xmlSize);
            if(variant.fonts->xmlFamily) fonts.Text(L"xmlFamily", *variant.fonts->xmlFamily);
        });
    }
}

void CopyInterfaceColors(const Colors<THEME_COLOR_COUNT>& from, ThemeManager::CustomPaletteColors& to)
{
    for(int role = 0; role < THEME_COLOR_COUNT; ++role) {
        to.present[role] = from[role].has_value();
        to.colors[role] = from[role].value_or(0);
    }
}

const Variant* SelectVariant(const Theme& theme, Appearance appearance, bool windowsDark)
{
    const bool dark = appearance == Appearance::Dark || (appearance == Appearance::System && windowsDark);
    const auto& preferred = dark ? theme.dark : theme.light;
    const auto& fallback = dark ? theme.light : theme.dark;
    return preferred ? &*preferred : fallback ? &*fallback : nullptr;
}

bool Parse(const std::wstring& json, Theme& theme, std::wstring& error)
{
    error.clear();
    if(json.empty() || json.size() > kMaxBytes) {
        error = L"Complex theme is empty or too large.";
        return false;
    }
    Reader reader(json);
    Theme candidate;
    std::wstring format;
    int version = 0;
    const bool valid = reader.Object([&](const std::wstring& key) {
        if(key == L"format") return reader.Text(format, 32);
        if(key == L"version") return reader.Number(version, 1, 1);
        if(key == L"id") return reader.Text(candidate.id, 64) && ValidId(candidate.id);
        if(key == L"name") return reader.Text(candidate.name, 100) &&
            candidate.name.find_first_not_of(L' ') != std::wstring::npos;
        if(key == L"author") return reader.Text(candidate.author, 100);
        if(key == L"description") return reader.Text(candidate.description, 1000, true);
        if(key == L"variants") return reader.Object([&](const std::wstring& variant) {
            if(variant == L"light") return ReadVariant(reader, candidate.light.emplace());
            if(variant == L"dark") return ReadVariant(reader, candidate.dark.emplace());
            return false;
        });
        return false;
    });
    if(!valid || !reader.Finished() || format != kFormat || version != 1 || candidate.id.empty() ||
        candidate.name.empty() || (!candidate.light && !candidate.dark)) {
        error = L"Invalid complex theme document.";
        return false;
    }
    theme = std::move(candidate);
    return true;
}

bool Serialize(const Theme& theme, std::wstring& json, std::wstring& error)
{
    std::wstring text;
    {
        Writer root(text);
        root.Text(L"format", kFormat);
        root.Number(L"version", 1);
        root.Text(L"id", theme.id);
        root.Text(L"name", theme.name);
        if(!theme.author.empty()) root.Text(L"author", theme.author);
        if(!theme.description.empty()) root.Text(L"description", theme.description);
        root.Object(L"variants", [&](Writer& variants) {
            if(theme.light) variants.Object(L"light", [&](Writer& light) { WriteVariant(light, *theme.light); });
            if(theme.dark) variants.Object(L"dark", [&](Writer& dark) { WriteVariant(dark, *theme.dark); });
        });
        root.Close();
    }
    text += L'\n';
    Theme checked;
    if(!Parse(text, checked, error)) return false;
    const int size = ::WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(),
        static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    if(size <= 0 || static_cast<DWORD>(size) > kMaxBytes) {
        error = L"Complex theme is too large in UTF-8.";
        return false;
    }
    json = std::move(text);
    return true;
}

bool Load(const CString& path, Theme& theme, std::wstring& error)
{
    CAtlFile file;
    ULONGLONG size = 0;
    BY_HANDLE_FILE_INFORMATION info = {};
    if(FAILED(file.Create(path, GENERIC_READ, FILE_SHARE_READ, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT)) ||
        !::GetFileInformationByHandle(file, &info) || (info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) ||
        FAILED(file.GetSize(size)) || size == 0 || size > kMaxBytes) {
        error = L"Could not open complex theme or file size is invalid.";
        return false;
    }
    std::string bytes(static_cast<size_t>(size), '\0');
    DWORD read = 0;
    if(FAILED(file.Read(bytes.data(), static_cast<DWORD>(size), read)) || read != static_cast<DWORD>(size)) {
        error = L"Could not read complex theme.";
        return false;
    }
    const int offset = bytes.compare(0, 3, "\xef\xbb\xbf") == 0 ? 3 : 0;
    const int length = static_cast<int>(size) - offset;
    const int chars = ::MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes.data() + offset, length, nullptr, 0);
    std::wstring text(static_cast<size_t>(chars), L'\0');
    if(chars <= 0 || ::MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
        bytes.data() + offset, length, text.data(), chars) != chars) {
        error = L"Complex theme must contain valid UTF-8.";
        return false;
    }
    return Parse(text, theme, error);
}

static bool PrepareExport(const CString& path, const Theme& theme, bool overwrite,
    SettingsFileTransaction& files, std::wstring& error)
{
    std::wstring json;
    if(!Serialize(theme, json, error)) return false;
    const int size = ::WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, json.data(),
        static_cast<int>(json.size()), nullptr, 0, nullptr, nullptr);
    std::string bytes(static_cast<size_t>(size), '\0');
    if(size <= 0 || ::WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, json.data(),
        static_cast<int>(json.size()), bytes.data(), size, nullptr, nullptr) != size) {
        error = L"Could not encode complex theme.";
        return false;
    }
    const CString temporary = SettingsFileTransaction::Temporary(path);
    if(temporary.IsEmpty()) {
        error = L"Could not stage complex theme.";
        return false;
    }
    files.Add(path, temporary, !overwrite);
    {
        CAtlFile file;
        DWORD written = 0;
        if(FAILED(file.Create(temporary, GENERIC_WRITE, 0, CREATE_ALWAYS)) ||
            FAILED(file.Write(bytes.data(), static_cast<DWORD>(size), &written)) || written != static_cast<DWORD>(size)) {
            error = L"Could not write complex theme.";
            return false;
        }
    }
    return true;
}

bool Export(const CString& path, const Theme& theme, bool overwrite, std::wstring& error)
{
    SettingsFileTransaction files;
    if(!PrepareExport(path, theme, overwrite, files, error)) return false;
    if(!files.Commit()) {
        error = L"Could not replace the destination theme.";
        return false;
    }
    return true;
}

static CString ProfileFileName(const std::wstring& id) { return CString(id.c_str()) + L".fbestyle"; }

ProfileIdStatus GetProfileIdStatus(const std::wstring& id)
{
    if(!ValidId(id)) return ProfileIdStatus::Unavailable;
    CString directory;
    std::wstring error;
    if(!ThemeManager::GetProfilePaletteDirectory(directory, false, error)) {
        // The helper fills in the directory even if the profile has not
        // created its themes folder yet. A reparse point is never available.
        if(directory.IsEmpty() || ::GetFileAttributesW(directory) != INVALID_FILE_ATTRIBUTES) return ProfileIdStatus::Unavailable;
        const DWORD code = ::GetLastError();
        return code == ERROR_FILE_NOT_FOUND || code == ERROR_PATH_NOT_FOUND ?
            ProfileIdStatus::Available : ProfileIdStatus::Unavailable;
    }
    const CString path = directory + L"\\" + ProfileFileName(id);
    if(::GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES) return ProfileIdStatus::Reserved;
    return ::GetLastError() == ERROR_FILE_NOT_FOUND ? ProfileIdStatus::Available : ProfileIdStatus::Unavailable;
}

bool PrepareProfileImport(const Theme& theme, SettingsFileTransaction& files, std::wstring& error)
{
    if(!ValidId(theme.id)) {
        error = L"Invalid complex theme ID.";
        return false;
    }
    CString directory;
    if(!ThemeManager::GetProfilePaletteDirectory(directory, true, error)) return false;
    return PrepareExport(directory + L"\\" + ProfileFileName(theme.id), theme, false, files, error);
}

static bool FindUnchangedProfileTheme(const Theme& original, const std::wstring& originalJson,
    CString& path, std::wstring& error)
{
    CString directory;
    if(!ThemeManager::GetProfilePaletteDirectory(directory, false, error)) return false;
    path = directory + L"\\" + ProfileFileName(original.id);
    const DWORD attributes = ::GetFileAttributesW(path);
    Theme current;
    std::wstring currentJson;
    if(attributes == INVALID_FILE_ATTRIBUTES || (attributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) ||
        !Load(path, current, error) || !Serialize(current, currentJson, error) || currentJson != originalJson) {
        error = L"The complex theme has changed on disk.";
        return false;
    }
    return true;
}

bool PrepareProfileUpdate(const Theme& theme, const Theme& original, SettingsFileTransaction& files, std::wstring& error)
{
    if(theme.id != original.id || !ValidId(theme.id)) {
        error = L"Invalid complex theme ID.";
        return false;
    }
    std::wstring updatedJson, originalJson;
    if(!Serialize(theme, updatedJson, error) || !Serialize(original, originalJson, error)) return false;
    if(updatedJson == originalJson) return true;

    CString path;
    return FindUnchangedProfileTheme(original, originalJson, path, error) &&
        PrepareExport(path, theme, true, files, error);
}

bool PrepareProfileDelete(const Theme& original, SettingsFileTransaction& files, std::wstring& error)
{
    std::wstring json;
    CString path;
    if(!Serialize(original, json, error) || !FindUnchangedProfileTheme(original, json, path, error)) return false;
    files.Add(path);
    return true;
}

bool LoadProfile(const std::wstring& id, Theme& theme, std::wstring& error)
{
    if(!ValidId(id)) return false;
    CString directory;
    if(!ThemeManager::GetProfilePaletteDirectory(directory, false, error)) return false;
    const CString path = directory + L"\\" + ProfileFileName(id);
    const DWORD attributes = ::GetFileAttributesW(path);
    if(attributes == INVALID_FILE_ATTRIBUTES || (attributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))) return false;
    return Load(path, theme, error) && theme.id == id;
}

std::vector<Theme> ListProfile()
{
    std::vector<Theme> themes;
    CString directory;
    std::wstring error;
    if(!ThemeManager::GetProfilePaletteDirectory(directory, false, error)) return themes;
    WIN32_FIND_DATAW entry = {};
    const HANDLE search = ::FindFirstFileW(directory + L"\\*.fbestyle", &entry);
    if(search == INVALID_HANDLE_VALUE) return themes;
    do {
        if(entry.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) continue;
        Theme loaded;
        if(Load(directory + L"\\" + entry.cFileName, loaded, error) &&
            ProfileFileName(loaded.id).CompareNoCase(entry.cFileName) == 0)
            themes.push_back(std::move(loaded));
    } while(::FindNextFileW(search, &entry));
    ::FindClose(search);
    std::sort(themes.begin(), themes.end(), [](const Theme& left, const Theme& right) { return left.id < right.id; });
    return themes;
}
}
