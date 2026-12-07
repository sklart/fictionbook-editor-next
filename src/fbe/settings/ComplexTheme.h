#pragma once

#include "../Settings.h"
#include "../ThemeManager.h"

#include <array>
#include <optional>
#include <string>
#include <vector>

namespace ComplexThemes
{
    template<size_t Count>
    using Colors = std::array<std::optional<COLORREF>, Count>;

    struct Body
    {
        std::optional<COLORREF> text, background;
    };

    enum class DescriptionLayout { Classic, Modern };

    struct Xml
    {
        std::optional<std::wstring> baseId;
        Colors<XML_SRC_STYLE_TOKEN_COUNT> colors;
    };

    struct Fonts
    {
        std::optional<std::wstring> bodyFamily, xmlFamily;
        std::optional<int> bodySize, xmlSize;
    };

    struct Variant
    {
        std::optional<Colors<THEME_COLOR_COUNT>> interfaceColors;
        std::optional<Body> body;
        std::optional<DescriptionLayout> descriptionLayout;
        std::optional<Xml> xml;
        std::optional<Fonts> fonts;
    };

    struct Theme
    {
        std::wstring id, name, author, description;
        std::optional<Variant> light, dark;
    };

    enum class Appearance { System, Light, Dark };

    void CopyInterfaceColors(const Colors<THEME_COLOR_COUNT>& from, ThemeManager::CustomPaletteColors& to);
    const Variant* SelectVariant(const Theme& theme, Appearance appearance, bool windowsDark);
    bool Parse(const std::wstring& json, Theme& theme, std::wstring& error);
    bool Serialize(const Theme& theme, std::wstring& json, std::wstring& error);
    bool Load(const CString& path, Theme& theme, std::wstring& error);
    bool Export(const CString& path, const Theme& theme, bool overwrite, std::wstring& error);
    enum class ProfileIdStatus { Available, Reserved, Unavailable };
    ProfileIdStatus GetProfileIdStatus(const std::wstring& id);
    bool PrepareProfileImport(const Theme& theme, SettingsFileTransaction& files, std::wstring& error);
    bool PrepareProfileUpdate(const Theme& theme, const Theme& original, SettingsFileTransaction& files, std::wstring& error);
    bool PrepareProfileDelete(const Theme& original, SettingsFileTransaction& files, std::wstring& error);
    bool LoadProfile(const std::wstring& id, Theme& theme, std::wstring& error);
    std::vector<Theme> ListProfile();
}
