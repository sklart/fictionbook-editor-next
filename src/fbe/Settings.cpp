#include "stdafx.h"
#include "XmlSourceThemes.h"
#include "settings\\SettingsNormalization.h"
#include "settings\\SettingsDefaults.h"
#include "settings\\hotkeys\\HotkeyStore.h"
#include "settings\\hotkeys\\HotkeyDefaults.h"
#include "settings\\words\\WordsStore.h"
#include "settings\\SettingsStore.h"
#include "settings/ComplexTheme.h"

#include "Settings.h"
#include "source/ui/SourceEditorConfig.h"
#include "RuntimeLocalization.h"

extern CSettings _Settings;

CSettings::CSettings():m_need_restart(false), keycodes(0)
{

}

CSettings::~CSettings()
{
}

void CSettings::Init()
{
	FbeSettings::Store::InitializeRegistry(m_key, m_key_path);
}

CString NormalizeScriptsFolderStoredPath(const CString& sourcePath)
{
	return FbeSettings::NormalizeScriptsFolderStoredPath(sourcePath);
}

CString ResolveScriptsFolderPath(const CString& storedPath)
{
	return FbeSettings::ResolveScriptsFolderPath(storedPath);
}

void CSettings::InitHotkeyGroups()
{
	FbeSettings::Hotkeys::BuildDefaults(m_hotkey_groups, m_interface_lang_id, GetNBSPChar());
}

void CSettings::Close()
{
	FbeSettings::Store::CloseRegistry(m_key);
}

void CSettings::Save()
{
	if(!m_saveSuppressed)
	{
		CString error;
		if(!TrySave(error))
		{
			CString message = FbeLoadRuntimeStringByKey(L"fbe.settings.save_failed", L"Could not save settings files. Check file access and free disk space.");
			if(!error.IsEmpty()) message += L"\n\n" + error;
			U::MessageBox(::GetActiveWindow(), message, FbeLoadRuntimeStringByKey(L"fbe.settings.validation.caption", L"Settings"), MB_OK | MB_ICONERROR);
		}
	}
}

bool CSettings::TrySave(CString& error)
{
	return FbeSettings::Store::Save(*this, error);
}

void CSettings::Load()
{
	FbeSettings::Store::Load(*this);
}

CHotkeysGroup* CSettings::GetGroupByName(const CString& name)
{
	return FbeSettings::Hotkeys::FindGroup(m_hotkey_groups, name);
}

CHotkey* CSettings::GetHotkeyByName(const CString& name, CHotkeysGroup& group)
{
	return FbeSettings::Hotkeys::FindHotkey(group, name);
}

void CSettings::SaveHotkeyGroups()
{
	FbeSettings::Hotkeys::Save(m_hotkey_groups);
}

void CSettings::LoadHotkeyGroups()
{
	FbeSettings::Hotkeys::Load(m_hotkey_groups, keycodes);
}

bool CSettings::KeepEncoding()const
{
	return m_keep_encoding;
}
bool CSettings::XmlSrcWrap()const
{
	return m_xml_src_wrap;
}
bool CSettings::XmlSrcSyntaxHL()const
{
	return m_xml_src_syntaxHL;
}
DWORD CSettings::GetXmlSrcColorPalette()const
{
	if(m_xml_src_color_palette == XML_SRC_COLOR_PALETTE_LEGACY_CONTRAST)
		return XML_SRC_COLOR_PALETTE_FBE_LIGHT;
	if(m_xml_src_color_palette == XML_SRC_COLOR_PALETTE_LEGACY_HIGH_CONTRAST_DARK)
		return XML_SRC_COLOR_PALETTE_FBE_DARK;
	if(m_xml_src_color_palette == XML_SRC_COLOR_PALETTE_FBE_HIGH_CONTRAST_LIGHT)
		return XML_SRC_COLOR_PALETTE_FBE_LIGHT;
	if(m_xml_src_color_palette == XML_SRC_COLOR_PALETTE_FBE_HIGH_CONTRAST_DARK)
		return XML_SRC_COLOR_PALETTE_FBE_DARK;
	return m_xml_src_color_palette <= XML_SRC_COLOR_PALETTE_FBE_HIGH_CONTRAST_DARK
		? m_xml_src_color_palette : XML_SRC_COLOR_PALETTE_FBE_LIGHT;
}
CString CSettings::GetXmlSrcThemeId()const
{
	return XmlSourceThemes::NormalizeThemeId(m_xml_src_theme_id);
}
CString CSettings::GetStoredXmlSrcThemeId()const
{
	return m_xml_src_theme_id;
}
InterfaceTheme CSettings::GetInterfaceTheme()const { return m_interface_theme; }
DWORD CSettings::GetXmlSrcDefaultColor(DWORD palette, XmlSrcColorGroup group)
{
	static const XmlSrcStyleToken tokens[XML_SRC_COLOR_GROUP_COUNT] = {
		XML_SRC_STYLE_XML_TEXT,
		XML_SRC_STYLE_XML_TAG_NAME,
		XML_SRC_STYLE_XML_ATTRIBUTE_NAME,
		XML_SRC_STYLE_XML_ATTRIBUTE_VALUE,
		XML_SRC_STYLE_XML_COMMENT,
		XML_SRC_STYLE_EDITOR_BACKGROUND,
	};
	return GetXmlSrcThemeColor(palette,
		tokens[group < XML_SRC_COLOR_GROUP_COUNT ? group : XML_SRC_COLOR_TEXT]);
}

DWORD CSettings::GetXmlSrcThemeColor(DWORD palette, XmlSrcStyleToken token)
{
	return GetXmlSrcThemeColor(palette, token, ThemeManager::IsDark());
}

DWORD CSettings::GetXmlSrcThemeColor(DWORD palette, XmlSrcStyleToken token, bool dark)
{
	if(palette == XML_SRC_COLOR_PALETTE_SYSTEM)
	{
		// Source → Automatic follows the effective FBE interface theme.
		palette = dark
			? XML_SRC_COLOR_PALETTE_FBE_DARK
			: XML_SRC_COLOR_PALETTE_FBE_LIGHT;
	}
	// Старые значения 1 и 4 больше не отображаются в списке схем. Если они
	// сохранены ранней сборкой, безопасно переводим их в ближайшие FBE-темы.
	if(palette == XML_SRC_COLOR_PALETTE_LEGACY_CONTRAST)
		palette = XML_SRC_COLOR_PALETTE_FBE_LIGHT;
	else if(palette == XML_SRC_COLOR_PALETTE_LEGACY_HIGH_CONTRAST_DARK)
		palette = XML_SRC_COLOR_PALETTE_FBE_DARK;
	else if(palette == XML_SRC_COLOR_PALETTE_FBE_HIGH_CONTRAST_LIGHT)
		palette = XML_SRC_COLOR_PALETTE_FBE_LIGHT;
	else if(palette == XML_SRC_COLOR_PALETTE_FBE_HIGH_CONTRAST_DARK)
		palette = XML_SRC_COLOR_PALETTE_FBE_DARK;
	else if(palette > XML_SRC_COLOR_PALETTE_FBE_HIGH_CONTRAST_DARK)
		palette = XML_SRC_COLOR_PALETTE_FBE_LIGHT;
	if(token >= XML_SRC_STYLE_TOKEN_COUNT)
		token = XML_SRC_STYLE_EDITOR_FOREGROUND;

	DWORD color = 0;
	if(XmlSourceThemes::GetThemeColor(XmlSourceThemes::GetThemeIdForPalette(palette), token, color))
		return color;
	return RGB(32,34,36);

}
DWORD CSettings::GetXmlSrcColor(XmlSrcColorGroup group)const
{
	if(group >= XML_SRC_COLOR_GROUP_COUNT)
		group = XML_SRC_COLOR_TEXT;
	if(m_xml_src_colors[group] != XML_SRC_COLOR_DEFAULT)
		return m_xml_src_colors[group];

	static const XmlSrcStyleToken tokens[XML_SRC_COLOR_GROUP_COUNT] = {
		XML_SRC_STYLE_XML_TEXT,
		XML_SRC_STYLE_XML_TAG_NAME,
		XML_SRC_STYLE_XML_ATTRIBUTE_NAME,
		XML_SRC_STYLE_XML_ATTRIBUTE_VALUE,
		XML_SRC_STYLE_XML_COMMENT,
		XML_SRC_STYLE_EDITOR_BACKGROUND,
	};
	DWORD color = 0;
	if(XmlSourceThemes::GetThemeColor(GetXmlSrcThemeId(), tokens[group], color))
		return color;
	return GetXmlSrcDefaultColor(m_xml_src_color_palette, group);
}
bool CSettings::HasXmlSrcCustomColor(XmlSrcColorGroup group)const
{
	return group < XML_SRC_COLOR_GROUP_COUNT && m_xml_src_colors[group] != XML_SRC_COLOR_DEFAULT;
}
XmlSrcColorGroup CSettings::GetXmlSrcColorGroup(XmlSrcStyleToken token)
{
	switch(token)
	{
	case XML_SRC_STYLE_EDITOR_BACKGROUND:
		return XML_SRC_COLOR_BACKGROUND;
	case XML_SRC_STYLE_EDITOR_FOREGROUND:
	case XML_SRC_STYLE_XML_TEXT:
	case XML_SRC_STYLE_XML_ENTITY:
		return XML_SRC_COLOR_TEXT;
	case XML_SRC_STYLE_XML_TAG_NAME:
	case XML_SRC_STYLE_XML_TAG_DELIMITER:
		return XML_SRC_COLOR_TAG;
	case XML_SRC_STYLE_XML_ATTRIBUTE_NAME:
	case XML_SRC_STYLE_XML_NAMESPACE:
		return XML_SRC_COLOR_ATTRIBUTE;
	case XML_SRC_STYLE_XML_ATTRIBUTE_VALUE:
		return XML_SRC_COLOR_STRING;
	case XML_SRC_STYLE_XML_COMMENT:
		return XML_SRC_COLOR_COMMENT;
	default:
		return XML_SRC_COLOR_GROUP_COUNT;
	}
}

DWORD CSettings::GetXmlSrcStyleColor(XmlSrcStyleToken token)const
{
	return GetXmlSrcStyleColor(token, ThemeManager::IsDark());
}

DWORD CSettings::GetXmlSrcStyleColor(XmlSrcStyleToken token, bool dark) const
{
	if(const auto* variant = ActiveComplexVariant(ComplexAppearanceComponent::Xml);
		variant && variant->xml && token >= 0 && token < XML_SRC_STYLE_TOKEN_COUNT)
	{
		const auto& xml = *variant->xml;
		if(xml.colors[token]) return *xml.colors[token];
		if(xml.baseId) {
			const CString base(xml.baseId->c_str());
			if(base == XmlSourceThemes::NormalizeThemeId(base)) {
				DWORD color = 0;
				if(XmlSourceThemes::GetThemeColor(base, token, color)) return color;
				return GetXmlSrcThemeColor(XML_SRC_COLOR_PALETTE_SYSTEM, token, dark);
			}
		}
	}
	const XmlSrcColorGroup group = GetXmlSrcColorGroup(token);
	// Group colors are overrides only.  Without an override every token keeps
	// its own exact color from the selected .fbetheme.
	if(group < XML_SRC_COLOR_GROUP_COUNT && HasXmlSrcCustomColor(group))
		return m_xml_src_colors[group];
	DWORD color = 0;
	if(XmlSourceThemes::GetThemeColor(GetXmlSrcThemeId(), token, color))
		return color;
	return GetXmlSrcThemeColor(m_xml_src_color_palette, token, dark);
}

SourceEditorConfig CSettings::XmlEditorConfig() const
{
	return XmlEditorConfig(ThemeManager::IsDark());
}

SourceEditorConfig CSettings::XmlEditorConfig(bool dark) const
{
	SourceEditorConfig config;
	config.showEol = XmlSrcShowEOL();
	config.showWhitespace = XmlSrcShowSpace();
	config.wrap = XmlSrcWrap();
	config.showLineNumbers = XMLSrcShowLineNumbers();
	config.syntaxHighlight = XmlSrcSyntaxHL();
	config.showSpecialCharacters = XmlSrcShowSpecialChars();
	config.specialCharactersStyle = XmlSrcSpecialCharsStyle();
	config.tagHighlight = XmlSrcTagHL();
	config.tagHighlightFullTag = XmlSrcTagHighlightMode() != 0;
	config.tagHighlightAttributes = XmlSrcTagHighlightAttributes();
	config.tagHighlightErrors = XmlSrcTagHighlightErrors();
	config.fontName = GetSrcFont();
	config.fontSize = static_cast<int>(GetSrcFontSize());
	config.caret = GetCaretPreferences();
	static_assert(static_cast<int>(SourceEditorColorCount) == static_cast<int>(XML_SRC_STYLE_TOKEN_COUNT), "Source editor styles must match settings");
	for(int token = 0; token < XML_SRC_STYLE_TOKEN_COUNT; ++token)
		config.colors[token] = GetXmlSrcStyleColor(static_cast<XmlSrcStyleToken>(token), dark);
	return config;
}

bool CSettings::XmlSrcTagHL()const
{
	return m_xml_src_tagHL;
}
bool CSettings::XmlSrcShowEOL()const
{
	return m_xml_src_showEOL;
}
bool CSettings::XmlSrcShowSpace()const
{
	return m_xml_src_showSpace;
}
bool CSettings::XmlSrcShowSpecialChars()const
{
	return m_xml_src_showSpecialChars;
}
DWORD CSettings::XmlSrcSpecialCharsStyle()const
{
	return m_xml_src_specialCharsStyle;
}
bool CSettings::FastMode()const
{
	return m_fast_mode;
}

bool CSettings::ViewStatusBar()const
{
	return m_view_status_bar;
}

bool CSettings::ViewDocumentTree()const
{
	return m_view_doc_tree;
}

bool CSettings::DocumentTreeScripts()const
{
	return m_document_tree_scripts;
}

bool CSettings::RestoreFilePosition()const
{
	return m_restore_file_position;
}

bool CSettings::NeedRestart()const
{
	return m_need_restart;
}

DWORD CSettings::GetSearchOptions()const
{
	return m_search_options;
}
DWORD CSettings::GetFontSize()const
{
	const auto* variant = ActiveComplexVariant(ComplexAppearanceComponent::Fonts);
	if(variant && variant->fonts && variant->fonts->bodySize) return *variant->fonts->bodySize;
	return m_font_size;
}
CString CSettings::GetFont()const
{
	const auto* variant = ActiveComplexVariant(ComplexAppearanceComponent::Fonts);
	if(variant && variant->fonts && variant->fonts->bodyFamily)
		return variant->fonts->bodyFamily->empty() ? DEFAULT_FONT : variant->fonts->bodyFamily->c_str();
	return m_font;
}
CString CSettings::GetSrcFont()const
{
	const auto* variant = ActiveComplexVariant(ComplexAppearanceComponent::Fonts);
	if(variant && variant->fonts && variant->fonts->xmlFamily)
		return variant->fonts->xmlFamily->empty() ? DEFAULT_SRCFONT : variant->fonts->xmlFamily->c_str();
	return m_srcfont;
}
DWORD CSettings::GetSrcFontSize() const
{
	const auto* variant = ActiveComplexVariant(ComplexAppearanceComponent::Fonts);
	if(variant && variant->fonts) {
		if(variant->fonts->xmlSize) return *variant->fonts->xmlSize;
		// A legacy theme's single size applied to both editor surfaces.
		if(variant->fonts->bodySize) return *variant->fonts->bodySize;
	}
	return m_src_font_size ? m_src_font_size : m_font_size;
}
DWORD CSettings::XmlSrcTagHighlightMode()const { return m_xml_src_tagHL_mode; }
bool CSettings::XmlSrcTagHighlightAttributes()const { return m_xml_src_tagHL_attributes; }
bool CSettings::XmlSrcTagHighlightErrors()const { return m_xml_src_tagHL_errors; }
CString CSettings::GetEditorBackgroundKind()const { return m_editor_background_kind; }
CString CSettings::GetEditorBackgroundId()const { return m_editor_background_id; }
CString CSettings::GetEditorBackgroundCustomPath()const { return m_editor_background_custom_path; }
CString CSettings::GetEditorBackgroundLayout()const { return m_editor_background_layout; }
CaretPreferences CSettings::GetCaretPreferences()const { return m_caret_preferences; }
DWORD CSettings::GetSplitterPos()const
{
	return m_splitter_pos;
}
DWORD CSettings::GetFindResultsPaneHeight()const
{
	return m_find_results_pane_height;
}
bool CSettings::GetSettingsDialogGeometry(RECT& rect, UINT& dpi) const
{
	long left = 0, top = 0, right = 0, bottom = 0;
	unsigned int storedDpi = 0;
	if(swscanf_s(m_settings_dialog_geometry, L"%ld;%ld;%ld;%ld;%u",
		&left, &top, &right, &bottom, &storedDpi) != 5 ||
		right <= left || bottom <= top || storedDpi < 48 || storedDpi > 768)
		return false;
	rect = { left, top, right, bottom };
	dpi = storedDpi;
	return true;
}
bool CSettings::GetSettingsDialogManualSize() const
{
	return m_settings_dialog_manual_size;
}
CString CSettings::GetToolbarsSettings()const
{
	return m_toolbars_settings;
}
CString CSettings::GetScriptCommandIds()const
{
	return m_script_command_ids;
}
CString CSettings::GetFavoriteScripts() const
{
	return m_favorite_scripts;
}

CSize CSettings::GetScriptsToolbarCustomizeSize() const
{
	return CSize(static_cast<int>(m_scripts_toolbar_customize_width), static_cast<int>(m_scripts_toolbar_customize_height));
}
int CSettings::GetScriptIconSize() const { return static_cast<int>(m_script_icon_size); }
int CSettings::GetMainToolbarIconSize() const { return static_cast<int>(m_main_toolbar_icon_size); }
int CSettings::GetInterfaceIconScale() const { return static_cast<int>(m_interface_icon_scale); }
void CSettings::SetInterfaceIconScale(int percent)
{
	m_interface_icon_scale = percent >= 100 && percent <= 200 && percent % 25 == 0 ? static_cast<DWORD>(percent) : 0;
}
UINT CSettings::InterfaceIconDpi(UINT systemDpi) const
{
	return InterfaceIconDpi(systemDpi, GetInterfaceIconScale());
}
UINT CSettings::InterfaceIconDpi(UINT systemDpi, int percent)
{
	return percent ? static_cast<UINT>(::MulDiv(96, percent, 100)) : (systemDpi ? systemDpi : 96);
}
void CSettings::SetMainToolbarIconSize(int size, bool apply)
{
	m_main_toolbar_icon_size = size == 16 || size == 20 || size == 32 ? size : 24;
	if(apply) Save();
}
void CSettings::SetScriptIconSize(int size, bool apply)
{
	m_script_icon_size = size == 20 || size == 24 || size == 32 ? size : 16;
	if(apply) Save();
}
bool CSettings::GetScriptsToolbarCustomizePlacement(WINDOWPLACEMENT& wpl) const
{
	if(m_scripts_toolbar_customize_placement.length != sizeof(WINDOWPLACEMENT)) return false;
	wpl = m_scripts_toolbar_customize_placement;
	wpl.showCmd = SW_SHOWNORMAL;
	return true;
}
CString CSettings::GetKeyPath()const
{
	return m_key_path;
}

const CRegKey& CSettings::GetKey()const
{
	return m_key;
}

// SeNS
bool CSettings::GetUseSpellChecker()const
{
	return m_usespell_check;
}

bool CSettings::GetHighlightMisspells()const
{
	return m_highlght_check;
}

bool CSettings::GetCheckRussianYoUsage()const
{
	return m_check_russian_yo_usage;
}

CString CSettings::GetCustomDict()const
{
	return m_custom_dict;
}

DWORD CSettings::GetCustomDictCodepage()const
{
	return m_custom_dict_codepage;
}

CString CSettings::GetNBSPChar()const
{
	return m_nbsp_char;
}

CString CSettings::GetOldNBSPChar()const
{
	// В текстовом DOM неразрывный пробел хранится самим символом U+00A0,
	// а не XML-сущностью &nbsp;. Возвращаем фактическое предыдущее значение,
	// иначе первая замена после выбора другого обозначения ничего не меняет.
	return m_old_nbsp;
}

bool CSettings::GetChangeKeybLayout()const
{
	return m_change_kbd_layout_check;
}

DWORD CSettings::GetKeybLayout()const
{
	return m_keyb_layout;
}

bool CSettings::XMLSrcShowLineNumbers() const
{
	return m_show_line_numbers;
}

DWORD CSettings::GetImageType() const
{
	return m_image_type;
}

DWORD CSettings::GetJpegQuality() const
{
	return m_jpeg_quality;
}

DWORD CSettings::GetImageImportFormat() const { return m_image_import_format; }
DWORD CSettings::GetImageImportJpegQuality() const { return m_image_import_jpeg_quality; }
bool CSettings::GetImageImportKeepSupported() const { return m_image_import_keep_supported; }

///
bool CSettings::GetExtElementStyle(const CString& elem)const
{
	std::map<CString, bool>::const_iterator member = m_desc.elements.find(elem);
	if(member == m_desc.elements.end())
		return false;
	else return member->second;
}

bool CSettings::GetWindowPosition(WINDOWPLACEMENT &wpl)const
{
	if(m_wnd_placement.length != sizeof(WINDOWPLACEMENT))
		return false;

	wpl = m_wnd_placement;
	if(wpl.showCmd == SW_HIDE)
		wpl.showCmd = SW_SHOWNORMAL;
	return true;
}

bool CSettings::GetWordsDlgPosition(WINDOWPLACEMENT &wpl)const
{
	if(m_words_dlg_placement.length != sizeof(WINDOWPLACEMENT))
		return false;

	wpl = m_words_dlg_placement;
	if(wpl.showCmd == SW_HIDE)
		wpl.showCmd = SW_SHOWNORMAL;
	return true;
}

CString CSettings::GetDefaultEncoding()const
{
	return m_default_encoding;
}

DWORD CSettings::GetColorBG()const
{
	const auto* variant = ActiveComplexVariant(ComplexAppearanceComponent::Body);
	return variant && variant->body ? variant->body->background.value_or(m_collorBG) : m_collorBG;
}

DWORD CSettings::GetColorFG()const
{
	const auto* variant = ActiveComplexVariant(ComplexAppearanceComponent::Body);
	return variant && variant->body ? variant->body->text.value_or(m_collorFG) : m_collorFG;
}

CString CSettings::GetDescriptionLayout()const
{
	const auto* variant = ActiveComplexVariant(ComplexAppearanceComponent::Description);
	if(variant && variant->descriptionLayout)
		return *variant->descriptionLayout == ComplexThemes::DescriptionLayout::Classic ? L"classic" : L"modern";
	return m_description_layout;
}

void CSettings::SetDescriptionLayout(const CString& value)
{
	const CString layout = value == L"classic" ? L"classic" : L"modern";
	if(m_description_layout != layout) SetComplexAppearanceId(ComplexAppearanceComponent::Description, {});
	m_description_layout = layout;
}

const ComplexThemes::Variant* CSettings::ActiveComplexVariant(ComplexAppearanceComponent component) const
{
	const auto& link = m_complexAppearance[static_cast<size_t>(component)];
	return link.theme ? ComplexThemes::SelectVariant(*link.theme, ComplexThemes::Appearance::System, ThemeManager::IsSystemDark()) : nullptr;
}

CString CSettings::GetComplexAppearanceId(ComplexAppearanceComponent component) const
{
	return m_complexAppearance[static_cast<size_t>(component)].id;
}

void CSettings::SetComplexAppearanceId(ComplexAppearanceComponent component, const CString& id)
{
	auto& link = m_complexAppearance[static_cast<size_t>(component)];
	if(link.id == id) return;
	link.id = id.GetLength() <= 64 ? id : CString();
	link.theme.reset();
	if(link.id.IsEmpty()) return;
	const auto existing = std::find_if(m_complexAppearance.begin(), m_complexAppearance.end(),
		[&](const ComplexAppearanceLink& value) { return value.id == link.id && value.theme; });
	if(existing != m_complexAppearance.end()) link.theme = existing->theme;
	else {
		auto theme = std::make_shared<ComplexThemes::Theme>();
		std::wstring error;
		if(ComplexThemes::LoadProfile(link.id.GetString(), *theme, error)) link.theme = std::move(theme);
	}
}

void CSettings::ReloadComplexAppearance()
{
	auto previous = std::move(m_complexAppearance);
	m_complexAppearance = {};
	for(size_t i = 0; i < previous.size(); ++i)
		SetComplexAppearanceId(static_cast<ComplexAppearanceComponent>(i), previous[i].id);
}

DWORD CSettings::GetInterfaceLanguageID()const
{
	return FbeSettings::NormalizeInterfaceLanguageID(m_interface_lang_id);
}

DWORD CSettings::GetEffectiveInterfaceLanguageID()const
{
	const DWORD langId = GetInterfaceLanguageID();
	if(langId != FBE_INTERFACE_LANGUAGE_AUTO)
		return langId;

	wchar_t localeName[LOCALE_NAME_MAX_LENGTH] = {};
	if(::GetUserDefaultLocaleName(localeName, _countof(localeName)) > 0)
		return FbeSettings::InterfaceLanguageFromLocaleName(localeName);

	return FbeSettings::NormalizeInterfaceLanguageID(PRIMARYLANGID(GetUserDefaultLangID()));
}

CString CSettings::GetInterfaceLocaleName()const
{
	if(m_interface_lang_id == FBE_INTERFACE_LANGUAGE_AUTO)
	{
		wchar_t localeName[LOCALE_NAME_MAX_LENGTH] = {};
		if(::GetUserDefaultLocaleName(localeName, _countof(localeName)) > 0 && localeName[0] != 0)
		{
			if(::lstrcmpiW(localeName, L"en-US") == 0 || ::lstrcmpiW(localeName, L"ru-RU") == 0 ||
				::lstrcmpiW(localeName, L"uk-UA") == 0 || ::lstrcmpiW(localeName, L"de-DE") == 0 ||
				::lstrcmpiW(localeName, L"fr-FR") == 0 || ::lstrcmpiW(localeName, L"es-ES") == 0 ||
				::lstrcmpiW(localeName, L"it-IT") == 0 || ::lstrcmpiW(localeName, L"pl-PL") == 0 ||
				::lstrcmpiW(localeName, L"pt-PT") == 0 || ::lstrcmpiW(localeName, L"nl-NL") == 0 ||
				::lstrcmpiW(localeName, L"cs-CZ") == 0 || ::lstrcmpiW(localeName, L"bg-BG") == 0)
				return localeName;
		}
		return L"en-US";
	}

	switch(GetInterfaceLanguageID())
	{
	case FBE_INTERFACE_LANGUAGE_RUSSIAN:
		return L"ru-RU";
	case FBE_INTERFACE_LANGUAGE_UKRAINIAN:
		return L"uk-UA";
	case FBE_INTERFACE_LANGUAGE_GERMAN:
		return L"de-DE";
	case FBE_INTERFACE_LANGUAGE_FRENCH:
		return L"fr-FR";
	case FBE_INTERFACE_LANGUAGE_SPANISH:
		return L"es-ES";
	case FBE_INTERFACE_LANGUAGE_ITALIAN:
		return L"it-IT";
	case FBE_INTERFACE_LANGUAGE_POLISH:
		return L"pl-PL";
	case FBE_INTERFACE_LANGUAGE_PORTUGUESE:
		return L"pt-PT";
	case FBE_INTERFACE_LANGUAGE_DUTCH:
		return L"nl-NL";
	case FBE_INTERFACE_LANGUAGE_CZECH:
		return L"cs-CZ";
	case FBE_INTERFACE_LANGUAGE_BULGARIAN:
		return L"bg-BG";
	case FBE_INTERFACE_LANGUAGE_ENGLISH:
	default:
		return L"en-US";
	}
}

CString CSettings::GetLocalizedGenresFileName()const
{
	switch(GetEffectiveInterfaceLanguageID())
	{
	case FBE_INTERFACE_LANGUAGE_RUSSIAN:
		return L"genres.rus.txt";
	case FBE_INTERFACE_LANGUAGE_UKRAINIAN:
		return L"genres.ukr.txt";
	default:
		return L"genres.txt";
	}
}

DWORD CSettings::StatusBarPanes()const
{
	return m_status_bar_panes;
}

CString CSettings::GetKeyboardLayoutId() const { return m_keyboard_layout_id; }

GenreCatalog CSettings::GetGenreCatalog()const
{
	return m_genre_catalog;
}

CString CSettings::GetGenreCatalogFileName()const
{
	if(m_genre_catalog != GenreCatalog::Librusec)
		return GetLocalizedGenresFileName();

	// Old distributions only shipped a Ukrainian standard table.
	// The resolver tries the localized Librusec resource in Lang first.
	switch(GetEffectiveInterfaceLanguageID())
	{
	case FBE_INTERFACE_LANGUAGE_RUSSIAN:
		return L"genres.rus.librusec.txt";
	case FBE_INTERFACE_LANGUAGE_UKRAINIAN:
		return L"genres.ukr.txt";
	default:
		return L"genres.librusec.txt";
	}
}

CString CSettings::GetGenreCatalogLegacyFileName()const
{
	if(m_genre_catalog != GenreCatalog::Librusec)
		return CString();

	switch(GetEffectiveInterfaceLanguageID())
	{
	case FBE_INTERFACE_LANGUAGE_RUSSIAN:
		return L"genres.rus.txt_L";
	case FBE_INTERFACE_LANGUAGE_UKRAINIAN:
		return CString();
	default:
		return L"genres.txt_L";
	}
}

CString CSettings::ResolveGenreCatalogFileName()const
{
	const auto isFile = [](const CString& relative) {
		const DWORD attributes = ::GetFileAttributes(U::GetProgDirFile(relative));
		return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
	};
	const wchar_t* file = m_genre_catalog == GenreCatalog::Librusec
		? L"genres.librusec.txt" : L"genres.standard.txt";
	const CString locale = GetInterfaceLocaleName();
	const CString localized = CString(L"Lang\\") + locale + L"\\" + file;
	if(isFile(localized))
		return localized;

	const CString english = CString(L"Lang\\en-US\\") + file;
	if(locale != L"en-US" && isFile(english))
		return english;

	const CString primary = GetGenreCatalogFileName();
	if(isFile(primary))
		return primary;

	const CString legacy = GetGenreCatalogLegacyFileName();
	if(!legacy.IsEmpty() && isFile(legacy))
		return legacy;

	return localized;
}

CString CSettings::GetInterfaceLanguageName()const
{
	switch(GetEffectiveInterfaceLanguageID())
	{
	case FBE_INTERFACE_LANGUAGE_RUSSIAN:
		return L"russian";
	case FBE_INTERFACE_LANGUAGE_UKRAINIAN:
		return L"ukrainian";
	case FBE_INTERFACE_LANGUAGE_GERMAN:
		return L"german";
	case FBE_INTERFACE_LANGUAGE_FRENCH:
		return L"french";
	case FBE_INTERFACE_LANGUAGE_SPANISH:
		return L"spanish";
	case FBE_INTERFACE_LANGUAGE_ITALIAN:
		return L"italian";
	case FBE_INTERFACE_LANGUAGE_POLISH:
		return L"polish";
	case FBE_INTERFACE_LANGUAGE_PORTUGUESE:
		return L"portuguese";
	case FBE_INTERFACE_LANGUAGE_DUTCH:
		return L"dutch";
	case FBE_INTERFACE_LANGUAGE_CZECH:
		return L"czech";
	case FBE_INTERFACE_LANGUAGE_BULGARIAN:
		return L"bulgarian";
	default:
		return L"english";
	}
}

CString CSettings::GetScriptsFolder() const
{
	return GetResolvedScriptsFolder();
}

CString CSettings::GetScriptsFolderStored() const
{
	return m_scripts_folder;
}

CString CSettings::GetResolvedScriptsFolder() const
{
	return FbeSettings::ResolveScriptsFolderPath(m_scripts_folder);
}

bool CSettings::CheckScriptsOnStartup() const
{
	return m_check_scripts_on_startup;
}
bool CSettings::SearchTemplatesPanelPinned() const { return m_search_templates_panel_pinned; }

CString CSettings::GetDefaultScriptsFolderStored() const
{
	return FbeSettings::NormalizeScriptsFolderStoredPath(DEFAULT_SCRIPTS_FOLDER);
}

CString CSettings::GetDefaultScriptsFolder()
{
	return FbeSettings::ResolveScriptsFolderPath(GetDefaultScriptsFolderStored());
}

bool CSettings::IsDefaultScriptsFolder()
{
	return GetResolvedScriptsFolder().CompareNoCase(GetDefaultScriptsFolder()) == 0;
}

bool CSettings::GetInsImageAsking() const
{
	return m_insimage_ask;
}

bool CSettings::GetIsInsClearImage() const
{
	return m_ins_clear_image;
}

bool CSettings::GetCreateBackupFile() const
{
	return m_create_backup_file;
}

bool CSettings::GetShowFullPathInWindowTitle() const
{
	return m_show_full_path_in_window_title;
}

UpdateChannel CSettings::GetUpdateChannel() const
{
	return m_update_channel;
}

bool CSettings::GetShowWordsExcls() const
{
	return m_show_words_excls;
}

bool CSettings::GetDocTreeItemState(const ATL::CString&item, bool default_state)
{
	std::map<CString, bool>::const_iterator member = m_tree_items.items.find(item);
	if(member == m_tree_items.items.end())
		return default_state;
	else return member->second;
}

void CSettings::SetKeepEncoding(bool keep, bool apply)
{
	m_keep_encoding = keep;
	if(apply)
		Save();
}

void CSettings::SetSearchOptions(DWORD opt, bool apply)
{
	m_search_options = opt;
	if(apply)
		Save();
}

void CSettings::SetXmlSearchOptions(DWORD options, bool apply)
{
	if (m_xml_search_options == options) return;
	m_xml_search_options = options;
	if (apply) Save();
}

void CSettings::SetFontSize(DWORD size, bool apply)
{
	if(m_font_size != size) SetComplexAppearanceId(ComplexAppearanceComponent::Fonts, {});
	m_font_size = size;
	if(apply)
		Save();
}

void CSettings::SetXmlSrcWrap(bool wrap, bool apply)
{
	m_xml_src_wrap = wrap;
	if(apply)
		Save();
}

void CSettings::SetXmlSrcSyntaxHL(bool hl, bool apply)
{
	m_xml_src_syntaxHL = hl;
	if(apply)
		Save();
}

void CSettings::SetXmlSrcColorPalette(DWORD palette, bool apply)
{
	if(palette == XML_SRC_COLOR_PALETTE_LEGACY_CONTRAST)
		palette = XML_SRC_COLOR_PALETTE_FBE_LIGHT;
	else if(palette == XML_SRC_COLOR_PALETTE_LEGACY_HIGH_CONTRAST_DARK)
		palette = XML_SRC_COLOR_PALETTE_FBE_DARK;
	else if(palette == XML_SRC_COLOR_PALETTE_FBE_HIGH_CONTRAST_LIGHT)
		palette = XML_SRC_COLOR_PALETTE_FBE_LIGHT;
	else if(palette == XML_SRC_COLOR_PALETTE_FBE_HIGH_CONTRAST_DARK)
		palette = XML_SRC_COLOR_PALETTE_FBE_DARK;
	m_xml_src_color_palette = palette <= XML_SRC_COLOR_PALETTE_FBE_HIGH_CONTRAST_DARK ? palette : XML_SRC_COLOR_PALETTE_FBE_LIGHT;
	const auto theme = XmlSourceThemes::GetThemeIdForPalette(m_xml_src_color_palette);
	if(m_xml_src_theme_id != theme) SetComplexAppearanceId(ComplexAppearanceComponent::Xml, {});
	m_xml_src_theme_id = theme;
	if(apply)
		Save();
}

void CSettings::SetXmlSrcThemeId(const CString& id, bool apply)
{
	const auto theme = XmlSourceThemes::NormalizeThemeId(id);
	if(GetXmlSrcThemeId() != theme) SetComplexAppearanceId(ComplexAppearanceComponent::Xml, {});
	m_xml_src_theme_id = theme;
	m_xml_src_color_palette = XmlSourceThemes::GetPaletteForThemeId(m_xml_src_theme_id);
	if(apply)
		Save();
}

void CSettings::SetXmlSrcColor(XmlSrcColorGroup group, DWORD color, bool apply)
{
	if(group < XML_SRC_COLOR_GROUP_COUNT) {
		if(m_xml_src_colors[group] != color) SetComplexAppearanceId(ComplexAppearanceComponent::Xml, {});
		m_xml_src_colors[group] = color;
	}
	if(apply)
		Save();
}

void CSettings::SetXmlSrcTagHL(bool hl, bool apply)
{
	m_xml_src_tagHL = hl;
	if(apply)
		Save();
}
void CSettings::SetXmlSrcShowEOL(bool eol, bool apply)
{
	m_xml_src_showEOL = eol;
	if(apply)
		Save();
}
void CSettings::SetXmlSrcShowSpace(bool eol, bool apply)
{
	m_xml_src_showSpace = eol;
	if(apply)
		Save();
}
void CSettings::SetXmlSrcShowSpecialChars(bool show, bool apply)
{
	m_xml_src_showSpecialChars = show;
	if(apply)
		Save();
}
void CSettings::SetXmlSrcSpecialCharsStyle(DWORD style, bool apply)
{
	m_xml_src_specialCharsStyle = style == XML_SRC_SPECIAL_CHARS_TEXT_LABELS ? XML_SRC_SPECIAL_CHARS_TEXT_LABELS : XML_SRC_SPECIAL_CHARS_WORD_LIKE;
	if(apply)
		Save();
}
void CSettings::SetFastMode(bool mode,  bool apply)
{
	m_fast_mode = mode;
	if(apply)
		Save();
}

void CSettings::SetFont(const CString& font, bool apply)
{
	if(m_font != font) SetComplexAppearanceId(ComplexAppearanceComponent::Fonts, {});
	m_font = font;
	if(apply)
		Save();
}

void CSettings::SetSrcFont(const CString& font, bool apply)
{
	if(m_srcfont != font) SetComplexAppearanceId(ComplexAppearanceComponent::Fonts, {});
	m_srcfont = font;
	if(apply)
		Save();
}

void CSettings::SetSrcFontSize(DWORD size)
{
	if(size < 6 || size > 72) size = 0;
	if(m_src_font_size != size) SetComplexAppearanceId(ComplexAppearanceComponent::Fonts, {});
	m_src_font_size = size;
}
void CSettings::SetXmlSrcTagHighlightMode(DWORD mode, bool apply) { m_xml_src_tagHL_mode = mode ? 1 : 0; if(apply) Save(); }
void CSettings::SetXmlSrcTagHighlightAttributes(bool enabled, bool apply) { m_xml_src_tagHL_attributes = enabled; if(apply) Save(); }
void CSettings::SetXmlSrcTagHighlightErrors(bool enabled, bool apply) { m_xml_src_tagHL_errors = enabled; if(apply) Save(); }
void CSettings::SetEditorBackgroundKind(const CString& value, bool apply) { m_editor_background_kind = value == L"builtin" || value == L"custom" ? value : L"none"; if(apply) Save(); }
void CSettings::SetEditorBackgroundId(const CString& value, bool apply) { m_editor_background_id = value; if(apply) Save(); }
void CSettings::SetEditorBackgroundCustomPath(const CString& value, bool apply) { m_editor_background_custom_path = value; if(apply) Save(); }
void CSettings::SetEditorBackgroundLayout(const CString& value, bool apply) { m_editor_background_layout = value == L"center" || value == L"contain" || value == L"cover" ? value : L"tile"; if(apply) Save(); }
void CSettings::SetCaretPreferences(const CaretPreferences& value, bool apply)
{
	m_caret_preferences = value;
	if(static_cast<DWORD>(m_caret_preferences.mode) > static_cast<DWORD>(TextCaretMode::Custom)) m_caret_preferences.mode = TextCaretMode::System;
	if(m_caret_preferences.width > 5) m_caret_preferences.width = 0;
	if(static_cast<DWORD>(m_caret_preferences.color) > static_cast<DWORD>(TextCaretColor::Custom)) m_caret_preferences.color = TextCaretColor::Automatic;
	if(static_cast<DWORD>(m_caret_preferences.blink) > static_cast<DWORD>(TextCaretBlink::Solid)) m_caret_preferences.blink = TextCaretBlink::System;
	m_caret_preferences.customColor &= 0x00ffffff;
	if(apply) Save();
}

void CSettings::SetViewStatusBar(bool view, bool apply)
{
	m_view_status_bar = view;
	if(apply)
		Save();
}

void CSettings::SetViewDocumentTree(bool view, bool apply)
{
	m_view_doc_tree = view;
	if(apply)
		Save();
}

void CSettings::SetDocumentTreeScripts(bool value, bool apply)
{
	m_document_tree_scripts = value;
	if(apply)
		Save();
}

void CSettings::SetSplitterPos(DWORD pos, bool apply)
{
	m_splitter_pos = pos;
	if(apply)
		Save();
}
void CSettings::SetFindResultsPaneHeight(DWORD height, bool apply)
{
	m_find_results_pane_height = height;
	if(apply)
		Save();
}
void CSettings::SetSettingsDialogGeometry(const RECT& rect, UINT dpi, bool manualSize, bool apply)
{
	if(rect.right <= rect.left || rect.bottom <= rect.top || dpi < 48 || dpi > 768)
		return;
	m_settings_dialog_geometry.Format(L"%ld;%ld;%ld;%ld;%u",
		rect.left, rect.top, rect.right, rect.bottom, dpi);
	m_settings_dialog_manual_size = manualSize;
	if(apply) Save();
}

void CSettings::SetToolbarsSettings(CString& settings, bool apply)
{
	m_toolbars_settings = settings;
	if(apply)
		Save();
}

void CSettings::SetExtElementStyle(const CString& elem, bool ext, bool apply)
{
	m_desc.elements[elem] = ext;
	if(apply)
		Save();
}

void CSettings::SetWindowPosition(const WINDOWPLACEMENT &wpl, bool apply)
{
	m_wnd_placement = wpl;
	if(m_wnd_placement.showCmd == SW_HIDE)
		m_wnd_placement.showCmd = SW_SHOWNORMAL;
	if(apply)
		Save();
}

void CSettings::SetWordsDlgPosition(const WINDOWPLACEMENT &wpl, bool apply)
{
	m_words_dlg_placement = wpl;
	if(m_words_dlg_placement.showCmd == SW_HIDE)
		m_words_dlg_placement.showCmd = SW_SHOWNORMAL;
	if(apply)
		Save();
}

void CSettings::SetDefaultEncoding(const CString &enc, bool apply)
{
	m_default_encoding = enc;
	if(apply)
		Save();
}

void CSettings::SetColorBG(DWORD col, bool apply)
{
	if(m_collorBG != col) SetComplexAppearanceId(ComplexAppearanceComponent::Body, {});
	m_collorBG = col;
	if(apply)
		Save();
}

void CSettings::SetColorFG(DWORD col, bool apply)
{
	if(m_collorFG != col) SetComplexAppearanceId(ComplexAppearanceComponent::Body, {});
	m_collorFG = col;
	if(apply)
		Save();
}

void CSettings::SetRestoreFilePosition(bool restore, bool apply)
{
	m_restore_file_position = restore;
	if(apply)
		Save();
}

void CSettings::SetInterfaceLanguage(DWORD lang_id, bool apply)
{
	lang_id = FbeSettings::NormalizeInterfaceLanguageID(lang_id);
	if(m_interface_lang_id != lang_id)
	{
		m_interface_lang_id = lang_id;
		if(apply)
			Save();
	}
}

void CSettings::SetInterfaceTheme(InterfaceTheme theme, bool apply)
{
	if(theme < INTERFACE_THEME_AUTOMATIC || theme > INTERFACE_THEME_DARK)
		theme = INTERFACE_THEME_AUTOMATIC;
	if(m_interface_theme != theme)
	{
		m_interface_theme = theme;
		ThemeManager::SetSelectedTheme(theme);
		ThemeManager::ApplyToAllThreadWindows(::GetCurrentThreadId());
		if(apply) Save();
	}
}

void CSettings::SetInterfacePalette(const CString& value, bool apply)
{
	const bool custom = value.Left(7) == L"custom:" && ThemeManager::IsValidCustomPaletteId(static_cast<LPCWSTR>(value.Mid(7)));
	InterfacePalette palette = INTERFACE_PALETTE_CLASSIC;
	const bool named = ThemeManager::FindNamedPalette(value, palette);
	const CString normalized = custom || named ? value : L"classic";
	m_interface_palette = normalized;
	m_interface_palette_error.Empty();
	if(this == &_Settings)
	{
		bool applied = false;
		if(custom)
		{
			ThemeManager::CustomPalette loaded;
			std::wstring error;
			if(ThemeManager::LoadCustomPaletteFromProfile(static_cast<LPCWSTR>(value.Mid(7)), loaded, error))
			{
				applied = ThemeManager::SetCustomPalette(loaded);
				if(!applied) error = L"This theme is not supported on this version of Windows.";
			}
			if(!applied) m_interface_palette_error = error.c_str();
		}
		else applied = ThemeManager::SetNamedPalette(palette);
		// Preserve the preference so a temporarily unavailable theme can recover.
		if(!applied) ThemeManager::SetNamedPalette(INTERFACE_PALETTE_CLASSIC);
	}
	if(apply) Save();
}

void CSettings::SetStatusBarPanes(DWORD panes, bool apply)
{
	m_status_bar_panes = panes;
	if(apply)
		Save();
}

void CSettings::SetGenreCatalog(GenreCatalog catalog, bool apply)
{
	if(m_genre_catalog != catalog)
	{
		m_genre_catalog = catalog;
		if(apply)
			Save();
	}
}

void CSettings::SetScriptsFolder(const CString& fullpath, bool apply)
{
	const CString normalized = FbeSettings::NormalizeScriptsFolderStoredPath(fullpath);
	if(m_scripts_folder.CompareNoCase(normalized) != 0)
	{
		m_scripts_folder = normalized;
	}
	if(apply) Save();
}

void CSettings::SetCheckScriptsOnStartup(bool value, bool apply)
{
	m_check_scripts_on_startup = value;
	if(apply) Save();
}
void CSettings::SetSearchTemplatesPanelPinned(bool value, bool apply) { m_search_templates_panel_pinned = value; if(apply) Save(); }

void CSettings::SetInsImageAsking(bool ask, bool apply)
{
	m_insimage_ask = ask;
	if(apply)
		Save();
}

void CSettings::SetIsInsClearImage(bool clear, bool apply)
{
	m_ins_clear_image = clear;
	if(apply)
		Save();
}

void CSettings::SetCreateBackupFile(bool createBackup, bool apply)
{
	m_create_backup_file = createBackup;
	if(apply)
		Save();
}

void CSettings::SetShowFullPathInWindowTitle(bool show, bool apply)
{
	m_show_full_path_in_window_title = show;
	if(apply)
		Save();
}

void CSettings::SetUpdateChannel(UpdateChannel channel, bool apply)
{
	m_update_channel = channel == UpdateChannel::Prerelease ? UpdateChannel::Prerelease : UpdateChannel::Stable;
	if(apply) Save();
}

void CSettings::SetShowWordsExcls(bool show, bool apply)
{
	m_show_words_excls = show;
	if(apply)
		Save();
}

void CSettings::SetNeedRestart()
{
	m_need_restart = true;
}

void CSettings::SetDocTreeItemState(const ATL::CString &item, bool state)
{
	m_tree_items.items[item] = state;
	Save();
}

// SeNS
void CSettings::SetUseSpellChecker(const bool value, bool apply)
{
	m_usespell_check = value;
	if (!value) 
		SetHighlightMisspells(value, apply);
	if (apply) Save();
}

void CSettings::SetHighlightMisspells(const bool value, bool apply)
{
	m_highlght_check = value;
	if (apply) Save();
}

void CSettings::SetCheckRussianYoUsage(const bool value, bool apply)
{
	m_check_russian_yo_usage = value;
	if (apply) Save();
}

void CSettings::SetCustomDict(const ATL::CString &value, bool apply)
{
	m_custom_dict.SetString(value);
	if (apply) Save();
}

void CSettings::SetCustomDictCodepage(const DWORD value, bool apply)
{
	m_custom_dict_codepage = value;
	if (apply) Save();
}

void CSettings::SetNBSPChar(const ATL::CString &value, bool apply)
{
	if (value.Compare(m_nbsp_char) != 0)
	{
		m_old_nbsp.SetString(m_nbsp_char);
		m_nbsp_char.SetString(value);
		if (apply) Save();
	}
}

void CSettings::AcknowledgeNBSPChange()
{
	m_old_nbsp = m_nbsp_char;
}

void CSettings::SetChangeKeybLayout(const bool value, bool apply)
{
	m_change_kbd_layout_check = value;
	if (apply) Save();
}

void CSettings::SetKeybLayout(const DWORD value, bool apply)
{
	m_keyb_layout = value;
	if (apply) Save();
}

void CSettings::SetKeyboardLayoutId(const CString& value, bool apply)
{
	CString id(value); id.Trim(); id.MakeUpper();
	if(id.GetLength() == 8 && id.SpanIncluding(L"0123456789ABCDEF").GetLength() == 8)
		m_keyboard_layout_id = id;
	if(apply) Save();
}

void CSettings::SetXMLSrcShowLineNumbers(const bool value, bool apply)
{
	m_show_line_numbers = value;
	if (apply) Save();
}

void CSettings::SetImageType(const DWORD value, bool apply)
{
	m_image_type = FbeSettings::NormalizeImageType(value);
	if (apply) Save();
}

void CSettings::SetJpegQuality(const DWORD value, bool apply)
{
	m_jpeg_quality = FbeSettings::NormalizeJpegQuality(value);
	if (apply) Save();
}


void CSettings::LoadWords()
{
	FbeSettings::Words::Load(m_words);
}

void CSettings::SetImageImportFormat(const DWORD value, bool apply) { m_image_import_format = min(2u, value); if(apply) Save(); }
void CSettings::SetImageImportJpegQuality(const DWORD value, bool apply) { m_image_import_jpeg_quality = max(1u, min(100u, value)); if(apply) Save(); }
void CSettings::SetImageImportKeepSupported(const bool value, bool apply) { m_image_import_keep_supported = value; if(apply) Save(); }

void CSettings::SetScriptCommandIds(const CString& ids, bool apply)
{
	m_script_command_ids = ids;
	if(apply)
		Save();
}
void CSettings::SetFavoriteScripts(const CString& favorites, bool apply)
{
	m_favorite_scripts = favorites;
	if(apply) Save();
}

void CSettings::SetScriptsToolbarCustomizeSize(const CSize& size, bool apply)
{
	if(size.cx >= 300 && size.cy >= 200)
	{
		m_scripts_toolbar_customize_width = static_cast<DWORD>(size.cx);
		m_scripts_toolbar_customize_height = static_cast<DWORD>(size.cy);
	}
	if(apply) Save();
}
void CSettings::SetScriptsToolbarCustomizePlacement(const WINDOWPLACEMENT& wpl, bool apply)
{
	m_scripts_toolbar_customize_placement = wpl;
	m_scripts_toolbar_customize_placement.length = sizeof(WINDOWPLACEMENT);
	m_scripts_toolbar_customize_placement.showCmd = SW_SHOWNORMAL;
	m_scripts_toolbar_customize_placement.flags = 0;
	if(apply) Save();
}

void CSettings::SaveWords()
{
	FbeSettings::Words::Save(m_words);
}
