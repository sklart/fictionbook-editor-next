#pragma once

#include "UpdateChannel.h"
#include "CaretPreferences.h"

// Shared by SettingsSourcePage and CMainFrame; must target the main window.
#define WM_FBE_APPLY_XML_SOURCE_THEME (WM_APP + 0x145)

#include <algorithm>
#include <array>
#include <memory>
#include <map>
#include <vector>

CString ResolveScriptsFolderPath(const CString& path);
CString NormalizeScriptsFolderStoredPath(const CString& path);

#include "resource.h"
#include "res1.h"
#include "utils.h"
#include "XMLSerializer\Serializable.h"
#include "settings\hotkeys\HotkeyGroup.h"
#include "settings\words\WordsItem.h"
#include "settings\SettingsTypes.h"
#include "ThemeManager.h"


namespace ComplexThemes { struct Theme; struct Variant; }
enum class ComplexAppearanceComponent { Body, Description, Xml, Fonts, Count };
constexpr size_t ComplexAppearanceComponentCount = static_cast<size_t>(ComplexAppearanceComponent::Count);

const DWORD XML_SRC_SPECIAL_CHARS_WORD_LIKE = 0;
const DWORD XML_SRC_SPECIAL_CHARS_TEXT_LABELS = 1;

/*const int ILANG_ENGLISH = 0;
const int ILANG_RUSSIAN = 1;*/

class DESCSHOWINFO : public ISerializable, public IObjectFactory
{
public:
	std::map<CString, bool> elements;

	DESCSHOWINFO()
	{
		SetDefaults();
	}

	// Default fields showing in description
	void SetDefaults()
	{
		elements[L"ci_all"] = true;
		elements[L"sti_all"] = false;
		elements[L"di_id"] = true;
		elements[L"id"] = true;
		elements[L"ti_kw"] = true;
		elements[L"ti_nic_mail_web"] = true;
		elements[L"ti_genre_match"] = true;
	}

	// ISerializable interface
	int GetProperties(std::vector<CString>& properties);
	bool GetPropertyValue(const CString& sProperty, CProperty& sValue);
	bool SetPropertyValue(const CString& sProperty, CProperty& sValue);
	bool HasMultipleInstances();
	CString GetClassName();
	CString GetID();

	// IObjectFactory
	ISerializable* Create();
	void Destroy(ISerializable*);
};

class TREEITEMSHOWINFO : public ISerializable, public IObjectFactory
{
public:
	std::map<CString, bool> items;

	TREEITEMSHOWINFO();
	void SetDefaults();

	// ISerializable interface
	int GetProperties(std::vector<CString>& properties);
	bool GetPropertyValue(const CString& sProperty, CProperty& sValue);
	bool SetPropertyValue(const CString& sProperty, CProperty& sValue);
	bool HasMultipleInstances();
	CString GetClassName();
	CString GetID();

	// IObjectFactory
	ISerializable* Create();
	void Destroy(ISerializable*);
};

enum XmlSrcColorPalette
{
	// Первые три значения уже записывались в настройки ранних сборок 3.0.7.
	// Их номера нельзя менять: это сохранит выбранную пользователем палитру.
	XML_SRC_COLOR_PALETTE_HISTORICAL = 0,
	// Зарезервировано для совместимости с настройками ранних сборок 3.0.7.
	// Отдельная контрастная схема больше не предлагается и приводится к FBE Light.
	XML_SRC_COLOR_PALETTE_LEGACY_CONTRAST = 1,
	XML_SRC_COLOR_PALETTE_FBE_DARK = 2,
	XML_SRC_COLOR_PALETTE_FBE_LIGHT = 3,
	// Зарезервировано для совместимости; приводится к FBE Dark.
	XML_SRC_COLOR_PALETTE_LEGACY_HIGH_CONTRAST_DARK = 4,
	// Новое значение по умолчанию. В зависимости от темы Windows выбирается
	// FBE Light или FBE Dark; при невозможности определения — FBE Light.
	XML_SRC_COLOR_PALETTE_SYSTEM,
	XML_SRC_COLOR_PALETTE_FBE_HIGH_CONTRAST_LIGHT,
	XML_SRC_COLOR_PALETTE_FBE_HIGH_CONTRAST_DARK,

	// Имена прежнего API оставлены для исходной и профильной совместимости.
	XML_SRC_COLOR_PALETTE_CLASSIC = XML_SRC_COLOR_PALETTE_HISTORICAL,
	XML_SRC_COLOR_PALETTE_DARK = XML_SRC_COLOR_PALETTE_FBE_DARK,
};

enum XmlSrcColorGroup
{
	XML_SRC_COLOR_TEXT = 0,
	XML_SRC_COLOR_TAG,
	XML_SRC_COLOR_ATTRIBUTE,
	XML_SRC_COLOR_STRING,
	XML_SRC_COLOR_COMMENT,
	// Добавлено в конец, чтобы не менять номера сохранённых цветов текста.
	XML_SRC_COLOR_BACKGROUND,
	XML_SRC_COLOR_GROUP_COUNT,
};

const DWORD XML_SRC_COLOR_DEFAULT = 0xffffffffUL;

// Стабильные логические роли оформления редактора исходного XML. Лексер
// Scintilla распознаёт синтаксис, а эта таблица определяет только внешний вид.
// Новые темы и семантические правила FB2 должны опираться на эти роли, а не на
// номера SCE_H_* и не на имена конкретных тегов.
enum XmlSrcStyleToken
{
	XML_SRC_STYLE_EDITOR_BACKGROUND = 0,
	XML_SRC_STYLE_EDITOR_FOREGROUND,
	XML_SRC_STYLE_SELECTION_BACKGROUND,
	XML_SRC_STYLE_SELECTION_FOREGROUND,
	XML_SRC_STYLE_CURRENT_LINE_BACKGROUND,
	XML_SRC_STYLE_CARET,
	XML_SRC_STYLE_LINE_NUMBER,
	XML_SRC_STYLE_LINE_NUMBER_ACTIVE,
	XML_SRC_STYLE_MATCHING_TAG_BACKGROUND,
	XML_SRC_STYLE_MATCHING_TAG_BORDER,
	XML_SRC_STYLE_XML_TEXT,
	XML_SRC_STYLE_XML_TAG_NAME,
	XML_SRC_STYLE_XML_TAG_DELIMITER,
	XML_SRC_STYLE_XML_ATTRIBUTE_NAME,
	XML_SRC_STYLE_XML_ATTRIBUTE_VALUE,
	XML_SRC_STYLE_XML_NAMESPACE,
	XML_SRC_STYLE_XML_COMMENT,
	XML_SRC_STYLE_XML_ENTITY,
	XML_SRC_STYLE_XML_CDATA,
	XML_SRC_STYLE_XML_PROCESSING_INSTRUCTION,
	XML_SRC_STYLE_XML_DOCTYPE,
	XML_SRC_STYLE_XML_ERROR,
	XML_SRC_STYLE_XML_WARNING,
	XML_SRC_STYLE_TOKEN_COUNT,
};

struct SourceEditorConfig;

class CSettings : public ISerializable, public IObjectFactory
{
	CRegKey		m_key;
	CString		m_key_path;

	bool		m_keep_encoding; // save with opened encoding
	CString		m_default_encoding;

	DWORD		m_search_options;
	DWORD		m_xml_search_options;

	DWORD		m_collorBG;
	DWORD		m_collorFG;
	DWORD		m_font_size;
	CString		m_font;
	CString		m_srcfont;
	DWORD		m_src_font_size = 0;
	CString		m_editor_background_kind;
	CString		m_editor_background_id;
	CString		m_editor_background_custom_path;
	CString		m_editor_background_layout;
	CaretPreferences m_caret_preferences;

	bool		m_xml_src_wrap;
	bool		m_xml_src_syntaxHL;
	DWORD		m_xml_src_color_palette;
	CString		 m_xml_src_theme_id;
	DWORD		m_xml_src_colors[XML_SRC_COLOR_GROUP_COUNT];
	bool		m_xml_src_tagHL;
	DWORD		m_xml_src_tagHL_mode;
	bool		m_xml_src_tagHL_attributes;
	bool		m_xml_src_tagHL_errors;
	bool		m_xml_src_showEOL;
	bool		m_xml_src_showSpace;
	bool		m_xml_src_showSpecialChars;
	DWORD		m_xml_src_specialCharsStyle;

	bool		m_fast_mode;
	bool		m_view_status_bar;
	DWORD		m_status_bar_panes;
	bool		m_view_doc_tree;
	bool		m_tree_in_description;
	DocumentTreeExpansion m_document_tree_expansion;
	bool		m_document_tree_scripts;

	// added by SeNS
	bool		m_usespell_check;
	bool		m_highlght_check;
	bool		m_check_russian_yo_usage;
	CString		m_custom_dict;
	DWORD		m_custom_dict_codepage;
	CString		m_nbsp_char;
	bool m_showSoftHyphens = false;
	CString		m_old_nbsp;
	bool		m_change_kbd_layout_check;
	DWORD		m_keyb_layout;
	CString		m_keyboard_layout_id;
	bool		m_show_line_numbers;
	DWORD		m_image_type;
	DWORD		m_jpeg_quality;
	DWORD		m_image_import_format; // 0 Auto, 1 JPEG, 2 PNG
	DWORD		m_image_import_jpeg_quality;
	bool		m_image_import_keep_supported;
	///

	DWORD		m_splitter_pos;
	DWORD		m_find_results_pane_height;
	CString		m_settings_dialog_geometry;
	bool		m_settings_dialog_manual_size;
	CString		m_toolbars_settings;
	CString		m_script_command_ids;
	CString		m_favorite_scripts;
	DWORD m_script_icon_size;
	DWORD m_main_toolbar_icon_size;
	DWORD m_interface_icon_scale;
	bool m_ribbon_enabled = false;
	bool m_ribbon_collapsed = false;
	int m_ribbon_tab = 1;
	CString m_ribbon_quick_access;
	bool m_ribbon_view_buttons = true;
	DWORD		m_scripts_toolbar_customize_width;
	DWORD		m_scripts_toolbar_customize_height;

	bool		m_restore_file_position;

	DWORD		m_interface_lang_id;
	InterfaceTheme m_interface_theme;
	CString m_interface_palette;
	CString m_interface_palette_error;
	CString m_description_layout;
	struct ComplexAppearanceLink {
		CString id;
		std::shared_ptr<const ComplexThemes::Theme> theme;
	};
	std::array<ComplexAppearanceLink, ComplexAppearanceComponentCount> m_complexAppearance;
	const ComplexThemes::Variant* ActiveComplexVariant(ComplexAppearanceComponent component) const;
	GenreCatalog	m_genre_catalog;

	bool		m_need_restart;
	bool m_saveSuppressed = false;
	friend class SettingsEditSession;

	CString		m_scripts_folder;
	bool		m_check_scripts_on_startup;
	bool m_search_templates_panel_pinned;

	bool		m_insimage_ask;
	bool		m_ins_clear_image;
	bool		m_create_backup_file;
	bool		m_show_full_path_in_window_title;
	UpdateChannel m_update_channel;

	bool		m_show_words_excls;

	WINDOWPLACEMENT m_words_dlg_placement;
	WINDOWPLACEMENT m_wnd_placement;
	WINDOWPLACEMENT m_scripts_toolbar_customize_placement;

	DESCSHOWINFO m_desc;
	TREEITEMSHOWINFO m_tree_items;

	// added by SeNS: view dimensions for external helper
	int m_viewWidth, m_viewHeight;
	HWND m_hMainWindow;

public:
	std::vector<CHotkeysGroup> m_hotkey_groups;
	int keycodes; // total number of accelerators
	std::vector<WordsItem> m_words;

public:
	CSettings();
	~CSettings();

	void Init();
	void InitHotkeyGroups();
	void Close();

	// ISerializable interface
	int GetProperties(std::vector<CString>& properties);
	bool GetPropertyValue(const CString& sProperty, CProperty& sValue);
	bool SetPropertyValue(const CString& sProperty, CProperty& sValue);
	bool HasMultipleInstances();
	CString GetClassName();
	CString GetID();

	// IObjectFactory
	ISerializable* Create();
	void Destroy(ISerializable*);
	void SetDefaults();

	void Load();
	void Save();
	bool TrySave(CString& error);

	void LoadHotkeyGroups();
	void SaveHotkeyGroups();

	CHotkeysGroup* GetGroupByName(const CString& name);
	CHotkey* GetHotkeyByName(const CString& name, CHotkeysGroup& group);

	void LoadWords();
	void SaveWords();

	bool NeedRestart()const;

	bool KeepEncoding()const;
	bool XmlSrcWrap()const;
	bool XmlSrcSyntaxHL()const;
	DWORD GetXmlSrcColorPalette()const;
	CString GetXmlSrcThemeId()const;
	// Raw value is used only when an active user theme is deleted.
	CString GetStoredXmlSrcThemeId()const;
	DWORD GetXmlSrcColor(XmlSrcColorGroup group)const;
	bool HasXmlSrcCustomColor(XmlSrcColorGroup group)const;
	static XmlSrcColorGroup GetXmlSrcColorGroup(XmlSrcStyleToken token);
	static DWORD GetXmlSrcDefaultColor(DWORD palette, XmlSrcColorGroup group);
	static DWORD GetXmlSrcThemeColor(DWORD palette, XmlSrcStyleToken token);
	static DWORD GetXmlSrcThemeColor(DWORD palette, XmlSrcStyleToken token, bool dark);
	DWORD GetXmlSrcStyleColor(XmlSrcStyleToken token)const;
	DWORD GetXmlSrcStyleColor(XmlSrcStyleToken token, bool dark) const;
	SourceEditorConfig XmlEditorConfig() const;
	SourceEditorConfig XmlEditorConfig(bool dark) const;
	bool XmlSrcTagHL()const;
	DWORD XmlSrcTagHighlightMode()const;
	bool XmlSrcTagHighlightAttributes()const;
	bool XmlSrcTagHighlightErrors()const;
	bool XmlSrcShowEOL()const;
	bool XmlSrcShowSpace()const;
	bool XmlSrcShowSpecialChars()const;
	DWORD XmlSrcSpecialCharsStyle()const;
	bool FastMode()const;
	bool ViewStatusBar()const;
	DWORD StatusBarPanes()const;
	bool ViewDocumentTree()const;
	bool ShowTreeInDescription() const { return m_tree_in_description; }
	void SetShowTreeInDescription(bool value) { m_tree_in_description = value; }
	DocumentTreeExpansion GetDocumentTreeExpansion() const { return m_document_tree_expansion; }
	void SetDocumentTreeExpansion(DocumentTreeExpansion value) { m_document_tree_expansion = value; }
	bool DocumentTreeScripts()const;
	bool RestoreFilePosition()const;

	CString GetKeyPath()const;

	CString GetDefaultEncoding()const;
	DWORD	GetSearchOptions()const;
	enum XmlSearchOptions : DWORD {
		XmlConfigured = 1, XmlRegexp = 2, XmlExtended = 4, XmlPcre2 = 8,
		XmlAbsoluteAnchors = 16, XmlDotAll = 32, XmlAsciiClasses = 64,
		XmlOwnCommonFlags = 128, XmlMatchCase = 256, XmlWholeWord = 512, XmlReverse = 1024
	};
	DWORD GetXmlSearchOptions() const { return m_xml_search_options; }
	void SetXmlSearchOptions(DWORD options, bool apply = false);
	DWORD	GetColorBG()const;
	DWORD	GetColorFG()const;
	DWORD	GetFontSize()const;
	CString	GetFont()const;
	CString	GetSrcFont()const;
	DWORD	GetSrcFontSize() const;
	CString GetEditorBackgroundKind()const;
	CString GetEditorBackgroundId()const;
	CString GetEditorBackgroundCustomPath()const;
	CString GetEditorBackgroundLayout()const;
	CaretPreferences GetCaretPreferences()const;
	DWORD	GetSplitterPos()const;
	DWORD	GetFindResultsPaneHeight()const;
	bool GetSettingsDialogGeometry(RECT& rect, UINT& dpi) const;
	bool GetSettingsDialogManualSize() const;
	CString GetToolbarsSettings()const;
	CString GetScriptCommandIds()const;
	CString GetFavoriteScripts() const;
	int GetScriptIconSize() const;
	void SetScriptIconSize(int size, bool apply = false);
	int GetMainToolbarIconSize() const;
	int GetInterfaceIconScale() const;
	bool RibbonEnabled() const { return m_ribbon_enabled; }
	void SetRibbonEnabled(bool enabled) { m_ribbon_enabled = enabled; }
	bool RibbonCollapsed() const { return m_ribbon_collapsed; }
	int RibbonTab() const { return m_ribbon_tab; }
	const CString& RibbonQuickAccess() const { return m_ribbon_quick_access; }
	bool RibbonViewButtons() const { return m_ribbon_view_buttons; }
	void SetRibbonLayout(bool collapsed, int tab, const CString& quickAccess, bool viewButtons)
	{
		m_ribbon_collapsed = collapsed;
		m_ribbon_tab = tab;
		m_ribbon_quick_access = quickAccess;
		m_ribbon_view_buttons = viewButtons;
	}
	void SetInterfaceIconScale(int percent);
	UINT InterfaceIconDpi(UINT systemDpi) const;
	static UINT InterfaceIconDpi(UINT systemDpi, int percent);
	void SetMainToolbarIconSize(int size, bool apply = false);
	CSize GetScriptsToolbarCustomizeSize() const;
	bool GetScriptsToolbarCustomizePlacement(WINDOWPLACEMENT& wpl) const;
	const CRegKey& GetKey()const;

	// added by SeNS
	bool    GetUseSpellChecker()const;
	bool	GetHighlightMisspells()const;
	bool	GetCheckRussianYoUsage()const;
	CString GetCustomDict()const;
	DWORD	GetCustomDictCodepage()const;
	CString GetNBSPChar()const;
	bool ShowSoftHyphens() const { return m_showSoftHyphens; }
	void SetShowSoftHyphens(bool show) { m_showSoftHyphens = show; }
	CString GetOldNBSPChar()const;
	bool	GetChangeKeybLayout()const;
	DWORD	GetKeybLayout()const;
	CString GetKeyboardLayoutId() const;
	bool	XMLSrcShowLineNumbers()const;
	DWORD	GetImageType()const;
	DWORD	GetJpegQuality()const;
	DWORD	GetImageImportFormat()const;
	DWORD	GetImageImportJpegQuality()const;
	bool	GetImageImportKeepSupported()const;

	bool	GetExtElementStyle(const CString& elem)const;
	bool	GetWindowPosition(WINDOWPLACEMENT& wpl)const;
	DWORD	GetInterfaceLanguageID()const;
	InterfaceTheme GetInterfaceTheme()const;
	CString GetInterfacePalette()const { return m_interface_palette; }
	CString GetInterfacePaletteError()const { return m_interface_palette_error; }
	void SetInterfacePalette(const CString& value, bool apply = false);
	CString GetDescriptionLayout()const;
	CString GetStoredDescriptionLayout()const { return m_description_layout; }
	void SetDescriptionLayout(const CString& value);
	CString GetComplexAppearanceId(ComplexAppearanceComponent component) const;
	void SetComplexAppearanceId(ComplexAppearanceComponent component, const CString& id);
	void ReloadComplexAppearance();
	DWORD GetStoredColorBG() const { return m_collorBG; }
	DWORD GetStoredColorFG() const { return m_collorFG; }
	DWORD GetStoredFontSize() const { return m_font_size; }
	CString GetStoredFont() const { return m_font; }
	CString GetStoredSrcFont() const { return m_srcfont; }
	DWORD GetStoredSrcFontSize() const { return m_src_font_size; }
	DWORD GetEffectiveInterfaceLanguageID()const;
	CString GetInterfaceLocaleName()const;
	CString GetLocalizedGenresFileName()const;
	GenreCatalog GetGenreCatalog()const;
	CString GetGenreCatalogFileName()const;
	CString GetGenreCatalogLegacyFileName()const;
	CString ResolveGenreCatalogFileName()const;
	CString GetInterfaceLanguageName()const;
	CString GetScriptsFolder() const;
	CString GetScriptsFolderStored() const;
	CString GetResolvedScriptsFolder() const;
	bool CheckScriptsOnStartup() const;
	bool SearchTemplatesPanelPinned() const;
	CString GetDefaultScriptsFolderStored() const;
	CString GetDefaultScriptsFolder();
	bool	IsDefaultScriptsFolder();
	bool	GetInsImageAsking()const;
	bool	GetIsInsClearImage()const;
	bool	GetCreateBackupFile()const;
	bool	GetShowFullPathInWindowTitle()const;
	UpdateChannel GetUpdateChannel() const;
	bool	GetShowWordsExcls()const;
	bool	GetWordsDlgPosition(WINDOWPLACEMENT &wpl)const;

	bool	GetDocTreeItemState(const CString& item, bool default_state);

	void	SetKeepEncoding(bool keep, bool apply = false);
	void	SetDefaultEncoding(const CString& encoding, bool apply = false);	
	void	SetSearchOptions(DWORD opt, bool apply = false);
	void	SetColorBG(DWORD color, bool apply = false);
	void	SetColorFG(DWORD color, bool apply = false);
	void	SetFontSize(DWORD size, bool apply = false);
	void	SetXmlSrcWrap(bool wrap, bool apply = false);
	void	SetXmlSrcSyntaxHL(bool hl, bool apply = false);
	void	SetXmlSrcColorPalette(DWORD palette, bool apply = false);
	void	SetXmlSrcThemeId(const CString& id, bool apply = false);
	void	SetXmlSrcColor(XmlSrcColorGroup group, DWORD color, bool apply = false);
	void	SetXmlSrcTagHL(bool hl, bool apply = false);
	void	SetXmlSrcTagHighlightMode(DWORD mode, bool apply = false);
	void	SetXmlSrcTagHighlightAttributes(bool enabled, bool apply = false);
	void	SetXmlSrcTagHighlightErrors(bool enabled, bool apply = false);
	void	SetXmlSrcShowEOL(bool eol, bool apply = false);
	void	SetXmlSrcShowSpace(bool eol, bool apply = false);
	void	SetXmlSrcShowSpecialChars(bool show, bool apply = false);
	void	SetXmlSrcSpecialCharsStyle(DWORD style, bool apply = false);
	void	SetFastMode(bool mode,  bool apply = false);
	void	SetFont(const CString& font, bool apply = false);
	void	SetSrcFont(const CString& font, bool apply = false);
	void	SetSrcFontSize(DWORD size);
	void SetEditorBackgroundKind(const CString& value, bool apply = false);
	void SetEditorBackgroundId(const CString& value, bool apply = false);
	void SetEditorBackgroundCustomPath(const CString& value, bool apply = false);
	void SetEditorBackgroundLayout(const CString& value, bool apply = false);
	void SetCaretPreferences(const CaretPreferences& value, bool apply = false);
	void	SetViewStatusBar(bool view,  bool apply = false);
	void	SetStatusBarPanes(DWORD panes, bool apply = false);
	void	SetViewDocumentTree(bool view,  bool apply = false);
	void SetDocumentTreeScripts(bool value, bool apply = false);
	void	SetSplitterPos(DWORD pos,  bool apply = false);
	void	SetFindResultsPaneHeight(DWORD height, bool apply = false);
	void SetSettingsDialogGeometry(const RECT& rect, UINT dpi, bool manualSize, bool apply = false);
	void	SetToolbarsSettings(CString& settings,  bool apply = false);
	void	SetScriptCommandIds(const CString& ids, bool apply = false);
	void SetFavoriteScripts(const CString& favorites, bool apply = false);
	void SetScriptsToolbarCustomizeSize(const CSize& size, bool apply = false);
	void SetScriptsToolbarCustomizePlacement(const WINDOWPLACEMENT& wpl, bool apply = false);
	void	SetExtElementStyle(const CString& elem, bool ext, bool apply = false);
	void	SetWindowPosition(const WINDOWPLACEMENT& wpl,  bool apply = false);
	void	SetRestoreFilePosition(bool restore, bool apply = false);	
	void	SetInterfaceLanguage(DWORD Language, bool apply = false);
	void SetInterfaceTheme(InterfaceTheme theme, bool apply = false);
	void	SetGenreCatalog(GenreCatalog catalog, bool apply = false);
	void	SetScriptsFolder(const CString& fullpath, bool apply = false);
	void	SetCheckScriptsOnStartup(bool value, bool apply = false);
	void SetSearchTemplatesPanelPinned(bool value, bool apply = false);
	void	SetInsImageAsking(const bool value, bool apply = false);
	void	SetIsInsClearImage(const bool value, bool apply = false);
	void	SetCreateBackupFile(const bool value, bool apply = false);
	void	SetShowFullPathInWindowTitle(const bool value, bool apply = false);
	void	SetUpdateChannel(UpdateChannel channel, bool apply = false);
	void	SetDocTreeItemState(const CString& item, bool state);
	void	SetShowWordsExcls(const bool value, bool apply = false);
	void	SetWordsDlgPosition(const WINDOWPLACEMENT& wpl,  bool apply = false);

	void	SetNeedRestart();

	// added by SeNS
	void	SetUseSpellChecker(const bool value, bool apply = false);
	void	SetHighlightMisspells(const bool value, bool apply = false);
	void	SetCheckRussianYoUsage(const bool value, bool apply = false);
	void	SetCustomDict(const ATL::CString &value, bool apply = false);
	void	SetCustomDictCodepage(const DWORD value, bool apply = false);
	void	SetNBSPChar(const ATL::CString &value, bool apply = false);
	void	AcknowledgeNBSPChange();
	void	SetChangeKeybLayout(const bool value, bool apply = false);
	void	SetKeybLayout(const DWORD value, bool apply = false);
	void	SetKeyboardLayoutId(const CString& value, bool apply = false);
	void	SetXMLSrcShowLineNumbers(const bool value, bool apply = false);
	void	SetImageType(const DWORD value, bool apply = false);
	void	SetJpegQuality(const DWORD value, bool apply = false);
	void	SetImageImportFormat(const DWORD value, bool apply = false);
	void	SetImageImportJpegQuality(const DWORD value, bool apply = false);
	void	SetImageImportKeepSupported(const bool value, bool apply = false);

	void	SetViewWidth(int width) { m_viewWidth = width; }
	void	SetViewHeight(int height) { m_viewHeight = height; }
	int		GetViewWidth() { return m_viewWidth; }
	int		GetViewHeight() { return m_viewHeight; }
	void	SetMainWindow(HWND hwnd) { m_hMainWindow = hwnd; }
	HWND	GetMainWindow() { return m_hMainWindow; }

};
