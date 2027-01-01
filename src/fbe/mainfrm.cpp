// MainFrm.cpp : implmentation of the CMainFrame class
//
/////////////////////////////////////////////////////////////////////////////
#include "stdafx.h"
#include "../common/BuildArchitecture.h"
#include "../common/diagnostics/TraceZone.h"
#include "../common/diagnostics/CoverageLambda.h"
#include "settings/ui/EditorFontFamilies.h"
#include <oleacc.h>
#include "scripts/ScriptExecutionContext.h"
#include "scripts/ScriptSettingsStore.h"
#include "settings/SettingsStore.h"
#include "XMLSerializer/XMLSerializer.h"
#include "scripts/ScriptDocumentResources.h"
#include "scripts/ScriptMenuBitmap.h"
#include "ui/PaletteMenuSnapshot.h"
#include <aclapi.h>
#include "clipboard/HtmlPasteSanitizer.h"
#include "scripts/ScriptCardBlock.h"
#include "scripts/ScriptCardParser.h"
#include "structure/BodyStructuralEditor.h"
#include "structure/StructuralTrace.h"
#include "table/TableGrid.h"
#include "document\DocumentLifecycleController.h"
#include "document/PendingDocument.h"
#include "document\DocumentLoader.h"
#include "document\DocumentOpenSource.h"
#include "document\DocumentSavePlan.h"
#include "document\DocumentSaveController.h"
#include "document\ui\DocumentFileDialogs.h"
#include "plugins/BatchConversionDialog.h"
#include "../common/conversion/ConversionSettingsDialog.h"
#include "archive\ui\ArchiveOpenCoordinator.h"

#include "MainFrm.h"
#include "utils/WindowRectangle.h"
#include "AboutBox.h"
#include "..\\common\\ModernFileDialog.h"
#include "settings\\ui\\SettingsDlg.h"
#include "Settings.h"

extern CSettings _Settings;
#include "testing/FileCloseSaveDialogProbe.h"
#include "testing/NewDocumentRuntimeProbe.h"
#include "testing/DocumentCleanupRuntimeProbe.h"
#include "settings/hotkeys/HotkeyStore.h"
#include "settings/SettingsPaths.h"
#include "XmlSourceThemes.h"
#include "ThemeManager.h"
#include "../common/win32/FontPreviewCoverage.h"
#include "settings\\EditorBackgrounds.h"
#include "utils.h"
#include "scripts/ScriptBinaryDocument.h"
#include "scripts/ScriptBinaryEdit.h"
#include "scripts/ScriptingDialogs.inl"
#include "scripts/ScriptExtendedDialogs.h"
#include "scripts/ScriptClipboard.h"
#include "scripts/ScriptStatus.h"
#include "scripts/ScriptDocumentSave.h"
#include "KeyboardLayoutSelection.h"
#include "RuntimeLocalization.h"
#include "settings/ui/ProfileTransferDialog.h"
#include "ImageImport.h"
#include "FictionBookFileType.h"
#include "Fb2QualityChecker.h"
#include "SearchReplace.h"
#include "search/ui/RegexHelpLauncher.h"
#include "search/SearchViewportPosition.h"
#include "document/NbspDisplay.h"
#include "document\\ArchiveRecentDocuments.h"
#include "document\\recent\\RecentDocumentsStore.h"
#include "document\\recent\\RecentDocumentsManager.h"
#include "document\\FileFingerprint.h"
#include "archive\\ArchiveReader.h"
#include "archive\\ArchiveDocumentResolver.h"
#include <thread>
#include <atomic>
#include <chrono>
#include <array>
#include "archive\\ArchiveDocumentWriter.h"
#include "recovery\\RecoveryService.h"
#include "xmlMatchedTagsHighlighter.h"
#include "StartupTrace.h"
#include "settings/ui/SettingsOpenTrace.h"
#include "ScriptDiagnostics.h"
#include "plugins\\PluginManager.h"
#include "plugins\\PluginApiV2.h"
#include "UiMetrics.h"
#include "ScriptsToolbarCustomizeDlg.h"
#include "ScriptToolbarManagerDlg.h"
#include "scripts\\ScriptCatalog.h"
#include "scripts\\ScriptCommandRegistry.h"
#include "source\\BodySourceSelectionTransfer.h"
#include "source\\SourceDocumentTransfer.h"
#include "source\\SourceViewDiagnostics.h"
#include "view\\ui\\EditorViewPresentationHost.h"
#include "view/ShellFileDropTarget.h"
#include "navigation\\LinkDomNavigation.h"
#include "LinkNavigation.h"
#include "XmlDeclaration.h"
#include "..\\common\\DeploymentContext.h"
#include "..\\common\\RuntimeLocalizationCommon.h"
#include "..\\common\\fb2\\Fb2BinaryInspector.h"
#include "toolbars\\PortableToolbarStore.h"
#include "scripts/ScriptToolbarPersistence.h"
#include "toolbars\\ToolbarLayoutAdapter.h"
#include "toolbars\\ToolbarFactory.h"
#include "toolbars\\TableToolbarCommands.h"
#include "testing\RuntimeTestScenarioMode.h"
#include "undo/UndoFailureRecovery.h"
#include "dom/MarkupUndoUnitScope.h"
#include "extras/SHA256.h"
#include <string>
#include <vector>
#include <memory>
#include <algorithm>
#include <map>
#include <psapi.h>
#include "source/XmlSelectionPosition.h"
#include <commoncontrols.h>

static const UINT_PTR RECOVERY_TIMER_ID = 0xFBE;
static const UINT_PTR IMAGE_IMPORT_TEST_TIMER_ID = 0xFBF;
static const UINT_PTR CARET_MARKER_TIMER_ID = 0xFC0;
static const UINT RECOVERY_INTERVAL_MS = 2 * 60 * 1000;
static const UINT RECOVERY_TYPING_DEBOUNCE_MS = 3 * 1000;
static const UINT RECOVERY_MAX_TYPING_DEFERRAL_MS = 15 * 1000;
static const UINT RECOVERY_BACKGROUND_POLL_MS = 100;
static const UINT SCRIPT_TOOLBAR_BAND_ID_FIRST = 0x6000;
static const UINT SCRIPT_TOOLBAR_BAND_ID_LAST = 0x6FFF;
static SourceEditorConfig BuildSourceEditorConfig();
static bool ValidateFb2BinarySemantics(FB::Doc* document, CString& error, CString& warning)
{
    error.Empty();
    warning.Empty();
    if (!document || document->GetDocumentFileType() != FictionBookFileType::Fb2) return true;
    MSXML2::IXMLDOMDocument2Ptr dom = document->CreateDOM(document->m_encoding, false);
    if (!dom) return true;
    dom->setProperty(bstr_t(L"SelectionLanguage"), variant_t(L"XPath"));
    dom->setProperty(bstr_t(L"SelectionNamespaces"), variant_t(L"xmlns:fb='http://www.gribuser.ru/xml/fictionbook/2.0'"));
    MSXML2::IXMLDOMNodeListPtr binaries;
    binaries = dom->selectNodes(bstr_t(L"/fb:FictionBook/fb:binary"));
    if (!binaries) return true;
    long count = 0;
    count = binaries->length;
    for (long index = 0; index < count; ++index) {
        MSXML2::IXMLDOMNodePtr node;
        MSXML2::IXMLDOMElementPtr element;
        node = binaries->item[index];
        if (!node || FAILED(node->QueryInterface(IID_PPV_ARGS(&element))) || !element) continue;
        _variant_t id, mime;
        id = element->getAttribute(bstr_t(L"id"));
        mime = element->getAttribute(bstr_t(L"content-type"));
        CComBSTR text;
        if (FAILED(node->get_text(&text))) continue;
        const std::wstring declared = V_VT(&mime) == VT_BSTR ? std::wstring(V_BSTR(&mime), ::SysStringLen(V_BSTR(&mime))) : std::wstring();
        const FbeFb2Binary::Inspection inspection = FbeFb2Binary::InspectBinary(
            declared, std::wstring(static_cast<const wchar_t*>(text), text.Length()));
        const CString binaryId = V_VT(&id) == VT_BSTR ? CString(V_BSTR(&id)) : CString(L"?");
        if (inspection.status == FbeFb2Binary::BinaryStatus::InvalidBase64 ||
            inspection.status == FbeFb2Binary::BinaryStatus::Empty) {
            error.Format(L"Binary '%s' has invalid content: %s.", static_cast<LPCWSTR>(binaryId), L"invalid or empty Base64");
            return false;
        }
        if (inspection.status == FbeFb2Binary::BinaryStatus::MissingMime ||
            inspection.status == FbeFb2Binary::BinaryStatus::MimeMismatch ||
            inspection.status == FbeFb2Binary::BinaryStatus::MimeAlias ||
            inspection.status == FbeFb2Binary::BinaryStatus::UnknownFormat) {
            CString itemWarning;
            if (inspection.status == FbeFb2Binary::BinaryStatus::MimeMismatch)
                itemWarning.Format(L"binary '%s': declared MIME %s, actual %s.", static_cast<LPCWSTR>(binaryId), inspection.declaredMime.c_str(), inspection.detectedMime.c_str());
            else if (inspection.status == FbeFb2Binary::BinaryStatus::MissingMime)
                itemWarning.Format(L"binary '%s': content-type is missing.", static_cast<LPCWSTR>(binaryId));
            else if (inspection.status == FbeFb2Binary::BinaryStatus::MimeAlias)
                itemWarning.Format(L"binary '%s': MIME alias %s.", static_cast<LPCWSTR>(binaryId), inspection.declaredMime.c_str());
            else
                itemWarning.Format(L"binary '%s': format is unknown.", static_cast<LPCWSTR>(binaryId));
            if (!warning.IsEmpty()) warning += L" ";
            warning += itemWarning;
        }
    }
    return true;
}

typedef FbeArchive::ResolvedDocument ResolvedOpenDocument;

namespace
{
struct RecoveryDiagnostics
{
	ULONGLONG attempts = 0, skippedClean = 0, deferredTyping = 0, written = 0;
	void Report()
	{
		const ULONGLONG total = attempts + skippedClean + deferredTyping;
		if (!StartupTrace::Enabled() || total == 0 || total % 64 != 0) return;
		CString message;
		message.Format(L"recovery-attempts=%llu; recovery-skipped-clean=%llu; recovery-deferred-typing=%llu; recovery-written=%llu", attempts, skippedClean, deferredTyping, written);
		StartupTrace::Event(L"performance", L"P430", message);
	}
};

RecoveryDiagnostics g_recoveryDiagnostics;
}

namespace
{
using ToolbarFactory::AutoSizeToolbar;
using ToolbarFactory::ImageListHasMaskPlane;
using ToolbarFactory::SetDialogFontForToolbarRow;
const int SCRIPT_COMMAND_COUNT = FbeScripts::ScriptCommandCount;
const int SCRIPT_FOLDER_MENU_ID_BASE = ID_EDIT_INS_SYMBOL + 101;
const int SCRIPT_FOLDER_MENU_ID_COUNT = 999;
static_assert(ID_SCRIPT_BASE + SCRIPT_COMMAND_COUNT < SCRIPT_FOLDER_MENU_ID_BASE, "Script and folder menu IDs overlap");
static_assert(ID_LAST_PLUGIN < ID_SPELL_REPLACE_FIRST, "Plug-in and spell suggestion command IDs overlap");
static_assert(ID_PLUGIN_IMPORT_LAST < ID_PLUGIN_EXPORT_FIRST, "Import and export command ranges overlap");
static_assert(ID_SCRIPT_BASE + SCRIPT_COMMAND_COUNT < ID_PLUGIN_IMPORT_FIRST, "Plug-in and script command ranges overlap");
static_assert(ID_PLUGIN_EXPORT_LAST < ID_LAST_SCRIPT, "Plug-in and regular command ranges overlap");
static_assert(ID_SCRIPT_BASE + SCRIPT_COMMAND_COUNT < ID_SPELL_REPLACE_FIRST, "Script and spell suggestion command IDs overlap");
static_assert(ID_SPELL_REPLACE_LAST < ID_SCI_COLLAPSE_BASE, "Scintilla and spell suggestion command IDs overlap");
static_assert(ID_SPELL_REPLACE_LAST < 0xffff, "Spell suggestion command IDs must fit in WM_COMMAND");
static_assert(ID_FILE_MRU_LAST <= 0xffff, "MRU command IDs must fit in WM_COMMAND");
static_assert(SCRIPT_FOLDER_MENU_ID_BASE > ID_EDIT_INS_SYMBOL + 100, "Folder menu IDs overlap symbol commands");
static_assert(SCRIPT_FOLDER_MENU_ID_BASE + SCRIPT_FOLDER_MENU_ID_COUNT < ID_NEXT_ITEM, "Folder menu IDs overlap regular commands");

std::map<UINT, HBITMAP> g_ownedNativeMenuBitmaps;
std::map<UINT, UINT> g_ownedNativeMenuBitmapResources;
struct RebarThemeState
{
	LONG_PTR bandBorderBit;
	bool darkApplied;
};
std::map<HWND, RebarThemeState> g_rebarBaseStyles;
struct RebarBandThemeState
{
	UINT themeBits;
	COLORREF back;
	COLORREF fore;
	HWND child;
	bool darkApplied;
};
std::map<HWND, std::map<UINT, RebarBandThemeState> > g_rebarBaseBandStyles;

const UINT_PTR kMainRebarThemeSubclassId = 0x46425242; // "FBRB"

LRESULT CALLBACK MainRebarThemeProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR, DWORD_PTR)
{
	if(message == WM_SETCURSOR && LOWORD(lParam) == HTCLIENT)
	{
		RBHITTESTINFO hit = {}; ::GetCursorPos(&hit.pt); ::ScreenToClient(window, &hit.pt);
		if(::SendMessage(window, RB_HITTEST, 0, reinterpret_cast<LPARAM>(&hit)) >= 0 && (hit.flags & RBHT_GRABBER))
		{
			::SetCursor(::LoadCursor(NULL, IDC_SIZEALL)); return TRUE;
		}
	}
	if(message == WM_NCDESTROY)
	{
		g_rebarBaseStyles.erase(window);
		g_rebarBaseBandStyles.erase(window);
		::RemoveWindowSubclass(window, MainRebarThemeProc, kMainRebarThemeSubclassId);
		return ::DefSubclassProc(window, message, wParam, lParam);
	}
	UINT deletedBandId = 0;
	if(message == RB_DELETEBAND)
	{
		REBARBANDINFO info = {}; info.cbSize = sizeof(info); info.fMask = RBBIM_ID;
		if(::SendMessageW(window, RB_GETBANDINFO, wParam, reinterpret_cast<LPARAM>(&info))) deletedBandId = info.wID;
	}
	const LRESULT result = ::DefSubclassProc(window, message, wParam, lParam);
	if(message == RB_DELETEBAND && result && deletedBandId != 0)
		g_rebarBaseBandStyles[window].erase(deletedBandId);
	if(message != WM_PAINT || !ThemeManager::UsesPaletteSurface()) return result;
	HDC dc = ::GetWindowDC(window);
	if(dc == NULL) return result;
	const int count = static_cast<int>(::SendMessage(window, RB_GETBANDCOUNT, 0, 0));
	for(int band = 0; band < count; ++band)
	{
		RECT rect = {};
		if(!::SendMessage(window, RB_GETRECT, band, reinterpret_cast<LPARAM>(&rect)) || rect.bottom <= rect.top) continue;
		REBARBANDINFO info = {}; info.cbSize = sizeof(info); info.fMask = RBBIM_CHILD | RBBIM_STYLE;
		if(::SendMessage(window, RB_GETBANDINFO, band, reinterpret_cast<LPARAM>(&info)) &&
			(info.fStyle & RBBS_NOGRIPPER) == 0 && ::IsWindow(info.hwndChild))
		{
			RECT child = {}; ::GetWindowRect(info.hwndChild, &child);
			::MapWindowPoints(NULL, window, reinterpret_cast<POINT*>(&child), 2);
			RECT grip = { rect.left, rect.top, (std::min)(child.left, rect.left + 12), rect.bottom - 1 };
			if(grip.right > grip.left + 5)
			{
				::FillRect(dc, &grip, ThemeManager::ControlBrush());
				const HGDIOBJ oldPen = ::SelectObject(dc, ::GetStockObject(DC_PEN));
				::SetDCPenColor(dc, ThemeManager::BorderColor());
				const int center = (grip.top + grip.bottom) / 2;
				for(int offset = -3; offset <= 3; offset += 3)
				{
					::MoveToEx(dc, grip.left + 4, center + offset, NULL);
					::LineTo(dc, grip.left + 8, center + offset);
				}
				::SelectObject(dc, oldPen);
			}
		}
		RECT border = { rect.left, rect.bottom - 1, rect.right, rect.bottom };
		::FillRect(dc, &border, ThemeManager::Brush(THEME_COLOR_BORDER));
	}
	::ReleaseDC(window, dc);
	return result;
}

void RegisterOwnedNativeMenuBitmap(HINSTANCE module, UINT bitmapResourceId, UINT commandId, UINT dpi)
{
	HBITMAP source = static_cast<HBITMAP>(::LoadImage(module, MAKEINTRESOURCE(bitmapResourceId), IMAGE_BITMAP, 0, 0, LR_CREATEDIBSECTION));
	if(source == NULL) return;
	HBITMAP bitmap = ToolbarFactory::CreateScaledAlphaBitmap(source, 16, UiMetrics::ScaleForDpi(16, _Settings.InterfaceIconDpi(dpi)));
	::DeleteObject(source);
	if(bitmap == NULL) return;
	const auto previous = g_ownedNativeMenuBitmaps.find(commandId);
	HBITMAP old = previous == g_ownedNativeMenuBitmaps.end() ? NULL : previous->second;
	g_ownedNativeMenuBitmaps[commandId] = bitmap;
	g_ownedNativeMenuBitmapResources[commandId] = bitmapResourceId;
	ThemeManager::RegisterNativeMenuBitmap(commandId, bitmap);
	if(old != NULL) ::DeleteObject(old);
}

void ReleaseOwnedNativeMenuBitmaps()
{
	for(std::map<UINT, HBITMAP>::iterator it = g_ownedNativeMenuBitmaps.begin(); it != g_ownedNativeMenuBitmaps.end(); ++it)
	{
		ThemeManager::UnregisterNativeMenuBitmap(it->first);
		::DeleteObject(it->second);
	}
	g_ownedNativeMenuBitmaps.clear();
}

void RebuildOwnedNativeMenuBitmaps(HINSTANCE module, UINT dpi)
{
	const std::map<UINT, UINT> resources = g_ownedNativeMenuBitmapResources;
	ReleaseOwnedNativeMenuBitmaps();
	for(std::map<UINT, UINT>::const_iterator it = resources.begin(); it != resources.end(); ++it)
		RegisterOwnedNativeMenuBitmap(module, it->second, it->first, dpi);
}

// WTL uses this image list and its parallel command array for light menus.
// Copy only non-script entries: script visuals keep their own lifetime and
// refresh path. Existing explicit menu resources take precedence.
void RegisterCommandBarNativeMenuBitmaps(CMainCommandBar& bar, UINT dpi, const PluginUiController& plugins, bool refreshSvg = false)
{
	if(bar.m_hImageList == NULL) return;
	const int count = (std::min)(bar.m_arrCommand.GetSize(), ::ImageList_GetImageCount(bar.m_hImageList));
	const UINT iconDpi = _Settings.InterfaceIconDpi(dpi);
	const int size = UiMetrics::ScaleForDpi(16, iconDpi);
	CImageList svgImages;
	const auto svgCommands = ToolbarFactory::ToolbarImageCommands(IDR_MAINFRAME);
	const bool svgReady = ToolbarFactory::CreateCommandToolbarImages(svgImages, IDR_MAINFRAME, iconDpi, 16);
	CImageListManaged svgOwner(svgImages.Detach());
	for(int index = 0; index < count; ++index)
	{
		const UINT command = bar.m_arrCommand[index];
		const auto svgCommand = std::find(svgCommands.begin(), svgCommands.end(), command);
		const bool hasSvg = svgReady && svgCommand != svgCommands.end();
		const auto previous = g_ownedNativeMenuBitmaps.find(command);
		if((command >= ID_SCRIPT_BASE && command <= ID_SCRIPT_BASE + SCRIPT_COMMAND_COUNT) ||
			(command >= SCRIPT_FOLDER_MENU_ID_BASE && command <= SCRIPT_FOLDER_MENU_ID_BASE + SCRIPT_FOLDER_MENU_ID_COUNT) ||
			(previous != g_ownedNativeMenuBitmaps.end() && !(refreshSvg && hasSvg))) continue;
		HICON icon = plugins.LoadMenuIcon(command, size);
		const bool pluginIcon = icon != NULL;
		const bool svgIcon = !pluginIcon && hasSvg;
		if(svgIcon) icon = ::ImageList_GetIcon(svgOwner, static_cast<int>(svgCommand - svgCommands.begin()), ILD_TRANSPARENT);
		if(!icon) icon = ::ImageList_GetIcon(bar.m_hImageList, index, ILD_TRANSPARENT);
		if(!icon) continue;
		HBITMAP bitmap = FbeScripts::Detail::CreateMenuBitmap(icon, size);
		::DestroyIcon(icon);
		if(bitmap == NULL) continue;
		const HBITMAP old = previous == g_ownedNativeMenuBitmaps.end() ? nullptr : previous->second;
		g_ownedNativeMenuBitmaps[command] = bitmap;
		ThemeManager::RegisterNativeMenuBitmap(command, bitmap, !pluginIcon && !svgIcon, pluginIcon || svgIcon);
		if(old) ::DeleteObject(old);
	}
}

// Keep the command-bar's fixed-size list for WTL's standard and classic
// menu drawing. Replace matching cells by command ID, independent of order.
void UpdateStandardSvgMenuIcons(CMainCommandBar& bar)
{
	CImageList images;
	if(!ToolbarFactory::CreateCommandToolbarImages(images, IDR_MAINFRAME, 96, 16)) return;
	CImageListManaged owner(images.Detach());
	const auto commands = ToolbarFactory::ToolbarImageCommands(IDR_MAINFRAME);
	for(size_t index = 0; index < commands.size(); ++index)
	{
		if(bar.m_arrCommand.Find(static_cast<WORD>(commands[index])) < 0) continue;
		CIcon icon(::ImageList_GetIcon(owner, static_cast<int>(index), ILD_TRANSPARENT));
		if(!icon.IsNull()) bar.ReplaceIcon(icon, commands[index]);
	}
}
void ApplyMainRebarTheme(CReBarCtrl& rebar)
{
	if(!::IsWindow(rebar)) return;
	const HWND window = rebar;
	const bool dark = ThemeManager::UsesPaletteSurface();
	ThemeManager::ApplyToWindow(window);
	::SetWindowSubclass(window, MainRebarThemeProc, kMainRebarThemeSubclassId, 0);
	const LONG_PTR currentStyle = ::GetWindowLongPtr(window, GWL_STYLE);
	std::map<HWND, RebarThemeState>::iterator style = g_rebarBaseStyles.find(window);
	if(style == g_rebarBaseStyles.end())
		style = g_rebarBaseStyles.insert(std::make_pair(window,
			RebarThemeState{ currentStyle & RBS_BANDBORDERS, false })).first;
	if(!style->second.darkApplied) style->second.bandBorderBit = currentStyle & RBS_BANDBORDERS;
	const LONG_PTR themedStyle = (currentStyle & ~static_cast<LONG_PTR>(RBS_BANDBORDERS)) |
		(dark ? 0 : style->second.bandBorderBit);
	if(themedStyle != currentStyle) ::SetWindowLongPtr(window, GWL_STYLE, themedStyle);
	style->second.darkApplied = dark;
	::SendMessage(window, RB_SETBKCOLOR, 0, dark ? ThemeManager::ControlColor() : ::GetSysColor(COLOR_BTNFACE));
	std::map<UINT, RebarBandThemeState>& baseBands = g_rebarBaseBandStyles[window];
	for(int index = 0; index < static_cast<int>(rebar.GetBandCount()); ++index)
	{
		REBARBANDINFO info = {}; info.cbSize = sizeof(info); info.fMask = RBBIM_ID | RBBIM_CHILD | RBBIM_STYLE | RBBIM_COLORS;
		if(!rebar.GetBandInfo(index, &info)) continue;
		std::map<UINT, RebarBandThemeState>::iterator saved = baseBands.find(info.wID);
		if(saved == baseBands.end() || saved->second.child != info.hwndChild)
		{
			RebarBandThemeState base = { info.fStyle & (RBBS_CHILDEDGE | RBBS_NOGRIPPER),
				info.clrBack, info.clrFore, info.hwndChild, false };
			saved = baseBands.insert_or_assign(info.wID, base).first;
		}
		RebarBandThemeState& base = saved->second;
		if(!base.darkApplied)
		{
			base.themeBits = info.fStyle & (RBBS_CHILDEDGE | RBBS_NOGRIPPER);
			base.back = info.clrBack; base.fore = info.clrFore;
		}
		const UINT targetStyle = (info.fStyle & ~(RBBS_CHILDEDGE | RBBS_NOGRIPPER)) |
			(dark ? (base.themeBits & RBBS_NOGRIPPER) : base.themeBits);
		const COLORREF targetBack = dark ? ThemeManager::ControlColor() : base.back;
		const COLORREF targetFore = dark ? ThemeManager::TextColor() : base.fore;
		if(info.fStyle != targetStyle || info.clrBack != targetBack || info.clrFore != targetFore)
		{
			info.fStyle = targetStyle; info.clrBack = targetBack; info.clrFore = targetFore;
			rebar.SetBandInfo(index, &info);
		}
		base.darkApplied = dark;
	}
	if(themedStyle != currentStyle)
		::SetWindowPos(window, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
}

const UINT_PTR kStatusBarThemeSubclassId = 0x46425342; // "FBSB"

thread_local bool g_rejectThemedMessageButton = false;
thread_local bool g_rejectedThemedMessageButton = false;

LRESULT CALLBACK RejectThemedMessageButtonForTest(int code, WPARAM wParam, LPARAM lParam)
{
	if(code == HCBT_CREATEWND && g_rejectThemedMessageButton)
	{
		const CBT_CREATEWND* creating = reinterpret_cast<const CBT_CREATEWND*>(lParam);
		const CREATESTRUCT* details = creating != NULL ? creating->lpcs : NULL;
		wchar_t parentClass[64] = {};
		if(details != NULL && details->hwndParent != NULL && details->lpszClass != NULL &&
			HIWORD(reinterpret_cast<ULONG_PTR>(details->lpszClass)) != 0 &&
			::lstrcmpiW(details->lpszClass, WC_BUTTONW) == 0 &&
			::GetClassNameW(details->hwndParent, parentClass, _countof(parentClass)) != 0 &&
			::lstrcmpiW(parentClass, L"FBEThemedMessageDialog") == 0)
		{
			g_rejectThemedMessageButton = false;
			g_rejectedThemedMessageButton = true;
			return 1; // Fail exactly this child creation; the native fallback remains available.
		}
	}
	return ::CallNextHookEx(NULL, code, wParam, lParam);
}

LRESULT CALLBACK StatusBarThemeProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR, DWORD_PTR)
{
	if(message == WM_NCDESTROY)
	{
		::RemoveWindowSubclass(window, StatusBarThemeProc, kStatusBarThemeSubclassId);
		return ::DefSubclassProc(window, message, wParam, lParam);
	}
	const bool dark = ThemeManager::UsesPaletteSurface();
	if(!dark) return ::DefSubclassProc(window, message, wParam, lParam);
	if(message == WM_ERASEBKGND) return 1;
	if(message != WM_PAINT) return ::DefSubclassProc(window, message, wParam, lParam);

	PAINTSTRUCT paint = {}; HDC dc = ::BeginPaint(window, &paint);
	if(dc == NULL) return 0;
	RECT client = {}; ::GetClientRect(window, &client);
	::FillRect(dc, &client, ThemeManager::ControlBrush());
	RECT topBorder = { client.left, client.top, client.right, client.top + 1 };
	::FillRect(dc, &topBorder, ThemeManager::Brush(THEME_COLOR_BORDER));
	HFONT font = reinterpret_cast<HFONT>(::SendMessage(window, WM_GETFONT, 0, 0));
	if(font == NULL) font = UiMetrics::DialogFont();
	HGDIOBJ oldFont = font ? ::SelectObject(dc, font) : NULL;
	TEXTMETRIC metrics = {}; ::GetTextMetrics(dc, &metrics);
	const UINT dpi = UiMetrics::DpiForWindow(window);
	const int leftPadding = UiMetrics::ScaleForDpi(6, dpi);
	const int rightPadding = UiMetrics::ScaleForDpi(4, dpi);
	const bool simple = ::SendMessage(window, SB_ISSIMPLE, 0, 0) != 0;
	const int count = simple ? 1 : static_cast<int>(::SendMessage(window, SB_GETPARTS, 0, 0));
	for(int index = 0; index < count; ++index)
	{
		RECT pane = client;
		const int part = simple ? SB_SIMPLEID : index;
		if(!simple && !::SendMessage(window, SB_GETRECT, part, reinterpret_cast<LPARAM>(&pane))) continue;
		if(index != 0)
		{
			RECT separator = { pane.left, pane.top + 2, pane.left + 1, pane.bottom - 2 };
			::FillRect(dc, &separator, ThemeManager::Brush(THEME_COLOR_SEPARATOR));
		}
		// SB_GETTEXTW has no buffer-size parameter.  Query and consume the
		// length synchronously on the status bar's owner thread, and never
		// interpret an owner-drawn pane's application data as a string.
		const LRESULT textInfo = ::SendMessageW(window, SB_GETTEXTLENGTHW, part, 0);
		if(textInfo == -1 || (HIWORD(static_cast<DWORD>(textInfo)) & SBT_OWNERDRAW) != 0)
			continue;
		const size_t textLength = LOWORD(static_cast<DWORD>(textInfo));
		std::vector<wchar_t> text(textLength + 1, L'\0');
		if(textLength != 0)
			::SendMessageW(window, SB_GETTEXTW, part, reinterpret_cast<LPARAM>(text.data()));
		::SetBkMode(dc, TRANSPARENT);
		::SetTextColor(dc, index == 0 ? ThemeManager::TextColor() : ThemeManager::SecondaryTextColor());
		pane.left += leftPadding; pane.right -= rightPadding;
		const int paneHeight = pane.bottom - pane.top;
		const int textHeight = static_cast<int>(metrics.tmHeight);
		const int textTop = pane.top + (std::max)(0, (paneHeight - textHeight) / 2);
		pane.top = textTop; pane.bottom = textTop + textHeight;
		::DrawTextW(dc, text.data(), -1, &pane, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
	}
	if((::GetWindowLongPtr(window, GWL_STYLE) & SBARS_SIZEGRIP) != 0)
	{
		const HGDIOBJ oldPen = ::SelectObject(dc, ::GetStockObject(DC_PEN));
		::SetDCPenColor(dc, ThemeManager::SeparatorColor());
		const int size = ::GetSystemMetrics(SM_CXVSCROLL);
		for(int offset = 4; offset <= size - 3; offset += 4)
		{
			const int left = client.right - offset;
			const int top = client.bottom - 3;
			::MoveToEx(dc, left, top, NULL);
			::LineTo(dc, client.right - 3, client.bottom - offset);
		}
		::SelectObject(dc, oldPen);
	}
	if(oldFont != NULL) ::SelectObject(dc, oldFont);
	::EndPaint(window, &paint);
	return 0;
}


static WORD MruCommandId(int offset)
{
	ATLASSERT(offset >= 0 && ID_FILE_MRU_FIRST + offset <= ID_FILE_MRU_LAST);
	return static_cast<WORD>(static_cast<UINT>(ID_FILE_MRU_FIRST) + static_cast<UINT>(offset));
}

static bool AddCommandBarBitmapFromModule(CMainCommandBar& commandBar, HINSTANCE module,
	UINT bitmapResourceId, UINT commandId)
{
	HBITMAP bitmap = static_cast<HBITMAP>(::LoadImage(module, MAKEINTRESOURCE(bitmapResourceId),
		IMAGE_BITMAP, 0, 0, LR_CREATEDIBSECTION));
	if(bitmap == NULL)
		return false;

	// The legacy 16x16 table-menu BMPs use magenta only as their transparent
	// canvas.  Scope the WTL mask override to this registration so the command
	// bar's global/default mask remains untouched for every other bitmap.
	const COLORREF previousMask = commandBar.SetImageMaskColor(RGB(255, 0, 255));
	const BOOL added = commandBar.AddBitmap(bitmap, commandId);
	commandBar.SetImageMaskColor(previousMask);
	::DeleteObject(bitmap);
	return added != FALSE;
}

static CString StripMenuMnemonics(const CString& text)
{
	CString result;
	for (int index = 0; index < text.GetLength(); ++index)
	{
		if (text[index] != L'&') { result += text[index]; continue; }
		if (index + 1 < text.GetLength() && text[index + 1] == L'&') result += text[++index];
	}
	return result;
}

const UINT_PTR kMainMenuBarThemeSubclassId = 0xFBE6;
const UINT_PTR kMainMenuBarWindowThemeSubclassId = 0xFBE7;

void ApplyMainMenuRebarBandTheme(CReBarCtrl& rebar, HWND menuBar)
{
	if(!::IsWindow(rebar) || !::IsWindow(menuBar)) return;
	for(int band = 0; band < static_cast<int>(rebar.GetBandCount()); ++band)
	{
		REBARBANDINFO info = {}; info.cbSize = sizeof(info); info.fMask = RBBIM_ID | RBBIM_CHILD | RBBIM_COLORS | RBBIM_STYLE;
		if(!rebar.GetBandInfo(band, &info) || info.hwndChild != menuBar) continue;
		if(ThemeManager::UsesPaletteSurface())
		{
			info.clrBack = ThemeManager::ControlColor();
			info.clrFore = ThemeManager::TextColor();
			rebar.SetBandInfo(band, &info);
		}
		return;
	}
}

void ApplyContextAttributeRebarBandTheme(CReBarCtrl& rebar, const ContextAttributeBars& bars)
{
	if(!::IsWindow(rebar)) return;
	const HWND contextBars[] = { bars.LinksBar(), bars.TableBar(), bars.TableBar2() };
	for(int band = 0; band < static_cast<int>(rebar.GetBandCount()); ++band)
	{
		REBARBANDINFO info = {}; info.cbSize = sizeof(info); info.fMask = RBBIM_ID | RBBIM_CHILD | RBBIM_COLORS | RBBIM_STYLE;
		if(!rebar.GetBandInfo(band, &info)) continue;
		bool isContextBar = false;
		for(HWND contextBar : contextBars)
			if(info.hwndChild == contextBar) { isContextBar = true; break; }
		if(!isContextBar) continue;
		if(ThemeManager::UsesPaletteSurface())
		{
			info.clrBack = ThemeManager::ControlColor();
			info.clrFore = ThemeManager::TextColor();
			rebar.SetBandInfo(band, &info);
		}
	}
}

bool ShowNativeMainMenuPopup(HWND commandBar, int item)
{
	const HMENU menu = reinterpret_cast<HMENU>(::SendMessage(commandBar, CBRM_GETMENU, 0, 0));
	if(menu == NULL || item < 0 || item >= ::GetMenuItemCount(menu)) return false;
	const HMENU popup = ::GetSubMenu(menu, item);
	if(popup == NULL) return false;

	RECT itemRect = {};
	if(!::SendMessage(commandBar, TB_GETITEMRECT, item, reinterpret_cast<LPARAM>(&itemRect))) return false;
	POINT point = { itemRect.left, itemRect.bottom };
	::ClientToScreen(commandBar, &point);
	// The command bar is hosted in a rebar. Route menu notifications to the
	// frame so its WTL update map refreshes the source before palette drawing.
	const HWND owner = ::GetAncestor(commandBar, GA_ROOT);
	// This popup uses the native renderer. Do not prepare WTL owner-draw data
	// outside its TrackPopupMenu lifecycle. Native bitmaps are scoped to this
	// call so the next light-theme WTL popup sees ordinary string items.
	const UINT command = ThemeManager::TrackPopupMenu(popup,
		TPM_LEFTALIGN | TPM_TOPALIGN | TPM_LEFTBUTTON, point.x, point.y, owner);
	if(command != 0)
		::SendMessage(owner, WM_COMMAND, MAKEWPARAM(command, 0), 0);
	return true;
}

LRESULT CALLBACK MainMenuBarWindowThemeProc(HWND window, UINT message, WPARAM wParam,
	LPARAM lParam, UINT_PTR, DWORD_PTR)
{
	if(ThemeManager::UsesPaletteSurface())
	{
		int item = -1;
		if(message == WM_LBUTTONDOWN)
		{
			POINT point = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
			item = static_cast<int>(::SendMessage(window, TB_HITTEST, 0, reinterpret_cast<LPARAM>(&point)));
		}
		else if(message == WM_KEYDOWN && (wParam == VK_DOWN || wParam == VK_RETURN || wParam == VK_SPACE))
			item = static_cast<int>(::SendMessage(window, TB_GETHOTITEM, 0, 0));
		if(item >= 0 && ShowNativeMainMenuPopup(window, item)) return 0;
	}

	const LRESULT result = ::DefSubclassProc(window, message, wParam, lParam);
	if(message == WM_FBE_THEMECHANGED)
	{
		// ThemeManager uses a classic palette for the command-bar surface.  Its
		// attached menu must still keep the modern native menu visual style.
		const bool dark = ThemeManager::IsDark() && !ThemeManager::IsHighContrast();
		::SetWindowTheme(window, dark ? L"DarkMode_Explorer" : L"Explorer", NULL);
		::SendMessage(window, WM_SETTINGCHANGE, 0, 0);
		::RedrawWindow(window, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME);
	}
	return result;
}

LRESULT CALLBACK MainMenuBarThemeProc(HWND window, UINT message, WPARAM wParam,
	LPARAM lParam, UINT_PTR, DWORD_PTR reference)
{
	if(message == WM_MENUSELECT && lParam && !(HIWORD(wParam) & MF_POPUP)) {
		const WORD command = LOWORD(wParam);
		if(command == ID_FILE_MERGE_FB2 || command == ID_FILE_SPLIT_FB2) {
			const LRESULT result = ::DefSubclassProc(window, message, wParam, lParam);
			HWND status = ::GetDlgItem(window, ATL_IDW_STATUS_BAR);
			CString text = FbeLoadRuntimeString(command);
			const int separator = text.Find(L'\n');
			if(separator >= 0) text.Truncate(separator);
			if(status) ::SendMessageW(status, SB_SETTEXTW, SB_SIMPLEID | SBT_NOBORDERS,
				reinterpret_cast<LPARAM>(text.GetString()));
			return result;
		}
	}
	if(message != WM_NOTIFY || !ThemeManager::UsesPaletteSurface())
		return ::DefSubclassProc(window, message, wParam, lParam);

	LPNMHDR header = reinterpret_cast<LPNMHDR>(lParam);
	const HWND menuBar = reinterpret_cast<HWND>(reference);
	if(header == NULL || header->hwndFrom != menuBar || header->code != NM_CUSTOMDRAW)
		return ::DefSubclassProc(window, message, wParam, lParam);

	NMTBCUSTOMDRAW* draw = reinterpret_cast<NMTBCUSTOMDRAW*>(header);
	if(draw->nmcd.dwDrawStage == CDDS_PREPAINT)
	{
		RECT client = {}; ::GetClientRect(menuBar, &client);
		::FillRect(draw->nmcd.hdc, &client, ThemeManager::ControlBrush());
		return CDRF_NOTIFYITEMDRAW | CDRF_NOTIFYPOSTPAINT;
	}
	if(draw->nmcd.dwDrawStage == CDDS_POSTPAINT)
	{
		RECT border = {}; ::GetClientRect(menuBar, &border);
		if(border.bottom > border.top) { border.top = border.bottom - 1; ::FillRect(draw->nmcd.hdc, &border, ThemeManager::Brush(THEME_COLOR_BORDER)); }
		return CDRF_DODEFAULT;
	}
	if(draw->nmcd.dwDrawStage != CDDS_ITEMPREPAINT)
		return CDRF_DODEFAULT;

	const bool disabled = (draw->nmcd.uItemState & (CDIS_DISABLED | CDIS_GRAYED)) != 0;
	const bool pressed = (draw->nmcd.uItemState & CDIS_SELECTED) != 0;
	const bool hot = (draw->nmcd.uItemState & CDIS_HOT) != 0;
	const ThemeColorRole surface = pressed ? THEME_COLOR_PRESSED : hot ? THEME_COLOR_HOVER : THEME_COLOR_CONTROL;
	::FillRect(draw->nmcd.hdc, &draw->nmcd.rc, ThemeManager::Brush(surface));
	if(hot || pressed)
		::FrameRect(draw->nmcd.hdc, &draw->nmcd.rc, ThemeManager::Brush(THEME_COLOR_BORDER));

	wchar_t text[256] = {};
	TBBUTTONINFOW button = {}; button.cbSize = sizeof(button); button.dwMask = TBIF_TEXT;
	button.pszText = text; button.cchText = _countof(text);
	::SendMessage(menuBar, TB_GETBUTTONINFOW, static_cast<WPARAM>(draw->nmcd.dwItemSpec), reinterpret_cast<LPARAM>(&button));
	RECT textRect = draw->nmcd.rc; ::InflateRect(&textRect, -6, 0);
	HFONT font = reinterpret_cast<HFONT>(::SendMessage(menuBar, WM_GETFONT, 0, 0));
	HGDIOBJ oldFont = font ? ::SelectObject(draw->nmcd.hdc, font) : NULL;
	::SetBkMode(draw->nmcd.hdc, TRANSPARENT);
	::SetTextColor(draw->nmcd.hdc, disabled ? ThemeManager::DisabledTextColor() : ThemeManager::TextColor());
	::DrawTextW(draw->nmcd.hdc, text, -1, &textRect,
		DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
	if(oldFont) ::SelectObject(draw->nmcd.hdc, oldFont);
	return CDRF_SKIPDEFAULT;
}

}


CMainCommandBar::IconMetrics::IconMetrics(CMainCommandBar& commandBar, int size)
	: bar(commandBar), bitmap(bar.m_szBitmap), button(bar.m_szButton)
{
	bar.m_szBitmap = { size, size };
	bar.m_szButton = { size + 2 * s_kcxButtonMargin, size + 2 * s_kcyButtonMargin };
}

CMainCommandBar::IconMetrics::~IconMetrics()
{
	bar.m_szBitmap = bitmap;
	bar.m_szButton = button;
}

int CMainCommandBar::MenuIconSize() const
{
	return UiMetrics::ScaleForDpi(16, _Settings.InterfaceIconDpi(UiMetrics::DpiForWindow(m_hWnd)));
}

void CMainCommandBar::GetSystemSettings()
{
	Base::GetSystemSettings();
	ApplyUiFont();
}

void CMainCommandBar::ApplyUiFont()
{
	LOGFONTW desired = {}, current = {};
	if(!::GetObjectW(UiMetrics::MenuFontForWindow(m_hWnd), sizeof(desired), &desired)) return;
	// WTL owns its measurement font. Clone the shared font so WTL may
	// replace its own handle during a system-settings notification.
	if(!m_fontMenu.m_hFont || !m_fontMenu.GetLogFont(current) || memcmp(&current, &desired, sizeof(desired)) != 0)
	{
		CFont replacement;
		if(!replacement.CreateFontIndirect(&desired)) return;
		SetFont(replacement);
		if(m_fontMenu.m_hFont) m_fontMenu.DeleteObject();
		m_fontMenu.Attach(replacement.Detach());
	}
	else if(GetFont() != m_fontMenu.m_hFont) SetFont(m_fontMenu);
	CClientDC dc(m_hWnd);
	const HFONT previous = dc.SelectFont(m_fontMenu);
	RECT text = {};
	dc.DrawText(L"\t", -1, &text, DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_CALCRECT);
	m_cxExtraSpacing = 0;
	if(text.right - text.left < 4)
	{
		::SetRectEmpty(&text);
		dc.DrawText(L"x", -1, &text, DT_SINGLELINE | DT_LEFT | DT_VCENTER | DT_CALCRECT);
		m_cxExtraSpacing = text.right - text.left;
	}
	dc.SelectFont(previous);
	AutoSize();
}

BOOL CMainCommandBar::DoTrackPopupMenu(HMENU menu, UINT flags, int x, int y, LPTPMPARAMS params)
{
	m_scaledImages.Destroy();
	m_scaledIndices.clear();
	return Base::DoTrackPopupMenu(menu, flags, x, y, params);
}

int CMainCommandBar::ScaledImage(int index, int size)
{
	if(m_cachedMenuIconSize != size)
	{
		m_scaledImages.Destroy();
		m_scaledIndices.clear();
		m_cachedMenuIconSize = size;
	}
	const UINT command = m_arrCommand[index];
	const auto cached = m_scaledIndices.find(command);
	if(cached != m_scaledIndices.end()) return cached->second;
	if(!m_scaledImages && !m_scaledImages.Create(size, size, ILC_COLOR32 | ILC_MASK, 8, 8)) return -1;
	HBITMAP registered = ThemeManager::NativeMenuBitmap(command);
	BITMAP info = {};
	CBitmap scaled;
	if(!registered || ::GetObject(registered, sizeof(info), &info) != sizeof(info) ||
		info.bmWidth != size || info.bmHeight != size || info.bmBitsPixel != 32)
	{
		CIcon source(::ImageList_GetIcon(m_hImageList, index, ILD_TRANSPARENT));
		scaled.Attach(FbeScripts::Detail::CreateMenuBitmap(source, size));
		registered = scaled;
	}
	const int result = registered ? m_scaledImages.Add(registered) : -1;
	if(result >= 0) m_scaledIndices.emplace(command, result);
	return result;
}

void CMainCommandBar::MeasureItem(LPMEASUREITEMSTRUCT item)
{
	const IconMetrics metrics(*this, MenuIconSize());
	Base::MeasureItem(item);
}

void CMainCommandBar::DrawSubmenuArrow(const DRAWITEMSTRUCT& item) const
{
	// Windows 7 supplies its own glyph. Limit the fallback to Windows 11.
	if(!ThemeManager::IsWindows11OrLater()) return;

	const HMENU menu = reinterpret_cast<HMENU>(item.hwndItem);
	MENUITEMINFOW info = {};
	info.cbSize = sizeof(info);
	info.fMask = MIIM_DATA | MIIM_SUBMENU;
	if(!::GetMenuItemInfoW(menu, item.itemID, FALSE, &info) || info.dwItemData != item.itemData)
	{
		// Submenus can share command IDs. Match this row by its WTL draw data.
		const int count = ::GetMenuItemCount(menu);
		int position = 0;
		for(; position < count; ++position)
		{
			if(::GetMenuItemInfoW(menu, position, TRUE, &info) && info.dwItemData == item.itemData)
				break;
		}
		if(position >= count) return;
	}
	if(!info.hSubMenu) return;

	const UINT dpi = UiMetrics::DpiForWindow(m_hWnd);
	const int x = item.rcItem.right - UiMetrics::ScaleForDpi(9, dpi);
	const int y = (item.rcItem.top + item.rcItem.bottom) / 2;
	const int half = UiMetrics::ScaleForDpi(3, dpi);
	const POINT arrow[] = {{x - half, y - half}, {x - half, y + half}, {x + half, y}};
	const bool disabled = (item.itemState & (ODS_DISABLED | ODS_GRAYED)) != 0;
	const bool selected = (item.itemState & ODS_SELECTED) != 0;
	const HGDIOBJ oldBrush = ::SelectObject(item.hDC, ::GetStockObject(DC_BRUSH));
	const HGDIOBJ oldPen = ::SelectObject(item.hDC, ::GetStockObject(NULL_PEN));
	const COLORREF oldColor = ::SetDCBrushColor(item.hDC,
		::GetSysColor(disabled ? COLOR_GRAYTEXT : selected ? COLOR_HIGHLIGHTTEXT : COLOR_MENUTEXT));
	::Polygon(item.hDC, arrow, _countof(arrow));
	::SetDCBrushColor(item.hDC, oldColor);
	::SelectObject(item.hDC, oldPen);
	::SelectObject(item.hDC, oldBrush);
}

void CMainCommandBar::DrawItem(LPDRAWITEMSTRUCT item)
{
	const int size = MenuIconSize();
	if(size == m_szBitmap.cx && size == m_szBitmap.cy)
	{
		Base::DrawItem(item);
		DrawSubmenuArrow(*item);
		return;
	}
	auto* data = reinterpret_cast<_MenuItemData*>(item->itemData);
	const int originalIndex = data->iButton;
	const HIMAGELIST originalImages = m_hImageList;
	const IconMetrics metrics(*this, size);
	if(originalIndex >= 0 && originalIndex < m_arrCommand.GetSize())
	{
		const int scaled = ScaledImage(originalIndex, size);
		if(scaled >= 0)
		{
			m_hImageList = m_scaledImages;
			data->iButton = scaled;
		}
	}
	Base::DrawItem(item);
	data->iButton = originalIndex;
	m_hImageList = originalImages;
	DrawSubmenuArrow(*item);
}

static_assert(ID_VIEW_SCRIPT_TOOLBAR_DYNAMIC_LAST < ID_EDIT_FIND,
	"Dynamic script-toolbar menu commands must not overlap standard edit commands.");

struct RuntimeMenuCommandBinding
{
	UINT commandId;
	LPCWSTR key;
};

static const RuntimeMenuCommandBinding kMainFrameMenuCommandBindings[] = {
	{ ID_FILE_NEW, L"fbe.menu.idr_mainframe.file.new" },
	{ ID_FILE_OPEN, L"fbe.menu.idr_mainframe.file.open" },
	{ ID_FILE_CLOSE, L"fbe.menu.idr_mainframe.file.close" },
	{ ID_FILE_SAVE, L"fbe.menu.idr_mainframe.file.save" },
	{ ID_FILE_SAVE_AS, L"fbe.menu.idr_mainframe.file.save_as" },
	{ ID_FILE_VALIDATE, L"fbe.menu.idr_mainframe.file.validate" },
	{ ID_FILE_QUALITY_CHECK, L"fbe.menu.idr_mainframe.file.quality_check" },
	{ ID_FILE_MERGE_FB2, L"fbe.menu.idr_mainframe.file.merge_fb2" },
	{ ID_FILE_SPLIT_FB2, L"fbe.menu.idr_mainframe.file.split_fb2" },
	{ ID_FILE_BATCH_IMPORT, L"fbe.batch_conversion.import_menu" },
	{ ID_FILE_BATCH_EXPORT, L"fbe.batch_conversion.export_menu" },
	{ ID_FILE_RESTART, L"fbe.menu.idr_mainframe.file.restart" },
	{ ID_APP_EXIT, L"fbe.menu.idr_mainframe.file.exit" },
	{ ID_EDIT_UNDO, L"fbe.menu.idr_mainframe.edit.undo" },
	{ ID_EDIT_REDO, L"fbe.menu.idr_mainframe.edit.redo" },
	{ ID_EDIT_CUT, L"fbe.menu.idr_mainframe.edit.cut" },
	{ ID_EDIT_COPY, L"fbe.menu.idr_mainframe.edit.copy" },
	{ ID_EDIT_PASTE, L"fbe.menu.idr_mainframe.edit.paste" },
	{ ID_EDIT_PASTE_TEXT, L"fbe.menu.idr_mainframe.edit.paste_text" },
	{ ID_EDIT_FIND, L"fbe.menu.idr_mainframe.edit.find" },
	{ ID_EDIT_FINDNEXT, L"fbe.menu.idr_mainframe.edit.find_next" },
	{ ID_EDIT_REPLACE, L"fbe.menu.idr_mainframe.edit.replace" },
	{ ID_GOTO_FOOTNOTE, L"fbe.menu.idr_mainframe.edit.goto_footnote" },
	{ ID_GOTO_MATCHTAG, L"fbe.menu.idr_mainframe.edit.goto_matching_tag" },
	{ ID_GOTO_WRONGTAG, L"fbe.menu.idr_mainframe.edit.goto_wrong_tag" },
	{ ID_EDIT_CLONE, L"fbe.menu.idr_mainframe.edit.clone" },
	{ ID_EDIT_SPLIT, L"fbe.menu.idr_mainframe.edit.split" },
	{ ID_EDIT_MERGE, L"fbe.menu.idr_mainframe.edit.merge" },
	{ ID_EDIT_REMOVE_OUTER_SECTION, L"fbe.menu.idr_mainframe.edit.remove_outer_section" },
	{ 60161, L"fbe.menu.idr_mainframe.view.toolbar" },
	{ 60162, L"fbe.menu.idr_mainframe.view.scripts_bar" },
	{ ID_VIEW_SCRIPT_TOOLBARS_MANAGE, L"fbe.menu.idr_mainframe.view.script_toolbar_manager" },
	{ 60163, L"fbe.menu.idr_mainframe.view.links_bar" },
	{ 60164, L"fbe.menu.idr_mainframe.view.tables_bar" },
	{ ID_VIEW_STATUS_BAR, L"fbe.menu.idr_mainframe.view.status_bar" },
	{ ID_VIEW_TREE, L"fbe.menu.idr_mainframe.view.tree" },
	{ ID_VIEW_FIND_RESULTS, L"fbe.menu.idr_mainframe.view.find_results" },
	{ ID_VIEW_DESC, L"fbe.menu.idr_mainframe.view.description" },
	{ ID_VIEW_BODY, L"fbe.menu.idr_mainframe.view.body" },
	{ ID_VIEW_SOURCE, L"fbe.menu.idr_mainframe.view.source" },
	{ ID_VIEW_SHOW_TEXT_CARET, L"fbe.menu.idr_mainframe.view.show_text_caret" },
	{ ID_VIEW_FASTMODE, L"fbe.menu.idr_mainframe.view.fast_mode" },
	{ ID_EDIT_ADD_BODY, L"fbe.menu.idr_mainframe.insert.body" },
	{ ID_EDIT_ADD_TITLE, L"fbe.menu.idr_mainframe.insert.title" },
	{ ID_EDIT_ADD_EPIGRAPH, L"fbe.menu.idr_mainframe.insert.epigraph" },
	{ ID_EDIT_ADD_ANN, L"fbe.menu.idr_mainframe.insert.annotation" },
	{ ID_EDIT_ADD_TA, L"fbe.menu.idr_mainframe.insert.text_author" },
	{ ID_EDIT_INS_IMAGE, L"fbe.menu.idr_mainframe.insert.image" },
	{ ID_EDIT_INS_INLINEIMAGE, L"fbe.menu.idr_mainframe.insert.inline_image" },
	{ ID_EDIT_INS_POEM, L"fbe.menu.idr_mainframe.insert.poem" },
	{ ID_EDIT_INS_CITE, L"fbe.menu.idr_mainframe.insert.cite" },
	{ ID_INSERT_TABLE, L"fbe.menu.idr_mainframe.insert.table" },
	{ ID_TABLE_INSERT_ROW_ABOVE, L"fbe.menu.idr_mainframe.table.insert_row_above" },
	{ ID_TABLE_INSERT_ROW_BELOW, L"fbe.menu.idr_mainframe.table.insert_row_below" },
	{ ID_TABLE_DELETE_TABLE, L"fbe.menu.idr_mainframe.table.delete_table" },
	{ ID_TABLE_DELETE_ROW, L"fbe.menu.idr_mainframe.table.delete_row" },
	{ ID_TABLE_INSERT_COLUMN_LEFT, L"fbe.menu.idr_mainframe.table.insert_column_left" },
	{ ID_TABLE_INSERT_COLUMN_RIGHT, L"fbe.menu.idr_mainframe.table.insert_column_right" },
	{ ID_TABLE_DELETE_COLUMN, L"fbe.menu.idr_mainframe.table.delete_column" },
	{ ID_TABLE_MAKE_HEADER_CELLS, L"fbe.menu.idr_mainframe.table.make_header_cells" },
	{ ID_TABLE_MAKE_NORMAL_CELLS, L"fbe.menu.idr_mainframe.table.make_normal_cells" },
	{ ID_EDIT_ADD_IMAGE, L"fbe.menu.idr_mainframe.insert.section_image" },
	{ ID_EDIT_ADDBINARY, L"fbe.menu.idr_mainframe.insert.binary" },
	{ ID_STYLE_NORMAL, L"fbe.menu.idr_mainframe.style.normal" },
	{ ID_STYLE_TEXTAUTHOR, L"fbe.menu.idr_mainframe.style.text_author" },
	{ ID_STYLE_SUBTITLE, L"fbe.menu.idr_mainframe.style.subtitle" },
	{ ID_STYLE_LINK, L"fbe.menu.idr_mainframe.style.link" },
	{ ID_STYLE_NOTE, L"fbe.menu.idr_mainframe.style.note" },
	{ ID_STYLE_NOLINK, L"fbe.menu.idr_mainframe.style.remove_link" },
	{ ID_TOOLS_WORDS, L"fbe.menu.idr_mainframe.tools.words" },
	{ ID_VIEW_OPTIONS, L"fbe.menu.idr_mainframe.tools.options" },
	{ ID_TOOLS_REFRESH_SCRIPTS, L"fbe.menu.idr_mainframe.tools.refresh_scripts" },
	{ ID_TOOLS_SPELLCHECK, L"fbe.menu.idr_mainframe.tools.spellcheck" },
	{ ID_TOOLS_DIAGNOSTIC_TRACE, L"fbe.menu.idr_mainframe.tools.diagnostic_trace" },
	{ ID_TOOLS_OPEN_DIAGNOSTIC_LOG, L"fbe.menu.idr_mainframe.tools.open_diagnostic_log" },
	{ ID_TOOLS_OPEN_DIAGNOSTIC_FOLDER, L"fbe.menu.idr_mainframe.tools.open_diagnostic_folder" },
	{ ID_TOOLS_COPY_DIAGNOSTIC_LOG_PATH, L"fbe.menu.idr_mainframe.tools.copy_diagnostic_log_path" },
	{ ID_TOOLS_CLEAR_DIAGNOSTIC_LOGS, L"fbe.menu.idr_mainframe.tools.clear_diagnostic_logs" },
	{ ID_TOOLS_CREATE_DIAGNOSTIC_PACKAGE, L"fbe.menu.idr_mainframe.tools.create_diagnostic_package" },
	{ ID_HELP_SCRIPTING_API, L"fbe.menu.idr_mainframe.help.scripting_api" },
	{ ID_PROFILE_EXPORT, L"fbe.menu.idr_mainframe.profile.export" },
	{ ID_PROFILE_IMPORT, L"fbe.menu.idr_mainframe.profile.import" },
	{ ID_PROFILE_OPEN_FOLDER, L"fbe.menu.idr_mainframe.profile.open_folder" },
	{ ID_APP_ABOUT, L"fbe.menu.idr_mainframe.help.about" },
};

#include "diagnostics/DiagnosticDialog.h"
static bool g_hasPreviousDiagnosticCrash = false;
static const UINT_PTR DIAGNOSTIC_DISCOVERY_TIMER_ID=0xFBE1;

static CString GetDiagnosticTraceText(LPCWSTR key, LPCWSTR fallback)
{
	return FbeLoadRuntimeStringByKey(key, fallback);
}

static LPCWSTR FindRuntimeMainFrameMenuCommandKey(UINT commandId)
{
	for(size_t i = 0; i < _countof(kMainFrameMenuCommandBindings); ++i)
	{
		if(kMainFrameMenuCommandBindings[i].commandId == commandId)
			return kMainFrameMenuCommandBindings[i].key;
	}
	return NULL;
}

static bool IsScriptToolbarCommandId(UINT commandId)
{
	return commandId >= ID_SCRIPT_BASE && commandId <= ID_SCRIPT_BASE + FbeScripts::ScriptCommandCount;
}

CString CMainFrame::GetRuntimeToolbarToolTipText(UINT commandId) const
{
	if (IsScriptToolbarCommandId(commandId))
	{
		const int scriptCommandId = static_cast<int>(commandId - ID_SCRIPT_BASE);
		for (int index = 0; index < m_scripts.Menu().Count(); ++index)
		{
			const ScriptDescriptor& script = m_scripts.Menu().Item(index);
			if (!script.isFolder && script.commandId == scriptCommandId)
				return FbeSettings::Hotkeys::CommandTooltip(_Settings.m_hotkey_groups, commandId, script.name);
		}
		return CString();
	}
	if(commandId == ID_LAST_SCRIPT)
		return FbeSettings::Hotkeys::CommandTooltip(_Settings.m_hotkey_groups, commandId, FbeLoadCString(IDS_HOTKEY_SCRIPTS_LAST_SCRIPT));
	for (size_t index = 0; index < kTableToolbarCommandCount; ++index)
	{
		const TableToolbarCommand& command = kTableToolbarCommands[index];
		if (command.commandId == commandId)
			return FbeLoadRuntimeStringByKey(command.localizationKey, command.fallbackText);
	}
	LPCWSTR toolbarKey = NULL;
	switch(commandId)
	{
	case ID_EDIT_CLONE: return FbeLoadRuntimeStringByKey(L"fbe.structure.clone.tooltip", L"Create a new empty element of the same type after the current element.");
	case ID_EDIT_BOLD: toolbarKey = L"fbe.hotkey.edit.bold"; break;
	case ID_EDIT_ITALIC: toolbarKey = L"fbe.hotkey.edit.italic"; break;
	case ID_EDIT_SUP: toolbarKey = L"fbe.hotkey.edit.superscript"; break;
	case ID_EDIT_SUB: toolbarKey = L"fbe.hotkey.edit.subscript"; break;
	case ID_EDIT_STRIK: toolbarKey = L"fbe.toolbar.strikethrough"; break;
	case ID_EDIT_CODE: toolbarKey = L"fbe.toolbar.code"; break;
	}

	wchar_t resourceText[MAX_LOAD_STRING + 1] = {};
	if (!FbeLoadString(_Module.GetResourceInstance(), commandId, resourceText, MAX_LOAD_STRING))
		return CString();

	const wchar_t* fallback = wcschr(resourceText, L'\n');
	fallback = (fallback != NULL) ? fallback + 1 : resourceText;
	const LPCWSTR key = toolbarKey != NULL ? toolbarKey : FindRuntimeMainFrameMenuCommandKey(commandId);
	const CString localized = key != NULL ? FbeLoadRuntimeStringByKey(key, fallback) : CString(fallback);
	if(commandId == ID_FILE_MERGE_FB2 || commandId == ID_FILE_SPLIT_FB2)
		return FbeSettings::Hotkeys::CommandTooltip(_Settings.m_hotkey_groups, commandId, StripMenuMnemonics(localized));
	return StripMenuMnemonics(localized);
}

static LPCWSTR GetCommandTraceSource(LPARAM lParam)
{
	if(lParam == 0)
		return L"menu/hotkey/internal";

	wchar_t className[64] = {};
	if(::GetClassName((HWND)lParam, className, _countof(className)) > 0 &&
		_wcsicmp(className, TOOLBARCLASSNAME) == 0)
		return L"toolbar";

	return L"control";
}

static void TraceMainFrameCommand(WPARAM wParam, LPARAM lParam)
{
	const UINT commandId = LOWORD(wParam);
	const WORD notificationCode = HIWORD(wParam);
	if(notificationCode != 0 && notificationCode != 1)
		return;

	const LPCWSTR key = FindRuntimeMainFrameMenuCommandKey(commandId);
	if(key == NULL)
		return;
	CString trace;
	trace.Format(L"ui-command-id=%s; command-id=%u; source=%s", key,
		commandId, GetCommandTraceSource(lParam));
	StartupTrace::Event(L"command", L"C100", trace);
}

static bool IsAcceleratorModifierPressed(int virtualKey)
{
	return (::GetKeyState(virtualKey) & 0x8000) != 0;
}

static bool MatchesHotkeyMessage(const ACCEL& accelerator, const MSG* message)
{
	if((accelerator.fVirt & FVIRTKEY) == 0 || accelerator.key != message->wParam)
		return false;

	const bool controlPressed = IsAcceleratorModifierPressed(VK_CONTROL);
	const bool shiftPressed = IsAcceleratorModifierPressed(VK_SHIFT);
	const bool altPressed = IsAcceleratorModifierPressed(VK_MENU);
	return ((accelerator.fVirt & FCONTROL) != 0) == controlPressed &&
		((accelerator.fVirt & FSHIFT) != 0) == shiftPressed &&
		((accelerator.fVirt & FALT) != 0) == altPressed;
}

static CString GetHotkeyText(const ACCEL& accelerator)
{
	CString text;
	if((accelerator.fVirt & FCONTROL) != 0)
		text += L"Ctrl+";
	if((accelerator.fVirt & FALT) != 0)
		text += L"Alt+";
	if((accelerator.fVirt & FSHIFT) != 0)
		text += L"Shift+";

	wchar_t keyName[64] = {};
	const UINT scanCode = ::MapVirtualKey(accelerator.key, MAPVK_VK_TO_VSC);
	if(scanCode != 0 && ::GetKeyNameText(static_cast<LONG>(scanCode << 16), keyName, _countof(keyName)) > 0)
		text += keyName;
	else
	{
		CString fallback;
		fallback.Format(L"VK_%u", accelerator.key);
		text += fallback;
	}
	return text;
}

static void TraceMainFrameHotkey(const MSG* message)
{
	if(message->message != WM_KEYDOWN && message->message != WM_SYSKEYDOWN)
		return;
	if((message->lParam & 0x40000000) != 0)
		return;

	for(size_t groupIndex = 0; groupIndex < _Settings.m_hotkey_groups.size(); ++groupIndex)
	{
		const CHotkeysGroup& group = _Settings.m_hotkey_groups[groupIndex];
		for(size_t hotkeyIndex = 0; hotkeyIndex < group.m_hotkeys.size(); ++hotkeyIndex)
		{
			const CHotkey& hotkey = group.m_hotkeys[hotkeyIndex];
			if(!MatchesHotkeyMessage(hotkey.m_accel, message))
				continue;
			CString trace;
			trace.Format(L"command-id=%u; virtual-key=%u", hotkey.m_accel.cmd, hotkey.m_accel.key);
			StartupTrace::Event(L"command", L"C110", trace);
			return;
		}
	}
}

// Обновляет уже существующие пункты встроенных плагинов. При смене языка не
// нужно заново создавать плагины, скрипты, значки меню и кнопки toolbar: такой
// путь накапливал GDI-ресурсы и добавлял повторные элементы интерфейса.
static void RefreshBundledPluginMenuTexts(const PluginManager& manager, HMENU menu, const TCHAR* type, UINT commandBase)
{
	if(menu == NULL)
		return;
	int commandOffset = 0;
	const int commandCapacity = static_cast<int>((commandBase == ID_IMPORT_BASE ? ID_PLUGIN_IMPORT_LAST : ID_PLUGIN_EXPORT_LAST) - commandBase + 1);
	const std::vector<PluginDescriptor>& plugins = manager.GetPlugins();
	for(size_t index = 0; index < plugins.size() && commandOffset < commandCapacity; ++index)
	{
		const PluginDescriptor& plugin = plugins[index];
		if(plugin.type != type) continue;
		const CString text = FbeLoadRuntimeStringByKey(plugin.menuKey, plugin.menu);
		MENUITEMINFO itemInfo = {};
		itemInfo.cbSize = sizeof(itemInfo);
		itemInfo.fMask = MIIM_STRING;
		itemInfo.dwTypeData = const_cast<LPTSTR>(static_cast<LPCTSTR>(text));
		itemInfo.cch = text.GetLength();
		::SetMenuItemInfo(menu, commandBase + commandOffset, FALSE, &itemInfo);
		++commandOffset;
	}
}

static void SetRuntimeMenuItemTextByPosition(HMENU menu, UINT position, LPCWSTR key)
{
	if(menu == NULL || key == NULL)
		return;

	HMENU subMenu = ::GetSubMenu(menu, position);
	if(subMenu == NULL)
		return;

	CString text = FbeLoadRuntimeStringByKey(key);
	if(text.IsEmpty())
		return;

	::ModifyMenu(menu, position, MF_BYPOSITION | MF_POPUP | MF_STRING, reinterpret_cast<UINT_PTR>(subMenu), text);
}

static void SetRuntimePlainMenuItemTextByPosition(HMENU menu, UINT position, LPCWSTR key)
{
	if(menu == NULL || key == NULL)
		return;

	MENUITEMINFO itemInfo = {};
	itemInfo.cbSize = sizeof(itemInfo);
	itemInfo.fMask = MIIM_ID | MIIM_STATE | MIIM_FTYPE;
	if(!::GetMenuItemInfo(menu, position, TRUE, &itemInfo))
		return;
	if(itemInfo.hSubMenu != NULL || (itemInfo.fType & MFT_SEPARATOR))
		return;

	CString text = FbeLoadRuntimeStringByKey(key);
	if(text.IsEmpty())
		return;

	::ModifyMenu(menu, position, MF_BYPOSITION | MF_STRING | (itemInfo.fState & (MFS_DISABLED | MFS_GRAYED)), itemInfo.wID, text);
}

// MRU command IDs are reused by real documents.  Its empty-state is therefore
// owned by CRecentDocumentList, never by the general command-id localizer.
static void RefreshMruEmptyStateText(CRecentDocumentList& mru)
{
	const CString text = FbeLoadRuntimeStringByKey(
		L"fbe.menu.idr_mainframe.recent.empty", L"No Recent Files");
	ATL::Checked::tcsncpy_s(mru.m_szNoEntries, _countof(mru.m_szNoEntries), text, _TRUNCATE);
}

static void ApplyRuntimeMenuCommandTexts(HMENU menu)
{
	if(menu == NULL)
		return;

	const int count = ::GetMenuItemCount(menu);
	for(int i = 0; i < count; ++i)
	{
		HMENU subMenu = ::GetSubMenu(menu, i);
		if(subMenu != NULL)
			ApplyRuntimeMenuCommandTexts(subMenu);

		const UINT commandId = ::GetMenuItemID(menu, i);
		if(commandId == static_cast<UINT>(-1) || commandId == 0 || commandId == IDCANCEL)
			continue;
		// These are dynamic command slots.  A non-empty MRU item must retain its
		// document caption and ID_FILE_MRU_FIRST must remain executable.
		if(commandId >= ID_FILE_MRU_FIRST && commandId <= ID_FILE_MRU_LAST)
			continue;

		LPCWSTR key = FindRuntimeMainFrameMenuCommandKey(commandId);
		if(key == NULL)
			continue;

		CString text = FbeLoadRuntimeStringByKey(key);
		if(!text.IsEmpty()) {
			// Change only the caption: ModifyMenu also replaces type, state and
			// bitmap metadata maintained by the native/WTL popup renderers.
			MENUITEMINFO info = {};
			info.cbSize = sizeof(info); info.fMask = MIIM_STRING;
			info.dwTypeData = text.GetBuffer();
			::SetMenuItemInfo(menu, i, TRUE, &info);
		}
	}
}

static int FindMenuPositionByCommand(HMENU menu, UINT commandId)
{
	if(menu == NULL)
		return -1;
	const int count = ::GetMenuItemCount(menu);
	for(int position = 0; position < count; ++position)
		if(::GetMenuItemID(menu, position) == commandId)
			return position;
	return -1;
}

static int FindTopLevelMenuPositionByCommand(HMENU menu, UINT commandId)
{
	if(menu == NULL)
		return -1;
	const int count = ::GetMenuItemCount(menu);
	for(int position = 0; position < count; ++position)
		if(FindMenuPositionByCommand(::GetSubMenu(menu, position), commandId) >= 0)
			return position;
	return -1;
}

static bool MenuContainsScriptCommand(HMENU menu)
{
	if(menu == NULL)
		return false;
	const int count = ::GetMenuItemCount(menu);
	for(int position = 0; position < count; ++position)
	{
		const UINT commandId = ::GetMenuItemID(menu, position);
		if(commandId >= ID_SCRIPT_BASE && commandId < ID_SCRIPT_BASE + SCRIPT_COMMAND_COUNT)
			return true;
		if(MenuContainsScriptCommand(::GetSubMenu(menu, position)))
			return true;
	}
	return false;
}

static int FindTopLevelScriptsMenuPosition(HMENU menu)
{
	if(menu == NULL)
		return -1;
	const int count = ::GetMenuItemCount(menu);
	for(int position = 0; position < count; ++position)
	{
		HMENU subMenu = ::GetSubMenu(menu, position);
		if(subMenu == NULL)
			continue;
		if(::GetMenuItemID(subMenu, 0) == IDCANCEL)
			return position;
		if(MenuContainsScriptCommand(subMenu))
			return position;
	}
	return -1;
}

struct FilePluginMenus {
	int importPosition = -1;
	int exportPosition = -1;
	int recentPosition = -1;
};

static FilePluginMenus FindFilePluginMenus(HMENU fileMenu)
{
	FilePluginMenus result;
	if(fileMenu == NULL) return result;
	const int qualityPosition = FindMenuPositionByCommand(fileMenu, ID_FILE_QUALITY_CHECK);
	result.recentPosition = FindTopLevelMenuPositionByCommand(fileMenu, ID_FILE_MRU_FIRST);
	if(qualityPosition < 0 || result.recentPosition <= qualityPosition) return result;
	// The resource placeholders identify each popup independently of its position
	// and translated caption. After initialization, plug-ins replace them.
	static HMENU knownFileMenu = NULL, knownImportMenu = NULL, knownExportMenu = NULL;
	const int count = ::GetMenuItemCount(fileMenu);
	for(int position = qualityPosition + 1; position < result.recentPosition && position < count; ++position)
	{
		const HMENU submenu = ::GetSubMenu(fileMenu, position);
		if(submenu == NULL) continue;
		if(FindMenuPositionByCommand(submenu, ID_FILE_IMPORT_PLACEHOLDER) >= 0 ||
			(fileMenu == knownFileMenu && submenu == knownImportMenu)) result.importPosition = position;
		if(FindMenuPositionByCommand(submenu, ID_FILE_EXPORT_PLACEHOLDER) >= 0 ||
			(fileMenu == knownFileMenu && submenu == knownExportMenu)) result.exportPosition = position;
	}
	if(result.importPosition >= 0 && result.exportPosition >= 0)
	{
		knownFileMenu = fileMenu;
		knownImportMenu = ::GetSubMenu(fileMenu, result.importPosition);
		knownExportMenu = ::GetSubMenu(fileMenu, result.exportPosition);
	}
	return result;
}

static void ApplyRuntimeMainFrameMenuLocalization(HMENU menu)
{
	if(menu == NULL)
		return;

	SetRuntimeMenuItemTextByPosition(menu, 0, L"fbe.menu.idr_mainframe.popup.file");
	SetRuntimeMenuItemTextByPosition(menu, 1, L"fbe.menu.idr_mainframe.popup.edit");
	SetRuntimeMenuItemTextByPosition(menu, 2, L"fbe.menu.idr_mainframe.popup.view");
	SetRuntimeMenuItemTextByPosition(menu, 3, L"fbe.menu.idr_mainframe.popup.insert");
	SetRuntimeMenuItemTextByPosition(menu, 4, L"fbe.menu.idr_mainframe.popup.style");
	SetRuntimeMenuItemTextByPosition(menu, 5, L"fbe.menu.idr_mainframe.popup.tools");

	const int scriptsPosition = FindTopLevelScriptsMenuPosition(menu);
	if(scriptsPosition >= 0)
		SetRuntimeMenuItemTextByPosition(menu, scriptsPosition, L"fbe.menu.idr_mainframe.popup.scripts");
	const int helpPosition = FindTopLevelMenuPositionByCommand(menu, ID_APP_ABOUT);
	if(helpPosition >= 0)
	{
		SetRuntimeMenuItemTextByPosition(menu, helpPosition, L"fbe.menu.idr_mainframe.popup.help");
		HMENU helpMenu = ::GetSubMenu(menu, helpPosition);
		const int diagnosticsPosition = FindTopLevelMenuPositionByCommand(helpMenu, ID_TOOLS_OPEN_DIAGNOSTIC_LOG);
		if(diagnosticsPosition >= 0)
			SetRuntimeMenuItemTextByPosition(helpMenu, diagnosticsPosition, L"fbe.menu.idr_mainframe.popup.diagnostics");
	}

	const int profilePosition = FindTopLevelMenuPositionByCommand(menu, ID_PROFILE_EXPORT);
	if(profilePosition >= 0)
		SetRuntimeMenuItemTextByPosition(menu, profilePosition, L"fbe.menu.idr_mainframe.popup.profile");

	HMENU fileMenu = ::GetSubMenu(menu, 0);
	if(fileMenu != NULL)
	{
		const FilePluginMenus menus = FindFilePluginMenus(fileMenu);
		if(menus.importPosition >= 0) SetRuntimeMenuItemTextByPosition(fileMenu, menus.importPosition, L"fbe.menu.idr_mainframe.popup.import");
		if(menus.exportPosition >= 0) SetRuntimeMenuItemTextByPosition(fileMenu, menus.exportPosition, L"fbe.menu.idr_mainframe.popup.export");
		if(menus.recentPosition >= 0) SetRuntimeMenuItemTextByPosition(fileMenu, menus.recentPosition, L"fbe.menu.idr_mainframe.popup.recent_documents");

		HMENU importMenu = menus.importPosition >= 0 ? ::GetSubMenu(fileMenu, menus.importPosition) : NULL;
		HMENU exportMenu = menus.exportPosition >= 0 ? ::GetSubMenu(fileMenu, menus.exportPosition) : NULL;
		if(importMenu != NULL && ::GetMenuItemID(importMenu, 0) == ID_FILE_IMPORT_PLACEHOLDER)
			SetRuntimePlainMenuItemTextByPosition(importMenu, 0, L"fbe.menu.idr_mainframe.plugins.none.import");
		if(exportMenu != NULL && ::GetMenuItemID(exportMenu, 0) == ID_FILE_EXPORT_PLACEHOLDER)
			SetRuntimePlainMenuItemTextByPosition(exportMenu, 0, L"fbe.menu.idr_mainframe.plugins.none.export");
	}

	HMENU insertMenu = ::GetSubMenu(menu, 3);
	const int tableStructurePosition = FindTopLevelMenuPositionByCommand(insertMenu, ID_TABLE_INSERT_ROW_ABOVE);
	if(tableStructurePosition >= 0)
		SetRuntimeMenuItemTextByPosition(insertMenu, tableStructurePosition, L"fbe.menu.idr_mainframe.table.structure");

	HMENU scriptsMenu = scriptsPosition >= 0 ? ::GetSubMenu(menu, scriptsPosition) : NULL;
	if(scriptsMenu != NULL && ::GetMenuItemID(scriptsMenu, 0) == IDCANCEL)
		SetRuntimePlainMenuItemTextByPosition(scriptsMenu, 0, L"fbe.menu.idr_mainframe.scripts.empty");

	ApplyRuntimeMenuCommandTexts(menu);
}

// Снимок параметров, которые действительно требуют перенастройки редактора.
// Смена только языка не должна повторно инициализировать MSHTML, Scintilla и
// проверку орфографии: это заметно задерживает интерфейс и не влияет на их работу.
struct EditorConfigurationSnapshot
{
	CString font;
	CString sourceFont;
	CString customDictionary;
	CString nbsp;
	bool showSoftHyphens;
	DWORD fontSize;
	DWORD sourceFontSize;
	DWORD foreground;
	DWORD background;
	CString editorBackgroundKind;
	CString editorBackgroundId;
	CString editorBackgroundCustomPath;
	CString editorBackgroundLayout;
	CaretPreferences caret;
	DWORD sourceColorPalette;
	CString sourceThemeId;
	DWORD sourceColors[XML_SRC_STYLE_TOKEN_COUNT];
	DWORD customDictionaryCodepage;
	bool sourceWrap;
	bool sourceSyntaxHighlight;
	bool sourceTagHighlight;
	DWORD sourceTagHighlightMode;
	bool sourceTagHighlightAttributes;
	bool sourceTagHighlightErrors;
	bool checkRussianYoUsage;
	bool sourceShowEol;
	bool sourceShowWhitespace;
	bool sourceShowSpecialChars;
	DWORD sourceSpecialCharsStyle;
	CString descriptionLayout;
	bool treeInDescription;
	bool sourceShowLineNumbers;
	bool fastMode;
	bool useSpellChecker;
	bool highlightMisspells;

	bool operator==(const EditorConfigurationSnapshot& other) const
	{
		return font == other.font && sourceFont == other.sourceFont &&
			customDictionary == other.customDictionary && nbsp == other.nbsp &&
			showSoftHyphens == other.showSoftHyphens &&
			fontSize == other.fontSize && sourceFontSize == other.sourceFontSize && foreground == other.foreground &&
			background == other.background && editorBackgroundKind == other.editorBackgroundKind &&
			editorBackgroundId == other.editorBackgroundId && editorBackgroundCustomPath == other.editorBackgroundCustomPath &&
			editorBackgroundLayout == other.editorBackgroundLayout && caret == other.caret && sourceColorPalette == other.sourceColorPalette &&
			sourceThemeId == other.sourceThemeId &&
			memcmp(sourceColors, other.sourceColors, sizeof(sourceColors)) == 0 &&
			customDictionaryCodepage == other.customDictionaryCodepage &&
			sourceWrap == other.sourceWrap && sourceSyntaxHighlight == other.sourceSyntaxHighlight &&
			sourceTagHighlight == other.sourceTagHighlight &&
			sourceTagHighlightMode == other.sourceTagHighlightMode &&
			sourceTagHighlightAttributes == other.sourceTagHighlightAttributes &&
			sourceTagHighlightErrors == other.sourceTagHighlightErrors &&
			checkRussianYoUsage == other.checkRussianYoUsage && sourceShowEol == other.sourceShowEol &&
			sourceShowWhitespace == other.sourceShowWhitespace && sourceShowSpecialChars == other.sourceShowSpecialChars &&
			sourceSpecialCharsStyle == other.sourceSpecialCharsStyle &&
			descriptionLayout == other.descriptionLayout && treeInDescription == other.treeInDescription &&
			sourceShowLineNumbers == other.sourceShowLineNumbers &&
			fastMode == other.fastMode && useSpellChecker == other.useSpellChecker &&
			highlightMisspells == other.highlightMisspells;
	}
};

static EditorConfigurationSnapshot CaptureEditorConfigurationSnapshot()
{
	EditorConfigurationSnapshot snapshot = {};
	snapshot.font = _Settings.GetFont();
	snapshot.sourceFont = _Settings.GetSrcFont();
	snapshot.customDictionary = _Settings.GetCustomDict();
	snapshot.nbsp = _Settings.GetNBSPChar();
	snapshot.showSoftHyphens = _Settings.ShowSoftHyphens();
	snapshot.fontSize = _Settings.GetFontSize();
	snapshot.sourceFontSize = _Settings.GetSrcFontSize();
	snapshot.foreground = _Settings.GetColorFG();
	snapshot.background = _Settings.GetColorBG();
	snapshot.editorBackgroundKind = _Settings.GetEditorBackgroundKind();
	snapshot.editorBackgroundId = _Settings.GetEditorBackgroundId();
	snapshot.editorBackgroundCustomPath = _Settings.GetEditorBackgroundCustomPath();
	snapshot.editorBackgroundLayout = _Settings.GetEditorBackgroundLayout();
	snapshot.caret = _Settings.GetCaretPreferences();
	snapshot.sourceColorPalette = _Settings.GetXmlSrcColorPalette();
	snapshot.sourceThemeId = _Settings.GetXmlSrcThemeId();
	for(int i = 0; i < XML_SRC_STYLE_TOKEN_COUNT; ++i)
		snapshot.sourceColors[i] = _Settings.GetXmlSrcStyleColor(static_cast<XmlSrcStyleToken>(i));
	snapshot.customDictionaryCodepage = _Settings.GetCustomDictCodepage();
	snapshot.sourceWrap = _Settings.XmlSrcWrap();
	snapshot.sourceSyntaxHighlight = _Settings.XmlSrcSyntaxHL();
	snapshot.sourceTagHighlight = _Settings.XmlSrcTagHL();
	snapshot.sourceTagHighlightMode = _Settings.XmlSrcTagHighlightMode();
	snapshot.sourceTagHighlightAttributes = _Settings.XmlSrcTagHighlightAttributes();
	snapshot.sourceTagHighlightErrors = _Settings.XmlSrcTagHighlightErrors();
	snapshot.checkRussianYoUsage = _Settings.GetCheckRussianYoUsage();
	snapshot.sourceShowEol = _Settings.XmlSrcShowEOL();
	snapshot.sourceShowWhitespace = _Settings.XmlSrcShowSpace();
	snapshot.sourceShowSpecialChars = _Settings.XmlSrcShowSpecialChars();
	snapshot.sourceSpecialCharsStyle = _Settings.XmlSrcSpecialCharsStyle();
	snapshot.descriptionLayout = _Settings.GetDescriptionLayout();
	snapshot.treeInDescription = _Settings.ShowTreeInDescription();
	snapshot.sourceShowLineNumbers = _Settings.XMLSrcShowLineNumbers();
	snapshot.fastMode = _Settings.FastMode();
	snapshot.useSpellChecker = _Settings.GetUseSpellChecker();
	snapshot.highlightMisspells = _Settings.GetHighlightMisspells();
	return snapshot;
}

static const struct Fb2FileCommandImage {
	UINT command;
	UINT resource;
} kFb2FileCommandImages[] = {
	{ ID_FILE_MERGE_FB2, IDI_FB2_MERGE },
	{ ID_FILE_SPLIT_FB2, IDI_FB2_SPLIT }
};

static HANDLE CommandToolbarPalette()
{
	if(ThemeManager::IsHighContrast()) return LongToHandle(3);
	return LongToHandle(ThemeManager::IsDark() ? 2 : 1);
}

static HBITMAP CreateFb2FileCommandBitmap(HICON icon, int size, bool menu, UINT toolbarResource = 0)
{
	const bool quality = toolbarResource == IDI_FB2_QUALITY;
	CIcon tallerIcon;
	const int tallerHeight = size + 2 * ((size + 6) / 12);
	// Merge already fills the width of the slot. Use some of its vertical padding.
	if(toolbarResource == IDI_FB2_MERGE)
		tallerIcon.Attach(static_cast<HICON>(::CopyImage(icon, IMAGE_ICON, size, tallerHeight, 0)));
	HBITMAP bitmap = tallerIcon.IsNull() ? FbeScripts::Detail::CreateMenuBitmap(icon, size)
		: FbeScripts::Detail::CreateMenuBitmap(tallerIcon, size, tallerHeight);
	const bool dark = ThemeManager::IsDark();
	const bool highContrast = ThemeManager::IsHighContrast();
	if(!bitmap || (menu && !dark && !highContrast)) return bitmap;

	::GdiFlush();
	DIBSECTION section = {};
	if(::GetObjectW(bitmap, sizeof(section), &section) != sizeof(section) || !section.dsBm.bmBits) return bitmap;
	DWORD* pixels = static_cast<DWORD*>(section.dsBm.bmBits);
	const COLORREF foreground = ::GetSysColor(menu ? COLOR_MENUTEXT : COLOR_BTNTEXT);
	const COLORREF background = ::GetSysColor(menu ? COLOR_MENU : COLOR_BTNFACE);
	for(int index = 0; index < size * size; ++index) {
		const DWORD pixel = pixels[index], alpha = pixel >> 24;
		if(!alpha) continue;
		DWORD red = (pixel >> 16) & 255, green = (pixel >> 8) & 255, blue = pixel & 255;
		const DWORD lightness = (red * 3 + green * 6 + blue) / 10;
		if(highContrast) {
			// Keep the paper and outline distinct even when the system palette reverses.
			const COLORREF color = lightness * 255 > alpha * 164 ? background : foreground;
			red = GetRValue(color) * alpha / 255;
			green = GetGValue(color) * alpha / 255;
			blue = GetBValue(color) * alpha / 255;
		} else {
			const bool darkStroke = quality ? (std::max)({red, green, blue}) * 255 < alpha * 110
				: blue * 255 < alpha * 138;
			DWORD lift = dark && darkStroke ? (quality ? 100 : 58) * alpha / 255 : 0;
			if(!menu) {
				// Bring the three added commands closer to the slate-blue toolbar artwork.
				// Work on premultiplied channels and leave edge coverage intact.
				const DWORD shadowLimit = 135 * alpha / 255;
				if(lightness < shadowLimit) lift += (shadowLimit - lightness) / 4;
				red = (red + lightness + 1) / 2;
				green = (green * 3 + lightness + 2) / 4;
				blue = (blue * 3 + lightness + 2) / 4;
			}
			red = (std::min)(alpha, red + lift);
			green = (std::min)(alpha, green + lift);
			blue = (std::min)(alpha, blue + lift);
		}
		pixels[index] = (alpha << 24) | (red << 16) | (green << 8) | blue;
	}
	return bitmap;
}

static int AddFb2FileToolbarIcon(HIMAGELIST list, HINSTANCE module, UINT resource, int size)
{
	CIcon icon(static_cast<HICON>(::LoadImageW(module, MAKEINTRESOURCEW(resource),
		IMAGE_ICON, size, size, LR_DEFAULTCOLOR)));
	if(icon.IsNull()) return -1;
	const bool quality = resource == IDI_FB2_QUALITY;
	if(quality && ThemeManager::IsHighContrast()) return ::ImageList_AddIcon(list, icon);
	CBitmap bitmap(CreateFb2FileCommandBitmap(icon, size, false, resource));
	const int index = bitmap.IsNull() ? -1 : ::ImageList_Add(list, bitmap, nullptr);
	return index < 0 && quality ? ::ImageList_AddIcon(list, icon) : index;
}

static void UpdateFb2FileMenuIcons(CMainCommandBar& bar, HINSTANCE module, UINT dpi)
{
	const int size = UiMetrics::ScaleForDpi(16, _Settings.InterfaceIconDpi(dpi));
	const auto registerIcon = [&](const Fb2FileCommandImage& image) {
		CIcon source(static_cast<HICON>(::LoadImageW(module, MAKEINTRESOURCEW(image.resource),
			IMAGE_ICON, size, size, LR_DEFAULTCOLOR)));
		CBitmap bitmap(CreateFb2FileCommandBitmap(source, size, true));
		if(!bitmap.IsNull()) {
			HBITMAP& registered = g_ownedNativeMenuBitmaps[image.command];
			ThemeManager::RegisterNativeMenuBitmap(image.command, bitmap);
			if(registered) ::DeleteObject(registered);
			registered = bitmap.Detach();
		}
		// WTL owns the light/standard menu list. Its dimensions come from
		// IDR_MAINFRAME_SMALL; the native renderer above uses the live DPI.
		int width = 16, height = 16;
		if(bar.m_hImageList) ::ImageList_GetIconSize(bar.m_hImageList, &width, &height);
		CIcon standard(static_cast<HICON>(::LoadImageW(module, MAKEINTRESOURCEW(image.resource),
			IMAGE_ICON, width, height, LR_DEFAULTCOLOR)));
		if(standard.IsNull()) return;
		if(ThemeManager::IsHighContrast() && width == height) {
			CBitmap contrast(CreateFb2FileCommandBitmap(standard, width, true));
			if(!contrast.IsNull()) {
				std::vector<BYTE> mask(static_cast<size_t>((width + 15) / 16) * 2 * height, 0);
				CBitmap monochrome(::CreateBitmap(width, height, 1, 1, mask.data()));
				ICONINFO parts = {}; parts.fIcon = TRUE; parts.hbmMask = monochrome; parts.hbmColor = contrast;
				if(HICON adapted = ::CreateIconIndirect(&parts)) {
					standard.DestroyIcon();
					standard.Attach(adapted);
				}
			}
		}
		if(!bar.ReplaceIcon(standard, image.command)) bar.AddIcon(standard, image.command);
	};
	for(const auto& image : kFb2FileCommandImages) registerIcon(image);
	registerIcon({ ID_FILE_BATCH_IMPORT, IDI_BATCH_CONVERSION });
	registerIcon({ ID_FILE_BATCH_EXPORT, IDI_BATCH_CONVERSION });
}

static bool HasDocumentStyleConfigurationChanged(const EditorConfigurationSnapshot& before,
	const EditorConfigurationSnapshot& after)
{
	return before.font != after.font || before.fontSize != after.fontSize ||
		before.foreground != after.foreground || before.background != after.background ||
		before.editorBackgroundKind != after.editorBackgroundKind || before.editorBackgroundId != after.editorBackgroundId ||
		before.editorBackgroundCustomPath != after.editorBackgroundCustomPath || before.editorBackgroundLayout != after.editorBackgroundLayout ||
		before.fastMode != after.fastMode || before.descriptionLayout != after.descriptionLayout;
}
static bool HasOnlySoftHyphenConfigurationChanged(const EditorConfigurationSnapshot& before,
	const EditorConfigurationSnapshot& after)
{
	if (before.showSoftHyphens == after.showSoftHyphens) return false;
	auto unchanged = after;
	unchanged.showSoftHyphens = before.showSoftHyphens;
	return before == unchanged;
}
static bool HasOnlyEditorBackgroundConfigurationChanged(const EditorConfigurationSnapshot& before,
	const EditorConfigurationSnapshot& after)
{
	const bool backgroundChanged = before.editorBackgroundKind != after.editorBackgroundKind ||
		before.editorBackgroundId != after.editorBackgroundId ||
		before.editorBackgroundCustomPath != after.editorBackgroundCustomPath ||
		before.editorBackgroundLayout != after.editorBackgroundLayout;
	if(!backgroundChanged) return false;
	EditorConfigurationSnapshot withoutBackgroundChanges = after;
	withoutBackgroundChanges.editorBackgroundKind = before.editorBackgroundKind;
	withoutBackgroundChanges.editorBackgroundId = before.editorBackgroundId;
	withoutBackgroundChanges.editorBackgroundCustomPath = before.editorBackgroundCustomPath;
	withoutBackgroundChanges.editorBackgroundLayout = before.editorBackgroundLayout;
	return before == withoutBackgroundChanges;
}
static bool HasOnlySourceEditorConfigurationChanged(const EditorConfigurationSnapshot& before,
	const EditorConfigurationSnapshot& after)
{
	return before.font == after.font && before.foreground == after.foreground &&
		before.background == after.background && before.fontSize == after.fontSize &&
		before.editorBackgroundKind == after.editorBackgroundKind && before.editorBackgroundId == after.editorBackgroundId &&
		before.editorBackgroundCustomPath == after.editorBackgroundCustomPath && before.editorBackgroundLayout == after.editorBackgroundLayout &&
		before.customDictionary == after.customDictionary && before.nbsp == after.nbsp &&
		before.showSoftHyphens == after.showSoftHyphens &&
		before.customDictionaryCodepage == after.customDictionaryCodepage &&
		before.descriptionLayout == after.descriptionLayout && before.treeInDescription == after.treeInDescription &&
		before.fastMode == after.fastMode && before.useSpellChecker == after.useSpellChecker &&
		before.highlightMisspells == after.highlightMisspells &&
		before.checkRussianYoUsage == after.checkRussianYoUsage &&
		!(before == after);
}
static UINT GetWindowDpi(HWND window)
{
	typedef UINT (WINAPI* GetDpiForWindowProc)(HWND);
	HMODULE user32 = ::GetModuleHandle(L"user32.dll");
	GetDpiForWindowProc getDpiForWindow = user32
		? reinterpret_cast<GetDpiForWindowProc>(::GetProcAddress(user32, "GetDpiForWindow")) : NULL;
	if (getDpiForWindow)
		return getDpiForWindow(window);

	HDC dc = ::GetDC(window);
	const UINT dpi = dc ? static_cast<UINT>(::GetDeviceCaps(dc, LOGPIXELSX)) : 96;
	if (dc)
		::ReleaseDC(window, dc);
	return dpi ? dpi : 96;
}

static int EstimateSourceLineCount(const CString& text)
{
	int lines = 1;
	bool previousWasCarriageReturn = false;
	for(int i = 0; i < text.GetLength(); ++i)
	{
		const wchar_t ch = text[i];
		if(ch == L'\r')
		{
			++lines;
			previousWasCarriageReturn = true;
		}
		else if(ch == L'\n')
		{
			if(!previousWasCarriageReturn)
				++lines;
			previousWasCarriageReturn = false;
		}
		else
		{
			previousWasCarriageReturn = false;
		}
	}
	return lines;
}

static bool IsHighContrastEnabled()
{
	HIGHCONTRAST highContrast = {};
	highContrast.cbSize = sizeof(highContrast);
	return ::SystemParametersInfo(SPI_GETHIGHCONTRAST, sizeof(highContrast),
		&highContrast, 0) && (highContrast.dwFlags & HCF_HIGHCONTRASTON) != 0;
}

// MessageBox localization
HHOOK hCBTHook;
HWND activatedWnd = 0;
LRESULT CALLBACK CBTProc(INT nCode, WPARAM wParam, LPARAM lParam)
{
	HWND  hChildWnd;    // msgbox is "child"
	CString s;
	// notification that a window is about to be activated
	// window handle is wParam
	if (nCode == HCBT_ACTIVATE)
	{
		// set window handles
		hChildWnd  = (HWND)wParam;
		if (activatedWnd != (HWND)wParam && !ModernFileDialog::IsShowingOnCurrentThread() &&
			::GetProp(hChildWnd, L"FBE_SKIP_SYSTEM_DIALOG_LOCALIZATION") == NULL)
		{
			activatedWnd = hChildWnd;

			if(GetDlgItem(hChildWnd,IDOK)!=NULL)
			{
				s = FbeLoadCString(IDS_MB_OK);
				SetDlgItemText(hChildWnd,IDOK,s);
			}
			if(GetDlgItem(hChildWnd,IDCANCEL)!=NULL)
			{
				s = FbeLoadCString(IDS_MB_CANCEL);
				SetDlgItemText(hChildWnd,IDCANCEL,s);
			}
			if(GetDlgItem(hChildWnd,IDABORT)!=NULL)
			{
				s = FbeLoadCString(IDS_MB_ABORT);
				SetDlgItemText(hChildWnd,IDABORT,s);
			}
			if(GetDlgItem(hChildWnd,IDRETRY)!=NULL)
			{
				s = FbeLoadCString(IDS_MB_RETRY);
				SetDlgItemText(hChildWnd,IDRETRY,s);
			}
			if(GetDlgItem(hChildWnd,IDIGNORE)!=NULL)
			{
				s = FbeLoadCString(IDS_MB_IGNORE);
				SetDlgItemText(hChildWnd,IDIGNORE,s);
			}
			if(GetDlgItem(hChildWnd,IDYES)!=NULL)
			{
				s = FbeLoadCString(IDS_MB_YES);
				SetDlgItemText(hChildWnd,IDYES,s);
			}
			if(GetDlgItem(hChildWnd,IDNO)!=NULL)
			{
				s = FbeLoadCString(IDS_MB_NO);
				SetDlgItemText(hChildWnd,IDNO,s);
			}
		}
	}
	if (nCode == HCBT_DESTROYWND)
	{
		if (activatedWnd == (HWND)wParam)
			activatedWnd = 0;
	}
	// otherwise, continue with any possible chained hooks
	return CallNextHookEx(hCBTHook, nCode, wParam, lParam);
}
void HookSysDialogs()
{
	hCBTHook = SetWindowsHookEx(WH_CBT, &CBTProc, 0, GetCurrentThreadId());
}

void UnhookSysDialogs()
{
	UnhookWindowsHookEx(hCBTHook);
}
// utility methods
bool  CMainFrame::IsBandVisible(int id) {
  int nBandIndex = m_rebar.IdToIndex(id);
  REBARBANDINFO	rbi;
  rbi.cbSize=sizeof(rbi);
  rbi.fMask=RBBIM_STYLE;
  m_rebar.GetBandInfo(nBandIndex,&rbi);
  return (rbi.fStyle&RBBS_HIDDEN)==0;
}

void CMainFrame::AttachDocument(FB::Doc *doc, bool bodyAlreadyPresented)
{
    if (!m_document_session.HasDocument()) { PresentClosedDocument(); return; }
    if (m_closed_document_ui) {
        SetDocumentCommandAvailability(true);
        m_document_tree.m_tree.SetDocumentAvailable(true);
        if (m_document_tree.IsWindow()) m_document_tree.EnableWindow(TRUE);
        m_closed_document_ui = false;
    }
    FbeScripts::Status::Invalidate(m_hWnd);
	HideCaretMarker();
	if (!doc || !doc->m_body.HasDoc())
	{
		StartupTrace::Warning(L"mainframe", L"M125", L"document attach deferred: HTML document is not ready");
		return;
	}
    if (m_recoveryBinaryIdentity != doc->ClipboardIdentity()) {
        m_recovery_typing_deadline = 0;
        m_recoveryBinarySnapshot.clear();
        m_recoveryBinaryIdentity = doc->ClipboardIdentity();
        m_recoveryBinaryValid = doc->CaptureRecoveryBinaries(m_recoveryBinarySnapshot);
    }
	/*if (IsSourceActive()) {
	UIEnable(ID_VIEW_TREE, 1);
	UISetCheck(ID_VIEW_TREE, m_save_sp_mode);
	m_splitter.SetSinglePaneMode(m_save_sp_mode ? SPLIT_PANE_NONE : SPLIT_PANE_RIGHT);
	}*/
	m_view.AttachWnd(doc->m_body);
	UISetCheck(ID_VIEW_BODY, 1);
	UISetCheck(ID_VIEW_DESC, 0);
	UISetCheck(ID_VIEW_SOURCE, 0);
	if (bodyAlreadyPresented)
		m_splitter.SetSinglePaneMode(_Settings.ViewDocumentTree() ? SPLIT_PANE_NONE : SPLIT_PANE_RIGHT);
	m_view.ActivateWnd(doc->m_body);
	m_editor_view_state.Reset(EditorView::Body, EditorView::Description);
	StartupTrace::SetActiveEditorMode(StartupTrace::EditorMode::Body);
	m_editor_selection_state.Reset();
	m_cb_updated=false;
	InvalidateSelectionContext();
	m_need_title_update=m_sel_changed=true;
	InvalidateUi(UiDirtyAll);
	// added by SeNS
	StartupTrace::Event(L"document", L"SP100", L"spelling setup started");
	if (_Settings.GetUseSpellChecker())
	{
		if (!m_Speller) m_Speller = new CSpeller(U::GetProgDir()+L"Dict\\");
		m_Speller->SetFrame(m_hWnd);

		const CString custDictName = U::GetUserDataFile(_Settings.GetCustomDict(), doc->m_body.m_file_path);

		m_Speller->SetCustomDictionary(custDictName, _Settings.GetCustomDictCodepage());
		m_Speller->AttachDocument(doc->m_body.Document());
		m_Speller->SetEnabled(true);
		m_Speller->SetCheckRussianYoUsage(_Settings.GetCheckRussianYoUsage());
		m_Speller->SetHighlightMisspells(_Settings.GetHighlightMisspells());
	} else if (m_Speller) m_Speller->SetEnabled(false);
	StartupTrace::Event(L"document", L"SP110", L"spelling setup completed");
	if (bodyAlreadyPresented) {
		// apiLoadFB2 has already shown Body. Toggling Description would lay
		// out the entire visual document twice before the user can edit it.
		m_view.FitPane(doc->m_body);
		m_view.SetFocus();
		ApplyEditorViewCommandUi(BODY, BODY);
	} else {
		ShowView(DESC);
		ShowView(BODY);
	}
	m_view.ActivateWnd(doc->m_body);
	// Do not consume the opening policy while replacing the previous
	// presentation or initializing the visual modes of the new book.
	m_document_tree_presented_generation = m_document_session.OpenGeneration();
	if (_Settings.ViewDocumentTree()) {
		RebuildDocumentTree();
		m_document_tree.HighlightItemAtPos(doc->m_body.SelectionContainer());
	}
}

CString CMainFrame::GetOpenFileName() { const DocumentFileDialogs::OpenResult result = DocumentFileDialogs::ShowOpen(m_hWnd); return result.accepted ? result.path : CString(); }

CString	CMainFrame::GetSaveFileName(CString& encoding, HRESULT& error) {
	error = S_OK;
	if (RuntimeTests::IsScenario(L"save-as-cancel-runtime")) return CString();
	// Runtime integration uses an explicitly supplied output only in this
	// narrowly scoped test mode; normal Save As always shows the native dialog.
	if (RuntimeTests::IsScenario(L"archive-rar-save-runtime") || RuntimeTests::IsScenario(L"save-as-failure-runtime") || RuntimeTests::IsScenario(L"diagnostic-operations-runtime") || RuntimeTests::IsScenario(L"script-document-path-runtime") || RuntimeTests::IsScenario(L"fb3-editor-runtime") || RuntimeTests::IsScenario(L"fb2-operations-runtime"))
	{
		const DWORD length = ::GetEnvironmentVariable(L"FBE_NEXT_TEST_SAVE_PATH", NULL, 0);
		if (length)
		{
			std::vector<wchar_t> testPath(static_cast<size_t>(length));
			if (!::GetEnvironmentVariable(L"FBE_NEXT_TEST_SAVE_PATH", testPath.data(), length)) return CString();
			encoding = RuntimeTests::IsScenario(L"save-as-failure-runtime") ? CString(L"windows-1251") : (m_doc->EffectiveSaveEncoding());
			return CString(testPath.data());
		}
	}
	DocumentFileDialogs::SaveRequest request;
	bstr_t filename(static_cast<LPCWSTR>(m_doc->m_filename));
	if (!filename || (filename == bstr_t(L"Untitled.fb2")))
		filename = L"";
	request.initialFileName = static_cast<const wchar_t*>(filename);
	request.currentFileName = m_doc->m_filename;
	request.selectedEncoding = m_doc->EffectiveSaveEncoding();
	wchar_t encodingBuffer[1024] = {};
	FbeLoadString(_Module.GetResourceInstance(), IDS_ENCODINGS, encodingBuffer, _countof(encodingBuffer));
	request.encodingList = encodingBuffer;
	const DocumentFileDialogs::SaveResult result = DocumentFileDialogs::ShowSave(m_hWnd, request);
	error = result.error;
	if (!result.accepted) return CString();
	encoding = result.encoding;
	return result.path;
}

bool	CMainFrame::DocChanged() {
	return m_document_session.HasDocument() && m_doc &&
		(IsSourceActive() ? m_source_view_session.IsModified() : m_doc->DocChanged());
}

bool	CMainFrame::DiscardChanges(HRESULT* reason, bool* fileCommitted) {
  if (reason) *reason = S_OK;
  if (!m_document_session.HasDocument()) return true;
  if (!m_doc) {
    if (reason) *reason = E_UNEXPECTED;
    return false;
  }
  U::SaveFileSelectedPos(m_doc->m_filename, m_doc->GetSelectedPos());

  if (DocChanged())
  {
    switch (U::MessageBox(MB_YESNOCANCEL|MB_ICONEXCLAMATION, IDR_MAINFRAME, IDS_SAVE_DLG_MSG, static_cast<LPCWSTR>(m_doc->m_filename)))
    {
    case IDYES:
		{
			const auto saved = SaveFile(false);
			if (fileCommitted) *fileCommitted = saved == OK;
			const bool ret = saved == OK && !DocChanged();
			if (reason && !ret) {
				const HRESULT error = saved == FAIL ? m_doc->GetLastSaveError() : S_OK;
				*reason = saved == CANCELLED ? HRESULT_FROM_WIN32(ERROR_CANCELLED) : (FAILED(error) ? error : E_FAIL);
			}
				if(!ret) _Settings.Load();
			return ret;
		}
    case IDNO:
      return true;
    case IDCANCEL:
		{
			if (reason) *reason = HRESULT_FROM_WIN32(ERROR_CANCELLED);
			_Settings.Load();
			return false;
		}
    default:
		// An interrupted dialog is not consent to discard unsaved changes.
		if (reason) *reason = HRESULT_FROM_WIN32(ERROR_CANCELLED);
		_Settings.Load();
		return false;
    }
  }
  return true;
}

void  CMainFrame::SetIsText() {
  RefreshStatusMainPane();
}

void  CMainFrame::StopIncSearch(bool fCancel) {
  if (!m_incsearch)
    return;
  m_incsearch=0;
  m_sel_changed=true; // will cause status line update soon
  if (fCancel)
    m_doc->m_body.CancelIncSearch();
  else
    m_doc->m_body.StopIncSearch();
  RefreshStatusMainPane();
}

HWND CMainFrame::Create(HWND parent, ATL::_U_RECT rect, LPCTSTR name,
	DWORD style, DWORD exStyle, HMENU menu, LPVOID parameter)
{
	// Preserve WTL's registration, thunk, ownership and CreateEx routing. Only
	// the rectangle subtraction differs: CW_USEDEFAULT must not overflow LONG.
	ATLASSERT(m_hWnd == NULL);
	const ATOM atom = GetWndClassInfo().Register(&m_pfnSuperWindowProc);
	style = GetWndStyle(style);
	exStyle = GetWndExStyle(exStyle);
	if (!m_thunk.Init(NULL, NULL))
	{
		::SetLastError(ERROR_OUTOFMEMORY);
		return NULL;
	}
	if (atom == 0) return NULL;
	WTL::ModuleHelper::AddCreateWndData(&m_thunk.cd, this);
	if (menu == NULL && (style & WS_CHILD))
		menu = reinterpret_cast<HMENU>(this);
	const RECT& bounds = rect.m_lpRect ? *rect.m_lpRect : ATL::CWindow::rcDefault;
	const HWND window = ::CreateWindowEx(exStyle, MAKEINTATOM(atom), name, style,
		bounds.left, bounds.top, WindowRectangle::Span(bounds.right, bounds.left),
		WindowRectangle::Span(bounds.bottom, bounds.top), parent, menu,
		WTL::ModuleHelper::GetModuleInstance(), parameter);
	ATLASSERT(window == NULL || m_hWnd == window);
	return window;
}

CMainFrame::FILE_OP_STATUS CMainFrame::SaveFile(bool askname) {
  ATLASSERT(m_doc!=NULL);

  // force consistent html view
  if ((IsSourceActive() && CommitSourceDocument() != EditorSourceOperationResult::Success) || m_bad_xml) // added by SeNS: do not save bad xml!
    return FAIL;

  const DocumentSavePlan savePlan = DocumentSavePlan::Create(askname, m_doc->m_namevalid, m_document_session.Location());

  DocumentSaveController saveController;
  if (savePlan.target == DocumentSaveTarget::CurrentArchive)
  {
	const DocumentSaveResult result = saveController.SaveCurrent(*m_doc, m_document_session, m_document_session.Location());
	if (!result.Succeeded())
	{
		if (result.failure == DocumentSaveFailureKind::ArchiveWrite)
		{
			if (RuntimeTests::IsScenario(L"archive-recovery-external-verify"))
			{
				wchar_t diagnostic[16] = {};
				swprintf_s(diagnostic, _countof(diagnostic), L"%d", static_cast<int>(result.archiveError.code));
				::SetEnvironmentVariable(L"FBE_NEXT_TEST_ARCHIVE_SAVE_ERROR", diagnostic);
			}
			FbeArchiveUi::ShowError(m_hWnd, result.archiveError);
		}
		return FAIL;
	}
	CommitSuccessfulSave();
	return OK;
  }

  if (!askname && m_doc->m_namevalid) {
    const DWORD attributes = ::GetFileAttributes(m_doc->m_filename);
    if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_READONLY)) {
      if (U::MessageBox(MB_YESNO | MB_ICONEXCLAMATION | MB_DEFBUTTON1,
            IDR_MAINFRAME, IDS_READONLY_SAVE_MSG, static_cast<LPCWSTR>(m_doc->m_filename)) == IDYES)
        return SaveFile(true);
      return CANCELLED;
    }
  }

  if (savePlan.target == DocumentSaveTarget::SaveAs) { // ask user about save file name
    CString encoding;
    HRESULT dialogError = S_OK;
    CString filename(GetSaveFileName(encoding, dialogError));
    if (FAILED(dialogError)) {
      U::ReportError(dialogError);
      return FAIL;
    }
    if (filename.IsEmpty())
      return CANCELLED;
    const bool wasFbd = m_doc->GetDocumentFileType() == FictionBookFileType::Fbd;
	DocumentSaveAsRequest request; request.filename = filename; request.encoding = encoding;
    if (saveController.SaveAsNormal(*m_doc, m_document_session, request).Succeeded()) {
	  if (wasFbd != IsFbdFile(filename)) ResetValidationStatus();
	  m_recentDocuments.OnSavedAsNormal(filename);
	  CommitSuccessfulSave(true);
	  UpdateStatusBar();
      return OK;
    }
    return FAIL;
  }
  const DocumentSaveResult currentSave = saveController.SaveCurrent(*m_doc, m_document_session, m_document_session.Location());

  if(currentSave.Succeeded())
  {
	  CommitSuccessfulSave(true);
	  return OK;
  }
  else
  {
	const HRESULT saveError = m_doc->GetLastSaveError();
	const bool accessDenied = saveError == E_ACCESSDENIED || HRESULT_CODE(saveError) == ERROR_ACCESS_DENIED;
	if (accessDenied && U::MessageBox(MB_YESNO | MB_ICONEXCLAMATION | MB_DEFBUTTON1,
		IDR_MAINFRAME, IDS_SAVE_ACCESS_DENIED_MSG, static_cast<LPCWSTR>(m_doc->m_filename)) == IDYES)
		return SaveFile(true);
	return FAIL;
  }
}

void CMainFrame::CommitSuccessfulSave(bool nativeCheckpointEstablished)
{
    m_need_title_update = true;
    // The file was committed, but a later edit must remain dirty and retain recovery.
    if (m_doc->ConsumePostSaveChanges()) {
        const CString warning = FbeLoadRuntimeStringByKey(L"fbe.status.saved.newer_changes",
            L"File saved; newer changes remain unsaved. Save again.");
        ::SendMessage(m_hWnd, AU::WM_SETSTATUSTEXT, AU::StatusTextImmediate, reinterpret_cast<LPARAM>(static_cast<LPCWSTR>(warning)));
        return;
    }
	if (!nativeCheckpointEstablished) m_doc->MarkSavePoint();
	if (IsSourceActive()) {
		m_source.SendMessage(SCI_SETSAVEPOINT);
		m_source_view_session.FinishSaveSynchronization();
	}
	if (!m_recovery.DeleteIfWritten()) {
		try { ReportRecoveryFailure(); }
		catch (...) {} // Cleanup diagnostics cannot invalidate a committed user Save.
	}
}

CMainFrame::FILE_OP_STATUS  CMainFrame::LoadFile(const wchar_t *initfilename, const DocumentLocation* preferredArchiveLocation)
{
  if (m_automation_controller_token || (m_doc && m_doc->RecoverySnapshotInProgress())) return CANCELLED;
  CString filename(initfilename);
  if (filename.IsEmpty())
    filename = GetOpenFileName();
  if (filename.IsEmpty())
    return CANCELLED;

  ResolvedOpenDocument resolved;
  const bool archive = DetectDocumentContainerKind(filename) != DocumentContainerKind::None;
  FbeArchive::Error archiveError;
  if (archive && !FbeArchiveUi::ResolveOpenRequest(filename, resolved, preferredArchiveLocation, &archiveError))
  {
    if (archiveError.code != FbeArchive::ErrorCode::None) FbeArchiveUi::ShowError(m_hWnd, archiveError);
    return CANCELLED;
  }

	if (!RuntimeTests::IsScenario(L"archive-mru-runtime") && !DiscardChanges())
	    return CANCELLED;

  EnableWindow(FALSE);
  m_status.SetPaneText(ID_DEFAULT_PANE, FbeLoadRuntimeString(IDS_STATUS_LOADING));
	DocumentOpenSource source = archive ? DocumentOpenSource() : DocumentOpenSource::Normal(filename);
	if (archive) { source.location = resolved.location; source.rawBytes = resolved.rawBytes; }
	DocumentLifecycleController lifecycle(*this, m_doc, m_document_session, m_view);
	const DocumentLifecycleResult lifecycleResult = lifecycle.Open(source);
  EnableWindow(TRUE);
  if (!lifecycleResult.Succeeded())
  {
	  if (LoadToScintilla(filename)) return OK;
	  return FAIL;
  }

  AttachDocument(m_doc, true);
  m_bad_xml = false;
  ResetStatusForDocument();
  return OK;
}

void  CMainFrame::GetDocumentStructure() {
  if (!m_document_session.HasDocument()) return;
  m_doc_changed=false;
  RebuildDocumentTree();
}

void CMainFrame::RebuildDocumentTree()
{
	FBE_TRACE_ZONE("Tree.RebuildDocumentStructure");
	auto& tree = m_document_tree.m_tree.m_tree;
	if (!tree.IsWindow() || tree.IsScriptMode() || !m_document_session.HasDocument() || !m_doc->m_body.HasDoc())
		return;
	const auto generation = m_document_session.OpenGeneration();
	const auto view = m_editor_view_state.Current();
	const bool visible = _Settings.ViewDocumentTree() &&
		(view == BODY || (view == DESC && _Settings.ShowTreeInDescription()));
	const bool initial = visible && generation == m_document_tree_presented_generation &&
		generation != m_document_tree_open_generation;
	const auto expansion = _Settings.GetDocumentTreeExpansion();
	const bool trace = initial && StartupTrace::Enabled();
	const auto started = trace ? ::GetTickCount64() : 0;
	const long markupVersion = m_doc->m_body.GetVersionNumber();
	m_document_tree_markup_version = -1;
	// This full rebuild consumes an earlier dirty-tree notification. Any
	// reentrant change during reconstruction can set the flag again.
	m_doc_changed = false;
	tree.GetDocumentStructure(m_doc->m_body.Document(), initial && expansion == DocumentTreeExpansion::Full);
	if (tree.GetCount() > 0 && generation == m_document_session.OpenGeneration() && markupVersion >= 0 &&
		m_doc->m_body.GetVersionNumber() == markupVersion) {
		m_document_tree_markup_generation = generation;
		m_document_tree_markup_version = markupVersion;
	}
	if (!initial || generation != m_document_session.OpenGeneration()) return;
	m_document_tree_open_generation = generation;
	const auto expandedStarted = trace ? ::GetTickCount64() : 0;
	if (expansion != DocumentTreeExpansion::Collapsed)
		tree.ExpandBranches(expansion == DocumentTreeExpansion::Full, true);
	if (trace) {
		CString details;
		details.Format(L"number=%d; count=%u; duration-ms=%llu; elapsed-ms=%llu",
			static_cast<int>(expansion), tree.GetCount(), expandedStarted - started, ::GetTickCount64() - expandedStarted);
		StartupTrace::Event(L"tree-profile", L"TR100", details);
	}
}

bool CMainFrame::GetInternalXmlScriptSourceText(CString& text) const
{
	return m_xml_script_backend.GetSourceText(text);
}

XmlScriptDiagnostic CMainFrame::ValidateInternalXmlScriptText(const CString& text) const
{
	return m_xml_script_backend.ValidateSourceText(text);
}

XmlScriptDiagnostic CMainFrame::ApplyInternalXmlScriptText(const CString& text, const CString& operationName)
{
	return m_xml_script_backend.ApplySourceText(text, operationName);
}

#include "scripts/ScriptingDocumentAutomation.inl"

LRESULT CMainFrame::OnXmlScriptApi(UINT, WPARAM, LPARAM data, BOOL&)
{
	XmlScriptApiRequest* request = reinterpret_cast<XmlScriptApiRequest*>(data);
	if(request == NULL) return 0;
	if (request->operation == XmlScriptApiOperation::AutomationDocumentPath) {
		if (m_document_session.HasDocument() && m_doc->m_namevalid)
			request->resultText = FbeScripts::AbsoluteScriptPath(m_doc->m_filename);
		return 1;
	}
    if (request->operation == XmlScriptApiOperation::AutomationUndo) {
        try {
            if (!FbeScripts::UsesClassicCompatibility() || !m_document_session.HasDocument() || IsSourceActive())
                CheckError(HRESULT_FROM_WIN32(ERROR_INVALID_STATE));
            // MSHTML can wrap the child script's document in a different
            // dispatch object. Its page helper carries the native document identity.
            if (!request->classicCompatibility &&
                !::IsEqualGUID(request->binaryDocumentIdentity, m_doc->ClipboardIdentity())) {
                CComPtr<IDispatch> document(static_cast<IDispatch*>(m_doc->m_body.Document().GetInterfacePtr()));
                if (!document || !document.IsEqualObject(request->arguments[0].pdispVal)) {
                    request->message = L"Undo requires the current editor document.";
                    CheckError(E_INVALIDARG);
                }
            }
            auto& resources = FbeScripts::DocumentResources();
            if (request->scriptingMethod == 1) {
                CheckError(CheckAutomationTransition());
                resources.classicUndo = std::make_unique<FbeScripts::DocumentUpdate>(m_doc->m_body.MarkupServices(),
                    m_doc->m_body.m_hWnd, false, request->arguments[1].bstrVal, false);
            } else {
                if (!resources.classicUndo) {
                    request->message = L"This script has no open Undo unit for the current document.";
                    CheckError(HRESULT_FROM_WIN32(ERROR_INVALID_STATE));
                }
                auto owned = std::move(resources.classicUndo);
                owned->Close();
            }
            request->succeeded = true;
        } catch (const _com_error& error) { request->error = error.Error(); }
        catch (const std::bad_alloc&) { request->error = E_OUTOFMEMORY; }
        catch (const CAtlException& error) { request->error = error.m_hr; }
        return 1;
    }
	if (request->operation == XmlScriptApiOperation::AutomationHtmlDocument) {
		if (m_document_session.HasDocument() && m_doc->m_body.HasDoc())
			request->returnValue = static_cast<IDispatch*>(m_doc->m_body.Document().GetInterfacePtr());
		else request->returnValue.vt = VT_NULL;
		return 1;
	}
	if (request->operation == XmlScriptApiOperation::ScriptingDocumentOperation &&
		FbeScripts::UsesDocumentAutomation(request->scriptingMethod)) {
		try { DispatchAutomationRequest(*request); }
		catch (const _com_error& error) { request->error = error.Error(); }
		catch (const std::bad_alloc&) { request->error = E_OUTOFMEMORY; }
		catch (const CAtlException& error) { request->error = error.m_hr; }
		if (request->fileCommitted && FAILED(request->error)) request->error = FbeScripts::SavedWithPendingState;
		return 1;
	}
    // PutBinaries runs before the new document is installed in the session.
    // The helper carries its document GUID, never a borrowed owner pointer.
    if (request->operation == XmlScriptApiOperation::ScriptingDocumentOperation && (request->scriptingMethod == 1002 || request->scriptingMethod == 1003)) {
        try {
            IDispatch* element = request->arguments[1].vt == VT_DISPATCH ? request->arguments[1].pdispVal : nullptr;
            FB::Doc* owner = FB::Doc::BinaryOwner(request->binaryDocumentIdentity);
            if (!owner) CheckError(E_UNEXPECTED);
            if (request->scriptingMethod == 1003) request->returnValue = owner->UniqueBinaryId(request->arguments[0].bstrVal);
            else owner->BinaryStoreNotification(request->arguments[0].bstrVal, element);
            request->succeeded = true;
        } catch (const _com_error& error) { request->error = error.Error(); }
        catch (const std::bad_alloc&) { request->error = E_OUTOFMEMORY; }
        catch (const CAtlException& error) { request->error = error.m_hr; }
        return 1;
    }
	if (!m_document_session.HasDocument()) { request->error = E_UNEXPECTED; return 1; }
	if (FbeScripts::extendedModalActive) { request->error = E_UNEXPECTED; return 1; }
	if (request->operation == XmlScriptApiOperation::ValidateCurrentDocument) {
		const XmlScriptDiagnostic diagnostic = m_xml_script_backend.ValidateCurrentDocument();
		request->error = diagnostic.error;
		request->valid = diagnostic.valid;
		request->line = diagnostic.line; request->column = diagnostic.column;
		request->message = diagnostic.message;
		request->succeeded = SUCCEEDED(diagnostic.error);
		return 1;
	}
	if(request->operation == XmlScriptApiOperation::ScriptingDocumentOperation)
	{
#include "scripts/ScriptingDocumentSave.inl"
        if (request->scriptingMethod >= 153 && request->scriptingMethod <= 163) {
            try {
                if(request->scriptingMethod>=161)
                    FbeScripts::Status::Operation(m_hWnd,request->scriptingMethod,request->arguments,request->returnValue);
                else request->returnValue = request->scriptingMethod<=156
                    ? CComVariant(FbeScripts::ExtendedDialogs::Show(m_hWnd,request->scriptingMethod,request->arguments))
                    : FbeScripts::Clipboard::Operation(m_hWnd,request->scriptingMethod,request->arguments);
                request->succeeded = true;
            } catch(const _com_error& error) { request->error = error.Error(); }
            catch(const std::bad_alloc&) { request->error = E_OUTOFMEMORY; }
            catch(const CAtlException& error) { request->error = error.m_hr; }
            return 1;
        }
        if (request->scriptingMethod >= 147 && request->scriptingMethod <= 152) {
            try {
                if (!m_doc) CheckError(E_UNEXPECTED);
                if (IsSourceActive()) CheckError(E_NOTIMPL);
                if (request->scriptingMethod >= 149 && request->scriptingMethod <= 151)
                    FbeScripts::Binary::Mutate(m_doc, request->scriptingMethod, request->arguments, request->returnValue);
                else request->returnValue = FbeScripts::Binary::Read(m_doc, request->scriptingMethod, request->arguments);
                request->succeeded = true;
            } catch (const _com_error& error) { request->error = error.Error(); }
            catch (const std::bad_alloc&) { request->error = E_OUTOFMEMORY; }
            catch (const CAtlException& error) { request->error = error.m_hr; }
            catch (...) { request->error = E_UNEXPECTED; }
            return 1;
        }
#include "scripts/ScriptingDocumentApi.inl"
	}
	if(request->operation == XmlScriptApiOperation::GetScriptingEnvironment)
	{
		request->viewMode = m_editor_view_state.Current() == SOURCE ? L"source" :
			(m_editor_view_state.Current() == DESC ? L"description" : L"design");
		request->documentModified = DocChanged();
		if (!request->scriptPath.IsEmpty()) request->scriptUid = m_scripts.FindScriptUid(request->scriptPath, _Settings.GetScriptsFolder());
		request->succeeded = true;
		return 1;
	}
	if(request->operation == XmlScriptApiOperation::GetSourceText)
	{
		try {
			if (RuntimeTests::ConsumeXmlMemoryFault(L"get-source-atl")) AtlThrow(E_OUTOFMEMORY);
			request->succeeded = GetInternalXmlScriptSourceText(request->resultText);
			request->valid = request->succeeded;
			if(!request->succeeded) request->message = L"No document is open.";
			return request->succeeded ? 1 : 0;
		} catch (const _com_error& error) { request->error = error.Error(); }
		catch (const CAtlException& error) { request->error = error.m_hr; }
		catch (const std::bad_alloc&) { request->error = E_OUTOFMEMORY; }
		catch (...) { request->error = E_UNEXPECTED; }
		request->succeeded = false;
		request->valid = false;
		request->resultText.Empty();
		request->message.Empty();
		return 1;
	}
	if(request->operation == XmlScriptApiOperation::ApplySourceText && FbeScripts::HasDocumentUpdates())
	{
		request->succeeded = true;
		request->message = L"Close document updates before replacing the document.";
		return 1;
	}
	if(request->text == NULL) { request->message = L"XML text is missing."; return 0; }
	try {
		const XmlScriptDiagnostic diagnostic = request->operation == XmlScriptApiOperation::ValidateSourceText
			? ValidateInternalXmlScriptText(*request->text)
			: ApplyInternalXmlScriptText(*request->text, request->action ? *request->action : CString());
		request->valid = diagnostic.valid;
		request->line = diagnostic.line;
		request->column = diagnostic.column;
		request->error = diagnostic.error;
		request->message = diagnostic.message;
		if (request->message.IsEmpty() && FAILED(diagnostic.error))
			request->message = diagnostic.error == E_OUTOFMEMORY ? L"Out of memory." :
				(diagnostic.error == E_ABORT ? L"Could not restore the XML operation." : L"XML operation failed.");
	} catch (const _com_error& error) { request->error = error.Error(); request->valid = false; }
	catch (const CAtlException& error) { request->error = error.m_hr; request->valid = false; }
	catch (const std::bad_alloc&) { request->error = E_OUTOFMEMORY; request->valid = false; }
	catch (...) { request->error = E_UNEXPECTED; request->valid = false; }
	request->succeeded = true;
	return 1;
}

void CMainFrame::SynchronizeAfterXmlScriptApply(const CString& sourceText)
{
	m_source_view_session.ResetDocument();
	const int byteCount = ::WideCharToMultiByte(CP_UTF8, 0, sourceText,
		sourceText.GetLength(), NULL, 0, NULL, NULL);
	m_source.SendMessage(SCI_CLEARALL);
	if(byteCount > 0)
	{
		std::vector<char> utf8(static_cast<size_t>(byteCount));
		::WideCharToMultiByte(CP_UTF8, 0, sourceText, sourceText.GetLength(),
			utf8.data(), byteCount, NULL, NULL);
		m_source.SendMessage(SCI_APPENDTEXT, byteCount, reinterpret_cast<LPARAM>(utf8.data()));
	}
	m_source.SendMessage(SCI_EMPTYUNDOBUFFER);
	m_source.SendMessage(SCI_SETSAVEPOINT);
	ClearSelection();
	InvalidateSelectionContext();
	if(_Settings.ViewDocumentTree()) m_document_tree.GetDocumentStructure(m_doc->m_body.Document());
	m_need_title_update = true;
	m_sel_changed = true;
	MarkRecoveryDirty();
	InvalidateUi(UiDirtyDocument | UiDirtySource | UiDirtySelection | UiDirtyToolbar | UiDirtyStatus);
}

void CMainFrame::InvalidateAfterXmlHistoryClear()
{
	m_source_view_session.ResetDocument();
	m_doc_changed = true;
	m_sel_changed = true;
	m_need_title_update = true;
	MarkRecoveryDirty();
	InvalidateUi(UiDirtyDocument | UiDirtySource | UiDirtySelection | UiDirtyToolbar | UiDirtyStatus);
}

void  CMainFrame::GoTo(MSHTML::IHTMLElement *e) {
  try {
    m_doc->m_body.GoTo(e);
   // ShowView();
  }
  catch (_com_error&) {
  }
}

// message handlers
BOOL CMainFrame::PreTranslateMessage(MSG* pMsg)
{
	if (pMsg->message == WM_KEYDOWN && pMsg->wParam == VK_F3 && m_doc && IsSourceActive() &&
		(::GetKeyState(VK_SHIFT) & 0x8000) && !(::GetKeyState(VK_CONTROL) & 0x8000) &&
		!(::GetKeyState(VK_MENU) & 0x8000)) {
		auto& view = m_doc->m_body;
		const int flags = view.m_fo.flags;
		view.m_fo.flags |= CFBEView::FRF_REVERSE;
		view.SciFindNext(m_source, false, true);
		view.m_fo.flags = flags;
		return TRUE;
	}
	if (pMsg->message == WM_KEYDOWN && pMsg->hwnd == m_source && IsSourceActive() &&
		(::GetKeyState(VK_CONTROL) & 0x8000) && !(::GetKeyState(VK_SHIFT) & 0x8000) && !(::GetKeyState(VK_MENU) & 0x8000) &&
		(pMsg->wParam == 'Z' || pMsg->wParam == 'Y')) {
		const bool redo = pMsg->wParam == 'Y';
		if (!m_source.SendMessage(redo ? SCI_CANREDO : SCI_CANUNDO) && m_xml_script_backend.UndoFromSource(redo))
			return TRUE;
	}
	if(m_altRemoveToolbar != NULL &&
		((pMsg->message == WM_KEYDOWN && pMsg->wParam == VK_ESCAPE) ||
		 (pMsg->message == WM_SYSKEYUP && pMsg->wParam == VK_MENU))) {
		CancelScriptToolbarAltRemove(); return TRUE;
	}
	if(m_script_card_window.IsWindow() &&
		(pMsg->hwnd == m_script_card_window.m_hWnd || ::IsChild(m_script_card_window, pMsg->hwnd)) &&
		::IsDialogMessageW(m_script_card_window.m_hWnd, pMsg)) return TRUE;
	// reset ctrl tab
	if (pMsg->message == WM_KEYUP && pMsg->wParam == VK_CONTROL)
	{
		m_editor_view_state.SetCtrlTabActive(false);
	}
	TraceMainFrameHotkey(pMsg);
	if(pMsg->message == WM_KEYDOWN && pMsg->wParam == 'F' && (::GetKeyState(VK_CONTROL) & 0x8000) &&
		m_document_tree.IsWindow() && ::IsChild(m_document_tree, pMsg->hwnd) &&
		m_document_tree.m_tree.m_tree.IsScriptMode())
	{
		HWND search = m_document_tree.m_tree.ScriptSearchWindow();
		if(::IsWindow(search)) { ::SetFocus(search); ::SendMessage(search, EM_SETSEL, 0, -1); return TRUE; }
	}

	// well, if we are doing an incremental search, then swallow WM_CHARS
	if (m_incsearch && pMsg->hwnd != *this)
	{
		BOOL tmp;
		if(pMsg->message == WM_CHAR)
		{
			OnChar(WM_CHAR, pMsg->wParam, 0, tmp);
			return TRUE;
		}
		if ((pMsg->message == WM_KEYDOWN || pMsg->message == WM_KEYUP) &&
			(pMsg->wParam == VK_BACK || pMsg->wParam == VK_RETURN))
		{
			if (pMsg->message == WM_KEYDOWN)
				OnChar(WM_CHAR, pMsg->wParam, 0, tmp);
			return TRUE;
		}
	}

	// let other windows do their translations
	if(CFrameWindowImpl<CMainFrame>::PreTranslateMessage(pMsg))
		return TRUE;

	// this is needed to pass certain keys to the web browser
	HWND hWndFocus = ::GetFocus();
	if(m_doc)
	{
		if(::IsChild(m_doc->m_body,hWndFocus) ||
			(pMsg->message == WM_LBUTTONDOWN && ::IsChild(m_doc->m_body, pMsg->hwnd)))
		{
			if (m_doc->m_body.PreTranslateMessage(pMsg))
				return TRUE;
			/*    } else if (::IsChild(m_doc->m_desc,hWndFocus)) {
			if (m_doc->m_desc.PreTranslateMessage(pMsg))
			return TRUE;*/
		}
	}

	return FALSE;
}

namespace
{
constexpr UINT kBodyStructuralCommands[] = {
	ID_EDIT_ADD_BODY, ID_EDIT_ADD_TITLE, ID_EDIT_ADD_EPIGRAPH, ID_EDIT_ADD_ANN, ID_EDIT_ADD_TA,
	ID_EDIT_INS_IMAGE, ID_EDIT_INS_INLINEIMAGE, ID_EDIT_ADD_IMAGE, ID_EDIT_INS_POEM, ID_EDIT_INS_CITE,
	ID_EDIT_CLONE, ID_EDIT_SPLIT, ID_EDIT_MERGE, ID_EDIT_REMOVE_OUTER_SECTION, ID_STYLE_SUBTITLE,
	ID_INSERT_TABLE, ID_TABLE_INSERT_ROW_ABOVE, ID_TABLE_INSERT_ROW_BELOW, ID_TABLE_DELETE_ROW,
	ID_TABLE_INSERT_COLUMN_LEFT, ID_TABLE_INSERT_COLUMN_RIGHT, ID_TABLE_DELETE_COLUMN, ID_TABLE_DELETE_TABLE,
	ID_TABLE_TOGGLE_HEADER_CELL, ID_TABLE_MAKE_HEADER_CELLS, ID_TABLE_MAKE_NORMAL_CELLS,
	ID_TABLE_SELECT_ROW, ID_TABLE_SELECT_COLUMN, ID_TABLE_SELECT_TABLE
};
}

LRESULT CMainFrame::OnPreCommand(UINT, WPARAM wParam, LPARAM lParam, BOOL& bHandled)
{
	bHandled = FALSE;
	if (m_automation_controller_token && !lParam && HIWORD(wParam) <= 1) {
		bHandled = TRUE;
		return 0;
	}
	if (!m_document_session.HasDocument() && RequiresOpenDocument(LOWORD(wParam))) {
		bHandled = TRUE;
		return 0;
	}
	const UINT command = LOWORD(wParam);
	if (HIWORD(wParam) <= 1 && m_editor_view_state.Current() != BODY &&
		(std::find(std::begin(kBodyStructuralCommands), std::end(kBodyStructuralCommands), command) != std::end(kBodyStructuralCommands) ||
			(command == ID_EDIT_ADDBINARY && IsSourceActive()))) {
		bHandled = TRUE;
		return 0;
	}
    if (!m_document_session.HasDocument()) InvalidateUi(UiDirtyAll);
	TraceMainFrameCommand(wParam, lParam);
	if((HIWORD(wParam) == 0 || HIWORD(wParam) == 1) && LOWORD(wParam) != ID_EDIT_INCSEARCH)
		StopIncSearch(true);
	return 0;
}

namespace { ULONGLONG g_uiUpdateViewCmdCount = 0; }

void  CMainFrame::UIUpdateViewCmd(CFBEView& view, WORD wID, OLECMD& oc, const wchar_t *hk)
{
	if (StartupTrace::Enabled()) ++g_uiUpdateViewCmdCount;
	CString fbuf;
	fbuf.Format(L"%s\t%s", (const TCHAR*)view.QueryCmdText(oc.cmdID), hk);
	UISetText(wID, fbuf);
	UIEnable(wID, (oc.cmdf & OLECMDF_ENABLED) != 0);
}

namespace
{
// Aggregate diagnostics keep tracing useful without turning a profiler into
// the dominant source of idle work.
struct IdleProfile
{
	ULONGLONG count = 0, totalMilliseconds = 0, maxMilliseconds = 0;
	ULONGLONG commandUpdates = 0, sourceUpdates = 0, selectionUpdates = 0, attributeBarsUpdates = 0, toolbarUpdates = 0, statusUpdates = 0, toolbarLocalizationUpdates = 0;
	ULONGLONG treeUpdates = 0, fileChecks = 0, clipboardChecks = 0;
	ULONGLONG fileMilliseconds = 0, commandMilliseconds = 0, sourceMilliseconds = 0, selectionMilliseconds = 0, attributeBarsMilliseconds = 0;
	ULONGLONG toolbarMilliseconds = 0, statusMilliseconds = 0, toolbarLocalizationMilliseconds = 0, treeMilliseconds = 0, spellMilliseconds = 0, titleMilliseconds = 0;

	void Finish(ULONGLONG started)
	{
		const ULONGLONG elapsed = ::GetTickCount64() - started;
		++count; totalMilliseconds += elapsed;
		if (elapsed > maxMilliseconds) maxMilliseconds = elapsed;
		if ((count % 256) != 0) return;
		CString summary;
		summary.Format(L"idle-count=%llu; total-ms=%llu; max-ms=%llu; average-ms=%llu; command-state-updates=%llu; command-state-ms=%llu; ui-update-view-cmd-calls=%llu; check-command-calls=%llu; source-ui-updates=%llu; source-ui-ms=%llu; selection-context-updates=%llu; selection-context-ms=%llu; link-table-attribute-bars-updates=%llu; link-table-attribute-bars-ms=%llu; selection-container-queries=%llu; selection-struct-con-queries=%llu; selection-struct-table-con-queries=%llu; js-com-calls=%llu; toolbar-updates=%llu; toolbar-ms=%llu; toolbar-localization-updates=%llu; toolbar-localization-ms=%llu; status-updates=%llu; status-ms=%llu; tree-updates=%llu; tree-ms=%llu; file-fingerprint-checks=%llu; file-fingerprint-ms=%llu; clipboard-checks=%llu; spell-ms=%llu; title-ms=%llu",
			count, totalMilliseconds, maxMilliseconds, totalMilliseconds / count,
			commandUpdates, commandMilliseconds, g_uiUpdateViewCmdCount, StartupTrace::UiCheckCommandCount(), sourceUpdates, sourceMilliseconds, selectionUpdates, selectionMilliseconds, attributeBarsUpdates, attributeBarsMilliseconds,
			StartupTrace::UiSelectionContainerQueryCount(), StartupTrace::UiSelectionStructConQueryCount(), StartupTrace::UiSelectionStructTableConQueryCount(), StartupTrace::UiComCallCount(),
			toolbarUpdates, toolbarMilliseconds, toolbarLocalizationUpdates, toolbarLocalizationMilliseconds, statusUpdates, statusMilliseconds, treeUpdates, treeMilliseconds, fileChecks, fileMilliseconds,
			clipboardChecks, spellMilliseconds, titleMilliseconds);
		StartupTrace::Event(L"performance", L"P410", summary);
	}
};

IdleProfile g_idleProfile;
}

void CMainFrame::RebuildSelectionContext()
{
	if (m_selection_context.valid || !m_doc || !m_doc->m_body.HasDoc() || IsSourceActive())
		return;

	m_selection_context.Invalidate();
	try
	{
		// The command-update path used to call seven SelectionStruct* helpers.
		// Each helper starts from SelectionContainer(), so one caret event made
		// several equivalent MSHTML range queries and parent walks.  Keep those
		// public helpers for their other callers, but build this short-lived UI
		// snapshot from one range/container query and one ancestor traversal.
		StartupTrace::CountUiSelectionContextContainerQuery();
		m_selection_context.container = m_doc->m_body.SelectionContainer();
		for (MSHTML::IHTMLElementPtr current(m_selection_context.container); current; current = current->parentElement)
		{
			const _bstr_t tagName(current->tagName);
			const _bstr_t className(current->className);
			if (U::scmp(tagName, L"SPAN") == 0)
			{
				m_selection_context.insideSpan = true;
				if (U::scmp(className, L"code") == 0)
					m_selection_context.insideCode = true;
			}
			if (!m_selection_context.structuralContainer &&
				(U::scmp(tagName, L"P") == 0 || U::scmp(tagName, L"DIV") == 0))
				m_selection_context.structuralContainer = current;
			if (!m_selection_context.image && U::scmp(className, L"image") == 0 && U::scmp(tagName, L"SPAN") != 0)
				m_selection_context.image = current;
			if (!m_selection_context.section && U::scmp(className, L"section") == 0)
				m_selection_context.section = current;
			if (!m_selection_context.table && U::scmp(className, L"table") == 0)
				m_selection_context.table = current;
			if (!m_selection_context.tableCell && (U::scmp(className, L"th") == 0 || U::scmp(className, L"td") == 0))
				m_selection_context.tableCell = current;
			if (!m_selection_context.anchor &&
				(U::scmp(tagName, L"A") == 0 ||
					((U::scmp(tagName, L"DIV") == 0 || U::scmp(tagName, L"SPAN") == 0) && U::scmp(className, L"image") == 0)))
				m_selection_context.anchor = current;
		}
		// SelectionContainer already resolves MSHTML control ranges.  The only
		// remaining transient case is a command-bar click during a table drag;
		// reuse its recorded anchor instead of starting a second selection query.
		if (!m_selection_context.tableCell)
			m_selection_context.tableCell = m_doc->m_body.TableSelectionAnchor();
		m_selection_context.valid = true;
		if (StartupTrace::Enabled()) ++g_idleProfile.selectionUpdates;
	}
	catch (const _com_error&)
	{
		m_selection_context.Invalidate();
	}
}

DWORD CMainFrame::BuildBodyCommandState(CFBEView& view)
{
	if (!m_selection_context.structuralContainer || !view.Document())
		return 0;
	try
	{
		CComDispatchDriver script(view.Script());
		_variant_t args[3];
		args[2] = m_selection_context.structuralContainer.GetInterfacePtr();
		args[1] = m_selection_context.insideCode;
		args[0] = m_selection_context.insideSpan;
		_variant_t result;
		StartupTrace::CountUiComCall();
		script.InvokeN(L"GetBodyCommandState", args, 3, &result);
		DWORD state = result.vt == VT_I4 || result.vt == VT_UI4 ? static_cast<DWORD>(result) : 0;
		return state;
	}
	catch (const _com_error&)
	{
		return 0;
	}
}

BOOL CMainFrame::OnIdle()
{
	const bool profileIdle = StartupTrace::Enabled();
	const ULONGLONG idleStarted = profileIdle ? ::GetTickCount64() : 0;
	if (m_hasDeferredPasteView) {
		if (!m_doc || !m_document_session.HasDocument() ||
			!::IsEqualGUID(m_deferredPasteDocument, m_doc->ClipboardIdentity())) {
			m_hasDeferredPasteView = false;
		} else if (m_doc->m_body.FlushPendingHtmlPasteForViewChange()) {
			const EditorView deferred = m_deferredPasteView;
			m_hasDeferredPasteView = false;
			if (m_doc && m_document_session.HasDocument() &&
				::IsEqualGUID(m_deferredPasteDocument, m_doc->ClipboardIdentity()))
				ShowView(deferred);
		}
	}
    if (m_doc && !m_document_session.HasDocument()) {
        if (m_ui_dirty != UiDirtyNone || m_need_title_update) PresentClosedDocument();
        m_ui_dirty = UiDirtyNone;
        if (profileIdle) g_idleProfile.Finish(idleStarted);
        return false;
    }
	// LoadFromHTML pumps messages before DocumentComplete.  Do not run the
	// command-update path until its MSHTML document is available.
	if (!m_doc || !m_doc->m_body.HasDoc())
	{
		UIEnable(ID_FILE_QUALITY_CHECK, false);
		if (profileIdle) g_idleProfile.Finish(idleStarted);
		return false;
	}
	UIEnable(ID_FILE_QUALITY_CHECK, m_doc->GetDocumentFileType() == FictionBookFileType::Fb2);

	const ULONGLONG fileCheckStarted = profileIdle ? ::GetTickCount64() : 0;
	if(CheckFileTimeStampIfDue())
	{
		if (profileIdle) g_idleProfile.fileMilliseconds += ::GetTickCount64() - fileCheckStarted;
		if (profileIdle) g_idleProfile.Finish(idleStarted);
		return true;
	}
	if (profileIdle) g_idleProfile.fileMilliseconds += ::GetTickCount64() - fileCheckStarted;

	// The listener path returns immediately; the fallback remains live even
	// while every other UI state is stable.
	RefreshClipboardStateFallbackIfDue();

	const ULONGLONG commandStarted = profileIdle ? ::GetTickCount64() : 0;
	if (IsSourceActive())
	{
		if ((m_ui_dirty & (UiDirtySource | UiDirtyView)) != UiDirtyNone)
		{
		const ULONGLONG sourceStarted = profileIdle ? ::GetTickCount64() : 0;
		if (profileIdle) ++g_idleProfile.sourceUpdates;
		if (profileIdle) ++g_idleProfile.commandUpdates;
		static WORD disabled_commands[] =
		{
			ID_EDIT_BOLD,
			ID_EDIT_ITALIC,
			ID_EDIT_STRIK,
			ID_EDIT_SUP,
			ID_EDIT_SUB,
			ID_EDIT_CODE,
			ID_STYLE_NORMAL,
			ID_STYLE_TEXTAUTHOR,
			ID_STYLE_LINK,
			ID_STYLE_NOTE,
			ID_STYLE_NOLINK,
			ID_VIEW_TREE,
			ID_GOTO_REFERENCE,
			ID_GOTO_FOOTNOTE,
		};

		for (int i = 0; i < sizeof(disabled_commands)/sizeof(disabled_commands[0]); ++i)
			UIEnable(disabled_commands[i], FALSE);

		m_contextAttributeBars.SetLinkAvailability(LinkAttributeAvailability{ false, false, false, false });
		m_contextAttributeBars.SetTableAvailability(TableAttributeAvailability{ false, false, false, false, false, false, false, false, false });

		bool fCanCC = m_source.SendMessage(SCI_GETSELECTIONSTART) != m_source.SendMessage(SCI_GETSELECTIONEND);
		UIEnable(ID_EDIT_COPY, fCanCC);
		UIEnable(ID_EDIT_CUT, fCanCC);
		UIEnable(ID_EDIT_PASTE, m_source.SendMessage(SCI_CANPASTE) != 0);
		UIEnable(ID_EDIT_PASTE_TEXT, m_source.SendMessage(SCI_CANPASTE) != 0);
		UIEnable(ID_EDIT_PASTE2, m_source.SendMessage(SCI_CANPASTE) != 0);

		UIEnable(ID_GOTO_WRONGTAG, true);

		if(m_source.SendMessage(SCI_CANUNDO) || m_xml_script_backend.CanUndoFromSource(false))
		{
			UISetText(ID_EDIT_UNDO, FbeLoadRuntimeStringByKey(L"fbe.menu.idr_mainframe.edit.undo", L"&Undo"));
			UIEnable(ID_EDIT_UNDO, 1);
		}
		else
		{
			UISetText(ID_EDIT_UNDO, FbeLoadRuntimeStringByKey(L"fbe.menu.idr_mainframe.edit.undo", L"&Undo"));
			UIEnable(ID_EDIT_UNDO, 0);
		}

		if(m_source.SendMessage(SCI_CANREDO) || m_xml_script_backend.CanUndoFromSource(true))
		{
			UISetText(ID_EDIT_REDO, FbeLoadRuntimeStringByKey(L"fbe.menu.idr_mainframe.edit.redo", L"&Redo"));
			UIEnable(ID_EDIT_REDO, 1);
		}
		else
		{
			UISetText(ID_EDIT_REDO, FbeLoadRuntimeStringByKey(L"fbe.menu.idr_mainframe.edit.redo", L"&Redo"));
			UIEnable(ID_EDIT_REDO, 0);
		}

		m_last_sci_ovr = m_source.SendMessage(SCI_GETOVERTYPE);
		m_status.SetPaneText(ID_PANE_INS, CurrentOverwriteMode() ? strOVR : strINS);

		// Added by SeNS: issue (wish) #127
		DisplayCharCode();
		if (profileIdle) g_idleProfile.sourceMilliseconds += ::GetTickCount64() - sourceStarted;
		}
	}
	// BODY-specific command status.  DESCRIPTION has its own form events and
	// must not fall through into the MSHTML BODY command matrix.
	else if (m_editor_view_state.Current() == BODY)
	{
		if ((m_ui_dirty & (UiDirtySelection | UiDirtyDocument | UiDirtyView)) != UiDirtyNone)
		{
		if (profileIdle) ++g_idleProfile.commandUpdates;
		// check if editing commands can be performed

		CFBEView& view = ActiveView();

		static OLECMD mshtml_commands[] =
		{
			{IDM_REDO},				// 0
			{IDM_UNDO},				// 1
			{IDM_COPY},				// 2
			{IDM_CUT},				// 3
			{IDM_PASTE},			// 4
			{IDM_UNLINK},			// 5
			{IDM_BOLD},				// 6
			{IDM_ITALIC},			// 7
			{IDM_STRIKETHROUGH},	// 8
			{IDM_SUPERSCRIPT},		// 9
			{IDM_SUBSCRIPT},		// 10
		};
		view.QueryStatus(mshtml_commands, sizeof(mshtml_commands)/sizeof(mshtml_commands[0]));

		static WORD	fbe_commands[] =
		{
			ID_EDIT_REDO,
			ID_EDIT_UNDO,
			ID_EDIT_COPY,
			ID_EDIT_CUT,
			ID_EDIT_PASTE,
			ID_STYLE_NOLINK,
			ID_EDIT_BOLD,
			ID_EDIT_ITALIC,
			ID_EDIT_STRIK,
			ID_EDIT_SUP,
			ID_EDIT_SUB,
			ID_EDIT_CODE,
			ID_GOTO_REFERENCE,
			ID_GOTO_FOOTNOTE
		};

		for (int jj=0; jj < sizeof(mshtml_commands)/sizeof(mshtml_commands[0]); ++jj)
		{
			DWORD flags = mshtml_commands[jj].cmdf;
			WORD cmd = fbe_commands[jj];
			UIEnable(cmd, (flags & OLECMDF_ENABLED) != 0);
			UISetCheck(cmd, (flags & OLECMDF_LATCHED) != 0);
		}
		UIUpdateViewCmd(view, ID_EDIT_REDO, mshtml_commands[0], L"Ctrl+Y");
		UIUpdateViewCmd(view, ID_EDIT_UNDO, mshtml_commands[1], L"Ctrl+Z");

		UIEnable(ID_EDIT_FINDNEXT, view.CanFindNext());

		RebuildSelectionContext();
		const DWORD bodyState = BuildBodyCommandState(view);
		const auto enableBody = [&](WORD command, DWORD bit) { UIEnable(command, (bodyState & bit) != 0); };
		bool canCreateLink = false;
		try { canCreateLink = view.Document()->queryCommandEnabled(L"CreateLink") == VARIANT_TRUE; }
		catch (const _com_error&) { }
		UIEnable(ID_STYLE_LINK, canCreateLink);
		UIEnable(ID_STYLE_NOTE, canCreateLink);
		enableBody(ID_STYLE_NORMAL, 4); enableBody(ID_STYLE_SUBTITLE, 8); enableBody(ID_STYLE_TEXTAUTHOR, 16);
		enableBody(ID_EDIT_ADD_TITLE, 1); UIEnable(ID_EDIT_ADD_BODY, true); enableBody(ID_EDIT_ADD_TA, 1024);
		enableBody(ID_EDIT_CLONE, 2); enableBody(ID_EDIT_INS_IMAGE, 32); enableBody(ID_EDIT_INS_INLINEIMAGE, 64);
		enableBody(ID_EDIT_ADD_IMAGE, 128); enableBody(ID_EDIT_ADD_EPIGRAPH, 256); enableBody(ID_EDIT_ADD_ANN, 512);
		UIEnable(ID_EDIT_SPLIT, view.SplitContainer(true));
		UIEnable(ID_EDIT_INS_POEM, view.InsertPoem(true));
		UIEnable(ID_EDIT_INS_CITE, view.InsertCite(true));
		enableBody(ID_EDIT_CODE, 8192); UISetCheck(ID_EDIT_CODE, (bodyState & 16384) != 0);
		UIEnable(ID_INSERT_TABLE, view.InsertTable(true));
		UpdateTableCommandState();
		UIEnable(ID_GOTO_FOOTNOTE, view.GoToFootnote(true) || view.GoToReference(true));
		UIEnable(ID_GOTO_REFERENCE, view.GoToReference(true));
		enableBody(ID_EDIT_MERGE, 2048); enableBody(ID_EDIT_REMOVE_OUTER_SECTION, 4096);

		UIEnable(ID_GOTO_MATCHTAG, false);
		UIEnable(ID_GOTO_WRONGTAG, false);

		UIEnable(ID_EDIT_PASTE, m_source.SendMessage(SCI_CANPASTE) || m_clipboard_has_bitmap);
		UIEnable(ID_EDIT_PASTE_TEXT, ::IsClipboardFormatAvailable(CF_UNICODETEXT));

		if (m_sel_changed && /*GetCurView()*/m_editor_view_state.Current() != DESC)
		{
			const ULONGLONG selectionStarted = profileIdle ? ::GetTickCount64() : 0;
			RebuildSelectionContext();
			SetStatusContext(m_doc->m_body.SelPath());
			UpdateStatusBar();

			// update links and IDs
			try
			{
				LinkAttributeState linkState;
				LinkAttributeAvailability linkAvailability = {};
				TableAttributeState tableState;
				TableAttributeAvailability tableAvailability = {};
				MSHTML::IHTMLElementPtr an(m_selection_context.anchor);
				_variant_t    href;

				if(an)
					href = an->getAttribute(L"href", 2);

				if((bool)an && V_VT(&href)==VT_BSTR)
				{
					linkAvailability.href = true;
					linkState.href = CString(V_BSTR(&href));
					if(linkState.href.Find(L"file") == 0) linkState.href = linkState.href.Mid(linkState.href.ReverseFind(L'#'), 1024);
					bool img = (U::scmp(an->tagName, L"DIV") == 0) || (U::scmp(an->tagName, L"SPAN") == 0);
					if(img != m_cb_last_images)
						m_cb_updated = false;
					m_cb_last_images = img;
				}

				MSHTML::IHTMLElementPtr	sc(m_selection_context.structuralContainer);
				if(sc)
				{
					linkAvailability.id = true;
					if(U::scmp(sc->id, L"fbw_body"))
						linkState.id = static_cast<const wchar_t*>(sc->id);
				}

				MSHTML::IHTMLElementPtr	  im(m_selection_context.image);
				if(im)
				{
					linkAvailability.imageTitle = true;
					linkState.imageTitle = static_cast<const wchar_t*>(im->title);
				}

				// ??????????? ID ??? ????? <section>
				MSHTML::IHTMLElementPtr scstn(m_selection_context.section);
				if(scstn)
				{
					linkAvailability.section = true;
					linkState.section = static_cast<const wchar_t*>(scstn->id);
				}
				// ??????????? ID ??? ????? <table>
				MSHTML::IHTMLElementPtr sct(m_selection_context.table);
				if(sct)
				{
					tableAvailability.tableId = true;
					tableState.tableId = static_cast<const wchar_t*>(sct->id);
				}

				// ??????????? ID ??? ????? <tr>, <th>, <td>
				MSHTML::IHTMLElementPtr sctc(m_selection_context.tableCell);
				if (sctc) {
					tableAvailability.cellId = true;
					tableState.id = static_cast<const wchar_t*>(sctc->id);
				}

				// ??????????? style ??? ????? <table>
				_bstr_t	styleT("");
				MSHTML::IHTMLElementPtr scsT(m_doc->m_body.SelectionsStyleTB(styleT));
				if(scsT)
				{
					tableAvailability.tableStyle = true;
					if(U::scmp(styleT,L"") != 0) tableState.tableStyle = static_cast<const wchar_t*>(styleT);
				}

				// ??????????? style ??? ????? <th>, <td>
				_bstr_t	style("");
				MSHTML::IHTMLElementPtr scs(m_doc->m_body.SelectionsStyleB(style));
				if(scs)
				{
					tableAvailability.cellStyle = true;
					if(U::scmp(style,L"") != 0) tableState.style = static_cast<const wchar_t*>(style);
				}

				// ??????????? colspan ??? ????? <th>, <td>
				_bstr_t colspan("");
				MSHTML::IHTMLElementPtr scc(m_doc->m_body.SelectionsColspanB(colspan));
				if(scc)
				{
					tableAvailability.colspan = true;
					if(U::scmp(colspan, L"") != 0) tableState.colspan = static_cast<const wchar_t*>(colspan);
				}

				// ??????????? rowspan ??? ????? <th>, <td>
				_bstr_t rowspan("");
				MSHTML::IHTMLElementPtr scr(m_doc->m_body.SelectionsRowspanB(rowspan));
				if(scr)
				{
					tableAvailability.rowspan = true;
					if(U::scmp(rowspan,L"") != 0) tableState.rowspan = static_cast<const wchar_t*>(rowspan);
				}

				// ??????????? align ??? ????? <tr>
				_bstr_t alignTR("");
				MSHTML::IHTMLElementPtr scaTR(m_doc->m_body.SelectionsAlignTRB(alignTR));
				if(scaTR)
				{
					tableAvailability.rowAlign = true;
					if(U::scmp(alignTR,L"") != 0) tableState.rowAlign = static_cast<const wchar_t*>(alignTR);
				}

				// ??????????? align ??? ????? <th>, <td>
				_bstr_t align("");
				MSHTML::IHTMLElementPtr sca(m_doc->m_body.SelectionsAlignB(align));
				if(sca)
				{
					tableAvailability.align = true;
					if(U::scmp(align,L"") != 0) tableState.align = static_cast<const wchar_t*>(align);
				}

				// ??????????? valign ??? ????? <th>, <td>
				_bstr_t valign("");
				MSHTML::IHTMLElementPtr scva(m_doc->m_body.SelectionsVAlignB(valign));
				if(scva)
				{
					tableAvailability.valign = true;
					if(U::scmp(valign,L"") != 0) tableState.valign = static_cast<const wchar_t*>(valign);
				}
				const ULONGLONG attributeBarsStarted = profileIdle ? ::GetTickCount64() : 0;
				m_ignore_cb_changes = true;
				m_contextAttributeBars.ApplySelectionState(linkState, linkAvailability, tableState, tableAvailability);
				m_ignore_cb_changes = false;
				if (profileIdle) { ++g_idleProfile.attributeBarsUpdates; g_idleProfile.attributeBarsMilliseconds += ::GetTickCount64() - attributeBarsStarted; }
			}
			catch(_com_error&)
			{

			}

			// update current tree node
			if (!m_doc_changed && _Settings.ViewDocumentTree())
			{
				const ULONGLONG treeStarted = profileIdle ? ::GetTickCount64() : 0;
				m_document_tree.HighlightItemAtPos(m_selection_context.container); // locate appropriate tree node
				// Selection highlighting is a tree update too; include it in the
				// aggregate rather than hiding its cost in selection-context timing.
				if (profileIdle) { ++g_idleProfile.treeUpdates; g_idleProfile.treeMilliseconds += ::GetTickCount64() - treeStarted; }
			}

			m_sel_changed = false;
			if (profileIdle) g_idleProfile.selectionMilliseconds += ::GetTickCount64() - selectionStarted;
		}

		// insert/overwrite mode
		OLECMD oc = {IDM_OVERWRITE};
		view.QueryStatus(&oc, 1);
		bool fOvr = (oc.cmdf & OLECMDF_LATCHED) != 0;
		if (fOvr != m_last_ie_ovr)
		{
			m_last_ie_ovr = fOvr;
			m_status.SetPaneText(ID_PANE_INS, fOvr ? strOVR : strINS);
		}

		// added by SeNS: strange bug woraround - restore position on loaded from command line file
		if (m_restore_pos_cmdline)
		{
			m_restore_pos_cmdline = false;
			int saved_pos = U::GetFileSelectedPos(m_doc->m_filename);
			GoTo(saved_pos);
			m_view.SetFocus();
		}
		}
	}
	if (profileIdle) g_idleProfile.commandMilliseconds += ::GetTickCount64() - commandStarted;

	// added by SeNS
	// detect page scrolling, run a background spellcheck if necessary
	const ULONGLONG spellStarted = profileIdle ? ::GetTickCount64() : 0;
	const bool spellStateDirty = (m_ui_dirty & (UiDirtySelection | UiDirtyDocument | UiDirtyView)) != UiDirtyNone;
	if ((spellStateDirty || (m_ui_dirty & UiDirtyScroll) != UiDirtyNone) && m_Speller && m_Speller->Enabled() && m_editor_view_state.Current() == BODY)
	{
		if (!m_Speller->Available())
		{
			if (spellStateDirty) UIEnable(ID_TOOLS_SPELLCHECK, false, true);
		}
		else
		{
			if (spellStateDirty) UIEnable(ID_TOOLS_SPELLCHECK, true, true);
			m_Speller->CheckScroll();
		}
	}
	else if (spellStateDirty) UIEnable(ID_TOOLS_SPELLCHECK, false, true);
	if (profileIdle) g_idleProfile.spellMilliseconds += ::GetTickCount64() - spellStarted;

	if ((m_ui_dirty & (UiDirtySelection | UiDirtyDocument | UiDirtyView)) != UiDirtyNone)
	{
	if (m_editor_view_state.Current() == BODY)
		RebuildSelectionContext();
	UpdateTableCommandState();
	}

	// update UI
	if ((m_ui_dirty & ~UiDirtyScroll) != UiDirtyNone)
	{
		if (profileIdle) ++g_idleProfile.toolbarUpdates;
		const ULONGLONG toolbarStarted = profileIdle ? ::GetTickCount64() : 0;
		UIUpdateToolBar();
		if (profileIdle) g_idleProfile.toolbarMilliseconds += ::GetTickCount64() - toolbarStarted;
	}

	// update document tree
	if (m_doc_changed)
	{
		if (profileIdle) ++g_idleProfile.treeUpdates;
		const ULONGLONG treeStarted = profileIdle ? ::GetTickCount64() : 0;
		MSHTML::IHTMLDOMNodePtr chp(m_doc->m_body.GetChangedNode());
		if ((bool)chp && m_document_tree.IsWindowVisible())
		{
			m_document_tree.UpdateDocumentStructure(m_doc->m_body.Document(), chp);
			m_document_tree.HighlightItemAtPos(m_doc->m_body.SelectionContainer());
		}
		m_doc_changed = false;
		if (profileIdle) g_idleProfile.treeMilliseconds += ::GetTickCount64() - treeStarted;
	}

	// focus some stupid control if requested
	BOOL tmp;
	switch (m_want_focus)
	{
		case IDC_ID:
			OnSelectCtl(0, ID_SELECT_ID, 0, tmp);
			break;
		case IDC_HREF:
			OnSelectCtl(0, ID_SELECT_HREF, 0, tmp);
			break;
		case IDC_IMAGE_TITLE:
			OnSelectCtl(0, ID_SELECT_IMAGE, 0, tmp);
			break;
		case IDC_SECTION:
			OnSelectCtl(0, ID_SELECT_SECTION, 0, tmp);
			break;
		case IDC_IDT:
			OnSelectCtl(0, ID_SELECT_IDT, 0, tmp);
			break;
		case IDC_STYLET:
			OnSelectCtl(0, ID_SELECT_STYLET, 0, tmp);
			break;
		case IDC_STYLE:
			OnSelectCtl(0, ID_SELECT_STYLE, 0, tmp);
			break;
		case IDC_COLSPAN:
			OnSelectCtl(0, ID_SELECT_COLSPAN, 0, tmp);
			break;
		case IDC_ROWSPAN:
			OnSelectCtl(0, ID_SELECT_ROWSPAN, 0, tmp);
			break;
		case IDC_ALIGNTR:
			OnSelectCtl(0, ID_SELECT_ALIGNTR, 0, tmp);
			break;
		case IDC_ALIGN:
			OnSelectCtl(0, ID_SELECT_ALIGN, 0, tmp);
			break;
		case IDC_VALIGN:
			OnSelectCtl(0, ID_SELECT_VALIGN, 0, tmp);
			break;
	}
	m_want_focus = 0;

	// install a posted status line message
	const DWORD statusNow = ::GetTickCount();
	if (m_status_state.PromoteQueuedMessage(statusNow))
		RefreshStatusMainPane();
	if (m_status_state.ClearTransientIfExpired(statusNow))
		RefreshStatusMainPane();

	// see if we need to update title
	const ULONGLONG titleStarted = profileIdle ? ::GetTickCount64() : 0;
	if(m_need_title_update)
	{
		m_need_title_update = false;
		m_change_state = DocChanged();
		CString tt;
		if (_Settings.GetShowFullPathInWindowTitle() && m_doc->m_namevalid)
		{
			CString fullPath(U::GetFullPathName(m_doc->m_filename));
			CClientDC dc(m_hWnd);
			CRect clientRect;
			GetClientRect(&clientRect);
			const int maxPathWidth = max(160, clientRect.Width() - 240);

			SIZE pathSize = {};
			::GetTextExtentPoint32W(dc, fullPath, fullPath.GetLength(), &pathSize);
			if (pathSize.cx <= maxPathWidth)
			{
				tt = fullPath;
			}
			else
			{
				CString root;
				if (fullPath.GetLength() >= 3 && fullPath[1] == L':' && fullPath[2] == L'\\')
					root = fullPath.Left(3);
				else if (fullPath.Left(2) == L"\\\\")
				{
					const int serverEnd = fullPath.Find(L'\\', 2);
					const int shareEnd = serverEnd >= 0 ? fullPath.Find(L'\\', serverEnd + 1) : -1;
					if (shareEnd >= 0)
						root = fullPath.Left(shareEnd + 1);
				}

				CString fileName(U::GetFileTitle(fullPath));
				tt = root + L"...\\" + fileName;
				::GetTextExtentPoint32W(dc, tt, tt.GetLength(), &pathSize);
				while (pathSize.cx > maxPathWidth && fileName.GetLength() > 1)
				{
					fileName = fileName.Mid(1);
					tt = L"..." + fileName;
					::GetTextExtentPoint32W(dc, tt, tt.GetLength(), &pathSize);
				}
			}
		}
		else
			tt = U::GetFileTitle(m_doc->m_filename);
		if (m_document_session.Location().IsArchive())
		{
			const CString entryName(U::GetFileTitle(m_document_session.Location().entryPath));
			const CString containerName(U::GetFileTitle(m_document_session.Location().storagePath));
			tt = entryName + L" :: " + containerName;
		}
		tt += m_change_state ? L" +" : L" -";
		CString title(tt + L" FB Editor Next");
		title.AppendFormat(L" (%s)", FbeBuild::Architecture);
		if (StartupTrace::Enabled())
			title += GetDiagnosticTraceText(L"fbe.trace.title_suffix", L" [Диагностика]");
		if(g_hasPreviousDiagnosticCrash) title += FbeLoadRuntimeStringByKey(L"fbe.diagnostics.crash_notice",L" [New crash report: Help > Diagnostics]");
		SetWindowText(title);
	}
	if (profileIdle) g_idleProfile.titleMilliseconds += ::GetTickCount64() - titleStarted;

	m_ui_dirty = UiDirtyNone;
	if (profileIdle) g_idleProfile.Finish(idleStarted);
	return FALSE;
}


void CMainFrame::AddTbButton(HWND hWnd, const TCHAR *text, int idCommand, BYTE state, const CString& scriptPath, HICON icon, HBITMAP bitmap)
{
	CToolBarCtrl tb = hWnd;
	int width = 0, height = 0;
	const HIMAGELIST images = tb.GetImageList();
	const int iImage = images != NULL && ::ImageList_GetIconSize(images, &width, &height)
		? ToolbarFactory::AddScriptToolbarImage(images, scriptPath, icon, bitmap, width) : -1;
	const BYTE style = BTNS_BUTTON | BTNS_AUTOSIZE;
	if(iImage < 0)
	{
		TBBUTTON button = {}; button.iBitmap = I_IMAGENONE; button.idCommand = idCommand;
		button.fsState = state; button.fsStyle = style;
		AddToolbarButton(tb, button, text);
		return;
	}
	tb.AddButton(idCommand, style, state, iImage, text, 0);
	// custom added command
	int idx = tb.CommandToIndex(idCommand);
	if(idx >= 0)
	{
		TBBUTTON tbButton = {};
		tb.GetButton(idx, &tbButton);
		AddToolbarButton(tb,tbButton, text);
		// move button to unassigned
		tb.DeleteButton(idx);
	}
	tb.AutoSize();
}

void CMainFrame::ShowCommandToolbarCustomizeDialog()
{
	if(!::IsWindow(m_CmdToolbar)) return;
	TBBUTTONS catalog, defaults;
	if(!GetAvailableButtons(m_CmdToolbar, catalog) || !GetDefaultButtons(m_CmdToolbar, defaults)) return;
	std::vector<ScriptsToolbarCommand> commands;
	for(int index = 0; index < catalog.GetSize(); ++index)
	{
		const TBBUTTON& button = catalog[index];
		if(button.idCommand == 0 || (button.fsStyle & TBSTYLE_SEP)) continue;
		CString text;
		if(!GetButtonText(button, text)) continue;
		const CString localized = GetRuntimeToolbarToolTipText(button.idCommand);
		if(!localized.IsEmpty()) text = localized;
		ScriptsToolbarCommand command = {}; command.command = button.idCommand; command.name = StripMenuMnemonics(text); command.button = button;
		commands.push_back(command);
	}
	std::sort(commands.begin(), commands.end(), [](const ScriptsToolbarCommand& left, const ScriptsToolbarCommand& right) {
		return left.name.CompareNoCase(right.name) < 0;
	});
	ScriptsToolbarTarget target = {}; target.id = L"commands-main"; target.name = FbeLoadRuntimeStringByKey(L"fbe.toolbar_customize.main", L"Toolbar"); target.toolbar = m_CmdToolbar;
	if(!ToolbarLayoutAdapter::Capture(m_CmdToolbar, target.items)) return;
	std::vector<ScriptsToolbarTarget> panels(1, target);
	CScriptsToolbarCustomizeDlg dialog(m_CmdToolbar, commands, defaults, _Settings, panels,
		[this](const CString&, const std::vector<PortableToolbarItem>& items) { return UpdateCommandToolbarItems(items); }, false,
		FbeLoadRuntimeStringByKey(L"fbe.toolbar_customize.caption", L"Customize toolbar"));
	dialog.DoModal(m_hWnd);
}

bool CMainFrame::UpdateCommandToolbarItems(const std::vector<PortableToolbarItem>& items)
{
	PortableToolbarLayout layout;
	if(!FbeScripts::ScriptToolbarPersistence::Load(layout))
	{
		layout.commandToolbarPresent = true; layout.scriptsToolbarPresent = true;
		if(!ToolbarLayoutAdapter::Capture(m_ScriptsToolbar, layout.scripts)) return false;
		for(size_t index = 0; index < m_scriptToolbars.Items().size(); ++index)
			layout.scriptToolbars.push_back(m_scriptToolbars.Items()[index].definition);
	}
	layout.commandToolbarPresent = true;
	layout.commands = items;
	if(!FbeScripts::ScriptToolbarPersistence::Save(layout)) return false;
	if(DeploymentContext::RegistryPersistenceAllowed())
		m_CmdToolbar.SaveState(HKEY_CURRENT_USER, _Settings.GetKeyPath() + L"\\Toolbars", L"CommandToolbar");
	return true;
}
void CMainFrame::ShowScriptsToolbarCustomizeDialog(HWND selectedToolbar)
{
	if(!::IsWindow(m_ScriptsToolbar)) return;
	TBBUTTONS catalog, defaults;
	if(!GetAvailableButtons(m_ScriptsToolbar, catalog) || !GetDefaultButtons(m_ScriptsToolbar, defaults)) return;
	std::vector<ScriptsToolbarCommand> commands;
	auto addCommand = [&](int command, const CString& name, const CString& relativePath) {
		for(size_t existing = 0; existing < commands.size(); ++existing)
			if(commands[existing].command == command) {
				if(!relativePath.IsEmpty()) commands[existing].relativePath = relativePath;
				return;
			}
		ScriptsToolbarCommand item = {}; item.command = command; item.name = name; item.relativePath = relativePath;
		item.button.iBitmap = I_IMAGENONE; item.button.idCommand = command;
		item.button.fsState = TBSTATE_ENABLED; item.button.fsStyle = BTNS_BUTTON | BTNS_AUTOSIZE;
		for(int index = 0; index < catalog.GetSize(); ++index)
			if(catalog[index].idCommand == command) { item.button = catalog[index]; break; }
		commands.push_back(item);
	};
	for(int index = 0; index < catalog.GetSize(); ++index) {
		if(catalog[index].idCommand == 0 || (catalog[index].fsStyle & TBSTYLE_SEP)) continue;
		CString text;
		if(catalog[index].idCommand == ID_LAST_SCRIPT)
			text = FbeLoadRuntimeStringByKey(L"fbe.hotkey.scripts.last_script", L"Last script");
		else if(!GetButtonText(catalog[index], text)) continue;
		addCommand(catalog[index].idCommand, StripMenuMnemonics(text), CString());
	}
	for(int index = 0; index < m_scripts.Menu().Count(); ++index) {
		const ScriptDescriptor& script = m_scripts.Menu().Item(index);
		if(!script.isFolder && script.commandId > 0)
			addCommand(ID_SCRIPT_BASE + script.commandId, script.name, script.relativePath);
	}
	std::sort(commands.begin(), commands.end(), [](const ScriptsToolbarCommand& left, const ScriptsToolbarCommand& right) {
		return left.name.CompareNoCase(right.name) < 0;
	});
	std::vector<ScriptsToolbarTarget> panels;
	for(size_t index = 0; index < m_scriptToolbars.Items().size(); ++index) {
		const ScriptToolbarRuntime& runtime = m_scriptToolbars.Items()[index];
		ScriptsToolbarTarget target = {}; target.id = runtime.definition.id; target.name = runtime.definition.name; target.toolbar = runtime.window; target.items = runtime.definition.items;
		for(auto& item : target.items) m_scripts.DescribeAssignment(item);
		if(target.items.empty() && runtime.window != NULL && !ToolbarLayoutAdapter::Capture(runtime.window, target.items)) return;
		for(size_t itemIndex = 0; itemIndex < target.items.size(); ++itemIndex) if(!target.items[itemIndex].separator && !target.items[itemIndex].scriptUid.IsEmpty())
			for(int scriptIndex = 0; scriptIndex < m_scripts.Menu().Count(); ++scriptIndex) { const ScriptDescriptor& script = m_scripts.Menu().Item(scriptIndex); if(!script.isFolder && script.uid == target.items[itemIndex].scriptUid && script.commandId > 0) { target.items[itemIndex].command = ID_SCRIPT_BASE + script.commandId; break; } }
		panels.push_back(target);
	}
	const HWND selected = selectedToolbar != NULL && FindScriptToolbarRuntime(selectedToolbar) != NULL ? selectedToolbar : static_cast<HWND>(m_ScriptsToolbar);
	CScriptsToolbarCustomizeDlg dialog(selected, commands, defaults, _Settings, panels, [this](const CString& id, const std::vector<PortableToolbarItem>& items) { return UpdateScriptToolbarItems(id, items); }, true, FbeLoadRuntimeStringByKey(L"fbe.scripts_toolbar_customize.caption", L"Customize scripts toolbar"));
	dialog.DoModal(m_hWnd);
}

void CMainFrame::ShowScriptToolbarManagerDialog()
{
	m_scriptToolbarManager.Collection().Items().clear();
	for(size_t index = 0; index < m_scriptToolbars.Items().size(); ++index) m_scriptToolbarManager.Collection().Items().push_back(m_scriptToolbars.Items()[index].definition);
	CScriptToolbarManagerDlg dialog(m_scriptToolbarManager, [this](const std::vector<ScriptToolbarDefinition>& previous, const std::vector<ScriptToolbarDefinition>& current) {
		return ApplyScriptToolbarDefinitions(previous, current);
	});
	dialog.DoModal(m_hWnd);
}

bool CMainFrame::ApplyScriptToolbarDefinitions(const std::vector<ScriptToolbarDefinition>& previous, const std::vector<ScriptToolbarDefinition>& current)
{
	PortableToolbarStore::Snapshot snapshot;
	if(!PortableToolbarStore::CaptureSnapshot(snapshot)) {
		StartupTrace::Error(L"toolbar", L"TB240", L"script toolbar layout snapshot capture failed");
		return false;
	}
	PortableToolbarLayout before; const bool hadPersistentState = FbeScripts::ScriptToolbarPersistence::Load(before);
	const bool hadPersistedMainDefinition = hadPersistentState && before.scriptsToolbarPresent;
	PortableToolbarLayout layout = before;
	layout.scriptToolbars = current; layout.scriptsToolbarPresent = true;
	if(!FbeScripts::ScriptToolbarPersistence::Save(layout)) {
		StartupTrace::Error(L"toolbar", L"TB241", L"script toolbar layout save failed");
		return false;
	}
	const ULONGLONG started = ::GetTickCount64();
	if(ApplyScriptToolbarRuntimeDelta(previous, current))
	{
		RefreshNavigationScriptToolbarTargets();
		CString message; message.Format(L"script toolbar runtime delta succeeded in %llu ms", ::GetTickCount64() - started);
		StartupTrace::Event(L"plugin", L"P104", message);
		return true;
	}
	// The snapshot is restored even when the reverse delta will need the full
	// fallback: runtime recovery must never decide the persistent state.
	const bool persistenceRestored = PortableToolbarStore::RestoreSnapshot(snapshot);
	const bool runtimeRestored = ApplyScriptToolbarRuntimeDelta(current, previous);
	if(!runtimeRestored) InitializeScriptsFromDefinitions(previous, hadPersistedMainDefinition);
	StartupTrace::Error(L"toolbar", L"TB242", L"script toolbar runtime delta failed and was rolled back");
	CString message; message.Format(L"script toolbar runtime delta rolled back in %llu ms", ::GetTickCount64() - started);
	StartupTrace::Event(L"plugin", L"P105", message);
	if(!persistenceRestored) StartupTrace::Event(L"plugin", L"P105", L"script toolbar persistence rollback failed; runtime restored from memory");
	return false;
}

namespace
{
bool SameScriptToolbarItems(const std::vector<PortableToolbarItem>& left, const std::vector<PortableToolbarItem>& right)
{
	if(left.size() != right.size()) return false;
	for(size_t index = 0; index < left.size(); ++index)
		if(left[index].separator != right[index].separator || left[index].command != right[index].command || left[index].width != right[index].width || left[index].scriptUid != right[index].scriptUid || left[index].relativePath != right[index].relativePath) return false;
	return true;
}

const ScriptToolbarDefinition* FindScriptToolbarDefinition(const std::vector<ScriptToolbarDefinition>& definitions, const CString& id)
{
	for(size_t index = 0; index < definitions.size(); ++index) if(definitions[index].id == id) return &definitions[index];
	return NULL;
}
}

bool CMainFrame::ApplyScriptToolbarRuntimeDelta(const std::vector<ScriptToolbarDefinition>& previous, const std::vector<ScriptToolbarDefinition>& current)
{
	for(size_t index = m_scriptToolbars.Items().size(); index > 0; --index)
	{
		ScriptToolbarRuntime& runtime = m_scriptToolbars.Items()[index - 1];
		if(runtime.definition.id != L"scripts-main" && FindScriptToolbarDefinition(current, runtime.definition.id) == NULL)
		{
			DestroyScriptToolbarRuntime(runtime);
			m_scriptToolbars.Remove(runtime.definition.id);
		}
	}
	m_scriptToolbars.Reorder(current);
	for(size_t index = 0; index < m_scriptToolbars.Items().size(); ++index)
	{
		ScriptToolbarRuntime& runtime = m_scriptToolbars.Items()[index];
		const ScriptToolbarDefinition* old = FindScriptToolbarDefinition(previous, runtime.definition.id);
		if(runtime.definition.id == L"scripts-main")
		{
			if(runtime.window == NULL) runtime.window = m_ScriptsToolbar;
			if(old == NULL || old->visible != runtime.definition.visible)
				if(!SetScriptToolbarRuntimeVisible(runtime, runtime.definition.visible)) return false;
			if(old == NULL || !SameScriptToolbarItems(old->items, runtime.definition.items))
				if(!PopulateScriptToolbarRuntime(runtime)) return false;
			continue;
		}
		if(!runtime.definition.visible)
		{
			if(runtime.window != NULL) DestroyScriptToolbarRuntime(runtime);
			continue;
		}
		if(runtime.window == NULL)
		{
			if(!CreateScriptToolbarRuntime(runtime)) return false;
			continue;
		}
		if(old == NULL || !SameScriptToolbarItems(old->items, runtime.definition.items))
			if(!PopulateScriptToolbarRuntime(runtime)) return false;
	}
	const bool bandOrderChanged = previous.size() != current.size() ||
		!std::equal(previous.begin(), previous.end(), current.begin(), [](const auto& left, const auto& right) {
			return left.id == right.id && left.visible == right.visible;
		});
	if(bandOrderChanged && !ReorderScriptToolbarRuntimeBands(current)) return false;
	RefreshScriptToolbarViewMenu();
	if(::IsWindow(m_rebar)) { m_rebar.SendMessage(WM_SIZE); UpdateLayout(); }
	return true;
}

bool CMainFrame::UpdateScriptToolbarItems(const CString& id, const std::vector<PortableToolbarItem>& items)
{
	PortableToolbarLayout layout;
	if(!FbeScripts::ScriptToolbarPersistence::Load(layout)) {
		layout.commandToolbarPresent = true; layout.scriptsToolbarPresent = true;
		if(!ToolbarLayoutAdapter::Capture(m_CmdToolbar, layout.commands)) return false;
		for(size_t index = 0; index < m_scriptToolbars.Items().size(); ++index) layout.scriptToolbars.push_back(m_scriptToolbars.Items()[index].definition);
	}
	std::vector<PortableToolbarItem> persisted = items;
	for(size_t itemIndex = 0; itemIndex < persisted.size(); ++itemIndex) if(!persisted[itemIndex].separator && persisted[itemIndex].command >= ID_SCRIPT_BASE + 1 && persisted[itemIndex].command <= ID_SCRIPT_BASE + SCRIPT_COMMAND_COUNT)
		for(int scriptIndex = 0; scriptIndex < m_scripts.Menu().Count(); ++scriptIndex) { const ScriptDescriptor& script = m_scripts.Menu().Item(scriptIndex); if(!script.isFolder && script.commandId == persisted[itemIndex].command - ID_SCRIPT_BASE) { persisted[itemIndex].command = 0; persisted[itemIndex].scriptUid = script.uid; persisted[itemIndex].relativePath = script.relativePath; persisted[itemIndex].scriptName = script.name; break; } }
	bool found = false;
	for(size_t index = 0; index < layout.scriptToolbars.size(); ++index) if(layout.scriptToolbars[index].id == id) { layout.scriptToolbars[index].items = persisted; if(id == L"scripts-main") layout.scripts = persisted; found = true; break; }
	if(!found) return false;
	if(!FbeScripts::ScriptToolbarPersistence::Save(layout)) return false;
	if(ScriptToolbarRuntime* runtime = m_scriptToolbars.Find(id)) runtime->definition.items = persisted;
	return true;
}

bool CMainFrame::AddScriptToToolbar(const CString& scriptUid, const CString& toolbarId)
{
	return AddScriptsToToolbar(std::vector<CString>(1, scriptUid), toolbarId);
}

bool CMainFrame::AddScriptsToToolbar(const std::vector<CString>& scriptUids, const CString& toolbarId, int insertBefore)
{
	if(scriptUids.empty()) return false;
	std::vector<const ScriptDescriptor*> scripts;
	for(size_t uid = 0; uid < scriptUids.size(); ++uid)
	{
		if(scriptUids[uid].IsEmpty()) return false;
		bool duplicate = false;
		for(size_t previous = 0; previous < scripts.size(); ++previous)
			if(scripts[previous]->uid == scriptUids[uid]) { duplicate = true; break; }
		if(duplicate) continue;
		const ScriptDescriptor* script = NULL;
		for(int index = 0; index < m_scripts.Menu().Count(); ++index)
			if(!m_scripts.Menu().Item(index).isFolder && m_scripts.Menu().Item(index).uid == scriptUids[uid]) { script = &m_scripts.Menu().Item(index); break; }
		if(script == NULL) return false;
		scripts.push_back(script);
	}
	std::vector<ScriptToolbarDefinition> previous, current;
	for(size_t index = 0; index < m_scriptToolbars.Items().size(); ++index) previous.push_back(m_scriptToolbars.Items()[index].definition);
	current = previous;
	for(size_t index = 0; index < current.size(); ++index)
		if(current[index].id == toolbarId)
		{
			bool changed = false;
			size_t insertion = insertBefore < 0 ? current[index].items.size() : static_cast<size_t>(insertBefore);
			if(insertion > current[index].items.size()) return false;
			for(size_t scriptIndex = 0; scriptIndex < scripts.size(); ++scriptIndex)
			{
				const ScriptDescriptor& script = *scripts[scriptIndex];
				bool present = false;
				for(size_t item = 0; item < current[index].items.size(); ++item)
					if(!current[index].items[item].separator &&
						(current[index].items[item].scriptUid == script.uid ||
						(!current[index].items[item].relativePath.IsEmpty() && current[index].items[item].relativePath.CompareNoCase(script.relativePath) == 0)))
						{ present = true; break; }
				if(present) continue;
				PortableToolbarItem item = {}; item.separator = false; item.command = 0; item.width = 0; item.relativePath = script.relativePath; item.scriptUid = script.uid; item.scriptName = script.name;
				current[index].items.insert(current[index].items.begin() + insertion, item);
				++insertion;
				changed = true;
			}
			return !changed || ApplyScriptToolbarDefinitions(previous, current);
		}
	return false;
}

void CMainFrame::HandleScriptTreeDrag(int phase, POINT screen, const std::vector<CString>& uids)
{
	if(phase == 0 && m_scriptTreeEmptyMarker != NULL && ::IsWindow(m_scriptTreeEmptyMarker))
	{
		const HWND parent = ::GetParent(m_scriptTreeEmptyMarker);
		for(const auto& runtime : m_scriptToolbars.Items())
		{
			RECT bounds = {};
			if(runtime.window == parent && runtime.definition.visible && ::IsWindowVisible(parent) &&
				::GetWindowRect(parent, &bounds) && ::PtInRect(&bounds, screen) &&
				::SendMessage(parent, TB_BUTTONCOUNT, 0, 0) == 0 && runtime.definition.items.empty())
			{
				::SetCursor(::LoadCursor(NULL, IDC_ARROW));
				return;
			}
		}
	}
	if(m_scriptTreeEmptyMarker != NULL && ::IsWindow(m_scriptTreeEmptyMarker)) ::DestroyWindow(m_scriptTreeEmptyMarker);
	m_scriptTreeEmptyMarker = NULL;
	if(m_scriptTreeDragMarker != NULL && ::IsWindow(m_scriptTreeDragMarker))
	{
		TBINSERTMARK clear = {}; clear.iButton = -1;
		::SendMessage(m_scriptTreeDragMarker, TB_SETINSERTMARK, 0, reinterpret_cast<LPARAM>(&clear));
	}
	m_scriptTreeDragMarker = NULL;
	if(phase == 2) return;
	for(const auto& runtime : m_scriptToolbars.Items())
	{
		if(!runtime.definition.visible || !::IsWindow(runtime.window) || !::IsWindowVisible(runtime.window)) continue;
		RECT bounds = {};
		if(!::GetWindowRect(runtime.window, &bounds) || !::PtInRect(&bounds, screen)) continue;
		const int count = static_cast<int>(::SendMessage(runtime.window, TB_BUTTONCOUNT, 0, 0));
		if(count < 0 || static_cast<size_t>(count) != runtime.definition.items.size()) return;
		POINT point = screen; ::ScreenToClient(runtime.window, &point);
		int insertion = count;
		for(int index = 0; index < count; ++index)
		{
			RECT button = {};
			if(!::SendMessage(runtime.window, TB_GETITEMRECT, index, reinterpret_cast<LPARAM>(&button))) return;
			if(point.x < (button.left + button.right) / 2) { insertion = index; break; }
		}
		if(phase == 1) { AddScriptsToToolbar(uids, runtime.definition.id, insertion); return; }
		if(count > 0)
		{
			TBINSERTMARK mark = {}; mark.iButton = insertion == count ? count - 1 : insertion;
			mark.dwFlags = insertion == count ? TBIMHT_AFTER : 0;
			::SendMessage(runtime.window, TB_SETINSERTMARK, 0, reinterpret_cast<LPARAM>(&mark));
			m_scriptTreeDragMarker = runtime.window;
		}
		else
		{
			RECT client = {}; ::GetClientRect(runtime.window, &client);
			const int width = (std::max)(2, UiMetrics::ScaleForDpi(2, UiMetrics::DpiForWindow(runtime.window)));
			m_scriptTreeEmptyMarker = ::CreateWindowEx(WS_EX_TRANSPARENT | WS_EX_NOACTIVATE, L"STATIC", NULL,
				WS_CHILD | WS_VISIBLE | SS_ETCHEDVERT, 0, 0, width, client.bottom - client.top, runtime.window, NULL, _Module.GetModuleInstance(), NULL);
		}
		::SetCursor(::LoadCursor(NULL, IDC_ARROW));
		return;
	}
	if(phase == 0) ::SetCursor(::LoadCursor(NULL, IDC_NO));
}

void CMainFrame::RefreshNavigationScriptTree()
{
	std::vector<ScriptTreeToolbarTarget> toolbars;
	std::vector<ScriptTreeVisual> visuals;
	for(size_t index = 0; index < m_scriptToolbars.Items().size(); ++index) {
		ScriptTreeToolbarTarget target; target.id = m_scriptToolbars.Items()[index].definition.id; target.name = m_scriptToolbars.Items()[index].definition.name; toolbars.push_back(target);
	}
	for(int index = 0; index < m_scripts.Menu().Count(); ++index) { ScriptTreeVisual visual; visual.icon = m_scripts.Menu().VisualAt(index).icon; visual.bitmap = m_scripts.Menu().VisualAt(index).bitmap; visuals.push_back(visual); }
	m_document_tree.SetScriptCatalog(m_scripts.Menu().Items(), visuals, toolbars,
		[this](const std::vector<CString>& uids, const CString& id) { return AddScriptsToToolbar(uids, id); },
		[this](const CString& path) { const int slash = path.ReverseFind(L'\\'); if(slash >= 0) ::ShellExecute(m_hWnd, L"open", path.Left(slash), NULL, NULL, SW_SHOWNORMAL); },
		[this](UINT commandId) { BOOL handled = FALSE; OnToolsScript(0, static_cast<WORD>(ID_SCRIPT_BASE + commandId), NULL, handled); });
	m_document_tree.m_tree.m_tree.SetScriptCardHandler([this](const CString& uid) { ShowScriptCard(uid); });
	m_document_tree.m_tree.m_tree.SetScriptDragHandler([this](int phase, POINT point, const std::vector<CString>& uids) { HandleScriptTreeDrag(phase, point, uids); });
}

void CMainFrame::ShowScriptCard(const CString& uid)
{
	for(int index = 0; index < m_scripts.Menu().Count(); ++index)
	{
		const ScriptDescriptor& script = m_scripts.Menu().Item(index);
		if(script.isFolder || script.uid != uid) continue;
		CString resourceRoot = _Settings.GetScriptsFolder();
		resourceRoot.TrimRight(L"\\/");
		const int separator = resourceRoot.ReverseFind(L'\\');
		if(separator >= 0) resourceRoot = resourceRoot.Left(separator);
		m_script_card_window.ShowScript(m_hWnd, script, resourceRoot, [this](const CString& currentUid) {
			for(int current = 0; current < m_scripts.Menu().Count(); ++current)
			{
				const ScriptDescriptor& item = m_scripts.Menu().Item(current);
				if(!item.isFolder && item.uid == currentUid && item.commandId > 0)
				{
					BOOL handled = FALSE;
					OnToolsScript(0, static_cast<WORD>(ID_SCRIPT_BASE + item.commandId), NULL, handled);
					return;
				}
			}
		});
		return;
	}
}

void CMainFrame::RefreshNavigationScriptToolbarTargets()
{
	std::vector<ScriptTreeToolbarTarget> toolbars;
	for(size_t index = 0; index < m_scriptToolbars.Items().size(); ++index) {
		ScriptTreeToolbarTarget target; target.id = m_scriptToolbars.Items()[index].definition.id; target.name = m_scriptToolbars.Items()[index].definition.name; toolbars.push_back(target);
	}
	m_document_tree.SetScriptToolbarTargets(toolbars);
}

void CMainFrame::RefreshScriptToolbarViewMenu()
{
	HMENU view = ::GetSubMenu(m_MenuBar.GetMenu(), 2);
	if(view == NULL) return;
	for(int index = ::GetMenuItemCount(view) - 1; index >= 0; --index)
	{
		const UINT command = ::GetMenuItemID(view, index);
		if(command >= ID_VIEW_SCRIPT_TOOLBAR_DYNAMIC_FIRST && command <= ID_VIEW_SCRIPT_TOOLBAR_DYNAMIC_LAST)
			::RemoveMenu(view, index, MF_BYPOSITION);
	}
	m_scriptToolbarMenuIds.clear();
	int insertion = ::GetMenuItemCount(view);
	for(int index = 0; index < ::GetMenuItemCount(view); ++index)
		if(::GetMenuItemID(view, index) == ID_VIEW_SCRIPT_TOOLBARS_MANAGE) { insertion = index; break; }
	for(size_t index = 0; index < m_scriptToolbars.Items().size(); ++index)
	{
		const ScriptToolbarDefinition& definition = m_scriptToolbars.Items()[index].definition;
		if(definition.id == L"scripts-main") continue;
		const UINT command = ID_VIEW_SCRIPT_TOOLBAR_DYNAMIC_FIRST + static_cast<UINT>(m_scriptToolbarMenuIds.size());
		if(command > ID_VIEW_SCRIPT_TOOLBAR_DYNAMIC_LAST) break;
		::InsertMenu(view, insertion++, MF_BYPOSITION | MF_STRING | (definition.visible ? MF_CHECKED : MF_UNCHECKED), command, definition.name);
		m_scriptToolbarMenuIds.push_back(definition.id);
	}
}

LRESULT CMainFrame::OnViewScriptToolbarToggle(WORD, WORD command, HWND, BOOL&)
{
	const size_t index = static_cast<size_t>(command - ID_VIEW_SCRIPT_TOOLBAR_DYNAMIC_FIRST);
	if(index >= m_scriptToolbarMenuIds.size()) return 0;
	std::vector<ScriptToolbarDefinition> previous, current;
	for(size_t runtime = 0; runtime < m_scriptToolbars.Items().size(); ++runtime)
		previous.push_back(m_scriptToolbars.Items()[runtime].definition);
	current = previous;
	for(size_t definition = 0; definition < current.size(); ++definition)
		if(current[definition].id == m_scriptToolbarMenuIds[index]) { current[definition].visible = !current[definition].visible; break; }
	ApplyScriptToolbarDefinitions(previous, current);
	return 0;
}

LRESULT CMainFrame::OnToolbarDoubleClick(int, LPNMHDR hdr, BOOL& bHandled)
{
	if(hdr == NULL) { bHandled = FALSE; return 0; }
	if(hdr->hwndFrom == m_CmdToolbar) ShowCommandToolbarCustomizeDialog();
	else if(hdr->hwndFrom == m_ScriptsToolbar || FindScriptToolbarRuntime(hdr->hwndFrom) != NULL) ShowScriptsToolbarCustomizeDialog(hdr->hwndFrom);
	else { bHandled = FALSE; return 0; }
	bHandled = TRUE;
	return 0;
}

bool CMainFrame::BeginToolbarQuickCustomize(HWND toolbar, POINT point)
{
	if(toolbar != m_CmdToolbar && toolbar != m_ScriptsToolbar && FindScriptToolbarRuntime(toolbar) == NULL) return false;
	const int source = static_cast<int>(::SendMessage(toolbar, TB_HITTEST, 0, reinterpret_cast<LPARAM>(&point)));
	if(source < 0) return false;
	CToolBarCtrl control = toolbar;
	TBBUTTON button = {};
	if(!control.GetButton(source, &button)) return false;
	m_quickToolbarWindow = toolbar;
	m_quickToolbarSourceIndex = source;
	m_quickToolbarStart = point;
	m_quickToolbarSourceSeparator = (button.fsStyle & TBSTYLE_SEP) != 0;
	m_quickToolbarDragging = false;
	::SetCapture(toolbar);
	return true;
}

void CMainFrame::TrackToolbarQuickCustomize(HWND toolbar, POINT point)
{
	if(toolbar != m_quickToolbarWindow) return;
	int horizontal = point.x - m_quickToolbarStart.x;
	int vertical = point.y - m_quickToolbarStart.y;
	if(horizontal < 0) horizontal = -horizontal;
	if(vertical < 0) vertical = -vertical;
	if(horizontal >= ::GetSystemMetrics(SM_CXDRAG) || vertical >= ::GetSystemMetrics(SM_CYDRAG))
		m_quickToolbarDragging = true;
	if(!m_quickToolbarDragging || m_quickToolbarSourceSeparator) return;
	RECT bounds = {}; ::GetClientRect(toolbar, &bounds);
	TBINSERTMARK mark = {}; mark.iButton = -1;
	const int count = static_cast<int>(::SendMessage(toolbar, TB_BUTTONCOUNT, 0, 0));
	if(::PtInRect(&bounds, point) && count > 0) {
		const int target = static_cast<int>(::SendMessage(toolbar, TB_HITTEST, 0, reinterpret_cast<LPARAM>(&point)));
		if(target < 0) { mark.iButton = count - 1; mark.dwFlags = TBIMHT_AFTER; }
		else {
			RECT targetRect = {};
			if(::SendMessage(toolbar, TB_GETITEMRECT, target, reinterpret_cast<LPARAM>(&targetRect))) {
				const int midpoint = targetRect.left + (targetRect.right - targetRect.left) / 2;
				mark.iButton = target;
				if(point.x > midpoint || (point.x == midpoint && target > m_quickToolbarSourceIndex)) mark.dwFlags = TBIMHT_AFTER;
			}
		}
	}
	::SendMessage(toolbar, TB_SETINSERTMARK, 0, reinterpret_cast<LPARAM>(&mark));
}

void CMainFrame::CancelToolbarQuickCustomize(HWND toolbar)
{
	if(toolbar != NULL && toolbar != m_quickToolbarWindow) return;
	if(::IsWindow(m_quickToolbarWindow)) {
		TBINSERTMARK clear = {}; clear.iButton = -1;
		::SendMessage(m_quickToolbarWindow, TB_SETINSERTMARK, 0, reinterpret_cast<LPARAM>(&clear));
	}
	m_quickToolbarWindow = NULL;
	m_quickToolbarSourceIndex = -1;
	m_quickToolbarSourceSeparator = false;
	m_quickToolbarDragging = false;
}

bool CMainFrame::ApplyToolbarQuickCustomizeItems(HWND toolbar, const std::vector<PortableToolbarItem>& items)
{
	TBBUTTONS available;
	if(!GetAvailableButtons(toolbar, available)) return false;
	std::vector<TBBUTTON> catalog(available.GetSize());
	for(int index = 0; index < available.GetSize(); ++index) catalog[index] = available[index];
	std::vector<PortableToolbarItem> previous;
	if(!ToolbarLayoutAdapter::Capture(toolbar, previous)) return false;
	if(!ToolbarLayoutAdapter::Apply(toolbar, items, catalog)) return false;
	bool persisted = false;
	if(toolbar == m_CmdToolbar)
		persisted = UpdateCommandToolbarItems(items);
	else if(ScriptToolbarRuntime* runtime = FindScriptToolbarRuntime(toolbar))
		persisted = UpdateScriptToolbarItems(runtime->definition.id, items);
	if(!persisted && !ToolbarLayoutAdapter::Apply(toolbar, previous, catalog))
		StartupTrace::Error(L"toolbar", L"TB234", L"toolbar quick-customization rollback failed");
	return persisted;
}

bool CMainFrame::BeginScriptToolbarAltRemove(HWND toolbar, POINT point)
{
	if(FindScriptToolbarRuntime(toolbar) == NULL || m_altRemoveToolbar != NULL || m_quickToolbarWindow != NULL) return false;
	const int index = static_cast<int>(::SendMessage(toolbar, TB_HITTEST, 0, reinterpret_cast<LPARAM>(&point)));
	TBBUTTON button = {};
	if(index < 0 || !::SendMessage(toolbar, TB_GETBUTTON, index, reinterpret_cast<LPARAM>(&button)) ||
		(button.fsStyle & TBSTYLE_SEP) != 0 || button.idCommand == 0) return false;
	m_altRemoveToolbar = toolbar; m_altRemoveIndex = index; m_altRemoveCommand = button.idCommand;
	m_altRemoveStart = point; m_altRemoveDragging = false; m_altRemoveImage = false;
	::SetCapture(toolbar);
	if(::GetCapture() != toolbar) { CancelScriptToolbarAltRemove(); return false; }
	return true;
}

void CMainFrame::TrackScriptToolbarAltRemove(HWND toolbar, POINT point)
{
	if(toolbar != m_altRemoveToolbar) return;
	if(!m_altRemoveDragging && (abs(point.x - m_altRemoveStart.x) >= ::GetSystemMetrics(SM_CXDRAG) ||
		abs(point.y - m_altRemoveStart.y) >= ::GetSystemMetrics(SM_CYDRAG))) {
		m_altRemoveDragging = true;
		TBBUTTON button = {};
		HIMAGELIST images = reinterpret_cast<HIMAGELIST>(::SendMessage(toolbar, TB_GETIMAGELIST, 0, 0));
		const int offset = UiMetrics::ScaleForDpi(4, UiMetrics::DpiForWindow(toolbar));
		if(images != NULL && ::SendMessage(toolbar, TB_GETBUTTON, m_altRemoveIndex, reinterpret_cast<LPARAM>(&button)) &&
			button.iBitmap >= 0 && button.iBitmap < ::ImageList_GetImageCount(images) && ::ImageList_BeginDrag(images, button.iBitmap, -offset, -offset)) {
			POINT screen = point; ::ClientToScreen(toolbar, &screen);
			m_altRemoveImage = ::ImageList_DragEnter(NULL, screen.x, screen.y) != FALSE;
			if(!m_altRemoveImage) ::ImageList_EndDrag();
		}
	}
	if(!m_altRemoveDragging) return;
	POINT screen = point; ::ClientToScreen(toolbar, &screen);
	if(m_altRemoveImage) ::ImageList_DragMove(screen.x, screen.y);
	RECT bounds = {}; ::GetClientRect(toolbar, &bounds);
	::SetCursor(::LoadCursor(NULL, ::PtInRect(&bounds, point) ? IDC_ARROW : IDC_NO));
}

void CMainFrame::CancelScriptToolbarAltRemove(HWND toolbar)
{
	if(toolbar != NULL && toolbar != m_altRemoveToolbar) return;
	const HWND captured = m_altRemoveToolbar;
	if(m_altRemoveImage) { ::ImageList_DragLeave(NULL); ::ImageList_EndDrag(); }
	m_altRemoveToolbar = NULL; m_altRemoveIndex = -1; m_altRemoveCommand = 0;
	m_altRemoveDragging = false; m_altRemoveImage = false;
	if(captured != NULL && ::GetCapture() == captured) ::ReleaseCapture();
	::SetCursor(::LoadCursor(NULL, IDC_ARROW));
}

void CMainFrame::CompleteScriptToolbarAltRemove(HWND toolbar, POINT point)
{
	if(toolbar != m_altRemoveToolbar) return;
	const int index = m_altRemoveIndex, command = m_altRemoveCommand;
	const bool dragging = m_altRemoveDragging && (::GetKeyState(VK_MENU) & 0x8000) != 0;
	RECT bounds = {}; ::GetClientRect(toolbar, &bounds);
	const bool outside = !::PtInRect(&bounds, point);
	CancelScriptToolbarAltRemove(toolbar);
	if(!dragging || !outside) return;
	TBBUTTON button = {};
	if(!::SendMessage(toolbar, TB_GETBUTTON, index, reinterpret_cast<LPARAM>(&button)) ||
		button.idCommand != command || (button.fsStyle & TBSTYLE_SEP) != 0) return;
	const ScriptToolbarRuntime* runtime = FindScriptToolbarRuntime(toolbar);
	if(runtime == NULL) return;
	const CString toolbarId = runtime->definition.id;
	std::vector<ScriptToolbarDefinition> previous, current;
	for(const auto& panel : m_scriptToolbars.Items()) previous.push_back(panel.definition);
	current = previous;
	for(auto& panel : current) {
		if(panel.id != toolbarId) continue;
		int visible = 0, removeIndex = -1;
		for(size_t itemIndex = 0; itemIndex < panel.items.size(); ++itemIndex) {
			const PortableToolbarItem& item = panel.items[itemIndex];
			int projected = item.command;
			if(!item.separator && (!item.scriptUid.IsEmpty() || !item.relativePath.IsEmpty())) {
				projected = 0;
				for(int scriptIndex = 0; scriptIndex < m_scripts.Menu().Count(); ++scriptIndex) {
					const ScriptDescriptor& script = m_scripts.Menu().Item(scriptIndex);
					if(!script.isFolder && script.commandId > 0 &&
						((!item.scriptUid.IsEmpty() && script.uid == item.scriptUid) ||
						 (item.scriptUid.IsEmpty() && !item.relativePath.IsEmpty() && script.relativePath == item.relativePath))) {
						projected = ID_SCRIPT_BASE + script.commandId; break;
					}
				}
				if(projected == 0) continue; // Preserve missing scripts in the stored layout.
			}
			TBBUTTON actual = {};
			if(!::SendMessage(toolbar, TB_GETBUTTON, visible, reinterpret_cast<LPARAM>(&actual)) ||
				((actual.fsStyle & TBSTYLE_SEP) != 0) != item.separator || (!item.separator && actual.idCommand != projected)) return;
			if(visible == index) removeIndex = static_cast<int>(itemIndex);
			++visible;
		}
		if(visible != static_cast<int>(::SendMessage(toolbar, TB_BUTTONCOUNT, 0, 0)) || removeIndex < 0) return;
		panel.items.erase(panel.items.begin() + removeIndex);
		ApplyScriptToolbarDefinitions(previous, current);
		return;
	}
}

bool CMainFrame::CompleteToolbarQuickCustomize(HWND toolbar, POINT point)
{
	if(toolbar != m_quickToolbarWindow) return false;
	const int source = m_quickToolbarSourceIndex;
	const bool sourceSeparator = m_quickToolbarSourceSeparator;
	const bool dragging = m_quickToolbarDragging;
	CancelToolbarQuickCustomize();
	if(::GetCapture() == toolbar) ::ReleaseCapture();

	std::vector<PortableToolbarItem> items;
	if(!ToolbarLayoutAdapter::Capture(toolbar, items)) return false;
	if(source < 0 || static_cast<size_t>(source) >= items.size()) return false;
	if(!dragging)
	{
		if(sourceSeparator)
			items.erase(items.begin() + source);
		else
		{
			PortableToolbarItem separator = {};
			separator.separator = true;
			separator.width = 8;
			items.insert(items.begin() + source, separator);
		}
		return ApplyToolbarQuickCustomizeItems(toolbar, items);
	}
	if(sourceSeparator) return false;

	RECT client = {};
	::GetClientRect(toolbar, &client);
	if(!::PtInRect(&client, point)) return false;
	const int destination = static_cast<int>(::SendMessage(toolbar, TB_HITTEST, 0, reinterpret_cast<LPARAM>(&point)));
	int insertionPoint = static_cast<int>(items.size());
	if(destination >= 0)
	{
		CToolBarCtrl control = toolbar;
		RECT targetRect = {};
		if(!control.GetItemRect(destination, &targetRect)) return false;
		const int midpoint = targetRect.left + (targetRect.right - targetRect.left) / 2;
		const bool afterTarget = point.x > midpoint || (point.x == midpoint && destination > source);
		insertionPoint = destination + (afterTarget ? 1 : 0);
	}
	if(insertionPoint == source || insertionPoint == source + 1) return true;
	PortableToolbarItem moved = items[source];
	items.erase(items.begin() + source);
	if(source < insertionPoint) --insertionPoint;
	if(insertionPoint < 0) insertionPoint = 0;
	if(static_cast<size_t>(insertionPoint) > items.size()) insertionPoint = static_cast<int>(items.size());
	items.insert(items.begin() + insertionPoint, moved);
	return ApplyToolbarQuickCustomizeItems(toolbar, items);
}

LRESULT CALLBACK CMainFrame::ToolbarCustomizeSubclassProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR, DWORD_PTR reference)
{
	CMainFrame* frame = reinterpret_cast<CMainFrame*>(reference);
	if(frame != NULL && message == WM_LBUTTONDBLCLK)
	{
		if(window == frame->m_CmdToolbar) frame->ShowCommandToolbarCustomizeDialog();
		else if(window == frame->m_ScriptsToolbar || frame->FindScriptToolbarRuntime(window) != NULL) frame->ShowScriptsToolbarCustomizeDialog(window);
		return 0;
	}
	if(frame != NULL)
	{
		switch(message)
		{
		case WM_LBUTTONDOWN:
			if((::GetKeyState(VK_MENU) & 0x8000) != 0 && frame->BeginScriptToolbarAltRemove(window, POINT{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) })) return 0;
			if((wParam & MK_SHIFT) != 0 && frame->BeginToolbarQuickCustomize(window, POINT{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) })) return 0;
			break;
		case WM_MOUSEMOVE:
			if(window == frame->m_altRemoveToolbar) { frame->TrackScriptToolbarAltRemove(window, POINT{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) }); return 0; }
			if(window == frame->m_quickToolbarWindow) { frame->TrackToolbarQuickCustomize(window, POINT{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) }); return 0; }
			break;
		case WM_LBUTTONUP:
			if(window == frame->m_altRemoveToolbar) { frame->CompleteScriptToolbarAltRemove(window, POINT{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) }); return 0; }
			if(window == frame->m_quickToolbarWindow) { frame->CompleteToolbarQuickCustomize(window, POINT{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) }); return 0; }
			break;
		case WM_CANCELMODE:
		case WM_CAPTURECHANGED:
			frame->CancelScriptToolbarAltRemove(window);
			frame->CancelToolbarQuickCustomize(window);
			break;

		}
	}
	return ::DefSubclassProc(window, message, wParam, lParam);
}

void CMainFrame::RestorePortableToolbarLayout(HWND toolbar, bool scriptsToolbar)
{
	PortableToolbarLayout layout;
	if(!FbeScripts::ScriptToolbarPersistence::Load(layout)) return;
	const bool toolbarPresent = scriptsToolbar ? layout.scriptsToolbarPresent : layout.commandToolbarPresent;
	if(!toolbarPresent) return;
	std::vector<PortableToolbarItem> saved = scriptsToolbar ? layout.scripts : layout.commands;

	CToolBarCtrl target = toolbar;
	if(scriptsToolbar)
	{
		TBBUTTONS available;
		if(!GetAvailableButtons(toolbar, available)) return;
		for(int scriptIndex = 0; scriptIndex < m_scripts.Menu().Count(); ++scriptIndex)
		{
			const ScriptDescriptor& script = m_scripts.Menu().Item(scriptIndex);
			if(script.isFolder || script.commandId < 1) continue;
			const int command = ID_SCRIPT_BASE + script.commandId;
			bool alreadyPresent = false;
			for(int buttonIndex = 0; buttonIndex < available.GetSize(); ++buttonIndex)
				if(available[buttonIndex].idCommand == command) { alreadyPresent = true; break; }
			if(alreadyPresent) continue;
			TBBUTTON button = {};
			button.iBitmap = I_IMAGENONE;
			button.idCommand = command;
			button.fsState = TBSTATE_ENABLED;
			button.fsStyle = BTNS_BUTTON | BTNS_AUTOSIZE;
			if(AddToolbarButton(toolbar, button, script.name)) available.Add(button);
		}
	}
	const int catalogIndex = m_aButtons.FindKey(toolbar);
	if(catalogIndex < 0) return;
	TBBUTTONS catalog = m_aButtons.GetValueAt(catalogIndex);
	for(size_t index = 0; index < saved.size(); ++index)
	{
		PortableToolbarItem& item = saved[index];
		if(item.separator) continue;

		int command = item.command;
		if(!item.scriptUid.IsEmpty() || !item.relativePath.IsEmpty())
		{
			command = 0;
			for(int scriptIndex = 0; scriptIndex < m_scripts.Menu().Count(); ++scriptIndex)
				if(!m_scripts.Menu().Item(scriptIndex).isFolder && (m_scripts.Menu().Item(scriptIndex).uid == item.scriptUid || (item.scriptUid.IsEmpty() && !item.relativePath.IsEmpty() && m_scripts.Menu().Item(scriptIndex).relativePath == item.relativePath)) && m_scripts.Menu().Item(scriptIndex).commandId > 0)
				{
					command = ID_SCRIPT_BASE + m_scripts.Menu().Item(scriptIndex).commandId;
					break;
				}
		}
		item.command = command; // deleted scripts remain unresolved and are ignored by the adapter.
	}
	std::vector<TBBUTTON> catalogButtons(catalog.GetSize());
	for(int index = 0; index < catalog.GetSize(); ++index) catalogButtons[index] = catalog[index];
	if(!ToolbarLayoutAdapter::Apply(target, saved, catalogButtons))
		::OutputDebugString(L"Portable toolbar layout restore failed.\n");

	if(scriptsToolbar && !layout.lastScript.IsEmpty())
		for(int scriptIndex = 0; scriptIndex < m_scripts.Menu().Count(); ++scriptIndex)
			if(!m_scripts.Menu().Item(scriptIndex).isFolder && (m_scripts.Menu().Item(scriptIndex).uid == layout.lastScript || m_scripts.Menu().Item(scriptIndex).relativePath == layout.lastScript))
			{
				m_scripts.SetLastScript(m_scripts.Menu().Item(scriptIndex));
				break;
			}
}

namespace
{
bool IsUnavailableScriptToolbarItem(const PortableToolbarItem& item, const FbeScripts::UiController& scripts)
{
	if(item.separator || item.scriptUid.IsEmpty()) return false;
	for(int index = 0; index < scripts.Menu().Count(); ++index)
		if(!scripts.Menu().Item(index).isFolder && scripts.Menu().Item(index).uid == item.scriptUid) return false;
	return true;
}

bool SameToolbarItem(const PortableToolbarItem& left, const PortableToolbarItem& right)
{
	if(left.separator || right.separator) return left.separator == right.separator;
	if(!left.scriptUid.IsEmpty() || !right.scriptUid.IsEmpty()) return left.scriptUid == right.scriptUid;
	if(!left.relativePath.IsEmpty() || !right.relativePath.IsEmpty()) return left.relativePath == right.relativePath;
	return left.command == right.command;
}

std::vector<PortableToolbarItem> MergeUnavailableScriptToolbarItems(const std::vector<PortableToolbarItem>& current, const std::vector<PortableToolbarItem>& persisted, const FbeScripts::UiController& scripts)
{
	std::vector<PortableToolbarItem> merged;
	size_t cursor = 0;
	for(size_t previous = 0; previous < persisted.size(); ++previous)
	{
		if(IsUnavailableScriptToolbarItem(persisted[previous], scripts)) { merged.push_back(persisted[previous]); continue; }
		size_t found = cursor;
		while(found < current.size() && !SameToolbarItem(current[found], persisted[previous])) ++found;
		if(found == current.size()) continue;
		while(cursor <= found) merged.push_back(current[cursor++]);
	}
	while(cursor < current.size()) merged.push_back(current[cursor++]);
	return merged;
}
}

CString CMainFrame::CaptureToolbarBandSettings()
{
    CString settings;
    REBARBANDINFO info = {};
    info.cbSize = sizeof(info);
    info.fMask = RBBIM_ID | RBBIM_SIZE | RBBIM_STYLE;
    const int count = m_rebar.GetBandCount();
    for (int i = 0; i < count; ++i) {
        m_rebar.GetBandInfo(i, &info);
        CString key;
        for (const auto& toolbar : m_scriptToolbars.Items()) {
            if (toolbar.definition.id != L"scripts-main" && toolbar.rebarBandId == info.wID) {
                key = toolbar.definition.id;
                break;
            }
        }
        key.Replace(L"%", L"%25");
        key.Replace(L";", L"%3B");
        CString band;
        band.Format(L"%d,%d,%d", static_cast<int>(info.wID), static_cast<int>(info.fStyle), static_cast<int>(info.cx));
        if (!key.IsEmpty()) band += L"," + key;
        settings += band + L";";
    }
    return settings;
}

void CMainFrame::SavePortableToolbarLayout()
{
	PortableToolbarLayout layout;
	// Preserve v2 definitions that do not currently have a legacy WTL control.
	// This also keeps missing-script/orphaned UID entries round-trippable.
	PortableToolbarLayout persisted;
	if(FbeScripts::ScriptToolbarPersistence::Load(persisted)) layout.scriptToolbars = persisted.scriptToolbars;
	layout.commandToolbarPresent = true; layout.scriptsToolbarPresent = true;
	if(!ToolbarLayoutAdapter::Capture(m_CmdToolbar, layout.commands)) {
		StartupTrace::Error(L"toolbar", L"TB235", L"command toolbar capture failed; portable layout was not saved");
		return;
	}
	if(!ToolbarLayoutAdapter::Capture(m_ScriptsToolbar, layout.scripts)) {
		StartupTrace::Error(L"toolbar", L"TB236", L"scripts toolbar capture failed; portable layout was not saved");
		return;
	}
	for(size_t index = 0; index < layout.scripts.size(); ++index)
	{
		PortableToolbarItem& item = layout.scripts[index];
		if(item.separator || item.command < ID_SCRIPT_BASE + 1 || item.command > ID_SCRIPT_BASE + SCRIPT_COMMAND_COUNT) continue;
		const int scriptId = item.command - ID_SCRIPT_BASE;
		for(int scriptIndex = 0; scriptIndex < m_scripts.Menu().Count(); ++scriptIndex)
			if(!m_scripts.Menu().Item(scriptIndex).isFolder && m_scripts.Menu().Item(scriptIndex).commandId == scriptId) { item.command = 0; item.scriptUid = m_scripts.Menu().Item(scriptIndex).uid; break; }
	}
	// ToolbarLayoutAdapter cannot render a temporarily missing script, but its
	// UID must survive this save so the button reconnects after the file returns.
	for(size_t toolbarIndex = 0; toolbarIndex < persisted.scriptToolbars.size(); ++toolbarIndex)
		if(persisted.scriptToolbars[toolbarIndex].id == L"scripts-main")
			layout.scripts = MergeUnavailableScriptToolbarItems(layout.scripts, persisted.scriptToolbars[toolbarIndex].items, m_scripts);
	for(size_t toolbarIndex = 0; toolbarIndex < m_scriptToolbars.Items().size(); ++toolbarIndex)
	{
		const ScriptToolbarRuntime& runtime = m_scriptToolbars.Items()[toolbarIndex];
		if(runtime.window == NULL || runtime.definition.id == L"scripts-main") continue;
		std::vector<PortableToolbarItem> captured;
		if(!ToolbarLayoutAdapter::Capture(runtime.window, captured)) {
			StartupTrace::Error(L"toolbar", L"TB237", L"custom toolbar capture failed; portable layout was not saved");
			return;
		}
		// A rebar child can be temporarily empty while its deferred toolbar
		// layout is being materialized.  Its definition is the transactional
		// source written by AddScriptToToolbar; do not erase a persisted UID
		// merely because this transient capture has no buttons.
		if(captured.empty() && !runtime.definition.items.empty()) captured = runtime.definition.items;
		for(size_t itemIndex = 0; itemIndex < captured.size(); ++itemIndex) if(!captured[itemIndex].separator && captured[itemIndex].command >= ID_SCRIPT_BASE + 1 && captured[itemIndex].command <= ID_SCRIPT_BASE + SCRIPT_COMMAND_COUNT)
			for(int scriptIndex = 0; scriptIndex < m_scripts.Menu().Count(); ++scriptIndex) if(!m_scripts.Menu().Item(scriptIndex).isFolder && m_scripts.Menu().Item(scriptIndex).commandId == captured[itemIndex].command - ID_SCRIPT_BASE) { captured[itemIndex].command = 0; captured[itemIndex].scriptUid = m_scripts.Menu().Item(scriptIndex).uid; break; }
		bool found = false; for(size_t definitionIndex = 0; definitionIndex < layout.scriptToolbars.size(); ++definitionIndex) if(layout.scriptToolbars[definitionIndex].id == runtime.definition.id) { const std::vector<PortableToolbarItem> previous = layout.scriptToolbars[definitionIndex].items; layout.scriptToolbars[definitionIndex].items = MergeUnavailableScriptToolbarItems(captured, previous, m_scripts); layout.scriptToolbars[definitionIndex].visible = runtime.definition.visible; found = true; break; }
		if(!found) { ScriptToolbarDefinition definition = runtime.definition; definition.items = captured; layout.scriptToolbars.push_back(definition); }
	}
	bool mainFound = false;
	for(size_t index = 0; index < layout.scriptToolbars.size(); ++index)
		if(layout.scriptToolbars[index].id == L"scripts-main") { layout.scriptToolbars[index].items = layout.scripts; ScriptToolbarRuntime* runtime = m_scriptToolbars.Find(L"scripts-main"); if(runtime != NULL && runtime->rebarBandId != 0 && m_rebar.IdToIndex(runtime->rebarBandId) >= 0) layout.scriptToolbars[index].visible = IsBandVisible(runtime->rebarBandId); mainFound = true; break; }
	if(!mainFound) { ScriptToolbarDefinition main; main.id = L"scripts-main"; main.name = L"Scripts"; main.items = layout.scripts; layout.scriptToolbars.push_back(main); }
	for(auto& item : layout.scripts) m_scripts.DescribeAssignment(item);
	for(auto& definition : layout.scriptToolbars)
		for(auto& item : definition.items) m_scripts.DescribeAssignment(item);
	layout.lastScript = m_scripts.LastScriptUid();
	FbeScripts::ScriptToolbarPersistence::Save(layout);
}

namespace
{
class ScriptDiscoveryRuntime
{
public:
	explicit ScriptDiscoveryRuntime(CMainFrame* frame) : m_started(StartScript(frame) == 0) {}
	~ScriptDiscoveryRuntime() { if (m_started) StopScript(); }
	bool Started() const { return m_started; }

private:
	bool m_started;
};
}

void CMainFrame::InitializeExtensionUi()
{
	if (!m_bundledCardSync.joinable()) {
		// Opening a card already synchronizes that file under its profile mutex.
		// Provision the remaining defaults without blocking the editor startup.
		const auto synchronize = []() {
			StartupTrace::Event(L"plugin", L"P102", L"bundled script card synchronization started");
			try {
				ScriptCards::SynchronizeBundledCards();
				StartupTrace::Event(L"plugin", L"P101", L"bundled script cards synchronized");
			} catch (...) {
				StartupTrace::Warning(L"plugin", L"P103", L"bundled script card synchronization did not finish");
			}
		};
		try {
			m_bundledCardSync = std::thread([synchronize]() {
				const HRESULT initialized = ::CoInitializeEx(nullptr, COINIT_MULTITHREADED);
				synchronize();
				if (SUCCEEDED(initialized)) ::CoUninitialize();
			});
		}
		catch (const std::system_error&) { synchronize(); }
	}
	InitializeScripts();
	StartupTrace::Event(L"plugin", L"P131", L"script UI initialized");
	InitializeBundledPlugins();
	StartupTrace::Event(L"plugin", L"P151", L"bundled plugins initialized");
	RegisterCommandBarNativeMenuBitmaps(m_MenuBar, UiMetrics::DpiForWindow(m_hWnd), m_plugins);
	StartupTrace::Event(L"plugin", L"P152", L"native menu bitmaps initialized");
	InitializeRecentDocumentsMenu();
}

void CMainFrame::DestroyScriptToolbarRuntimeControls()
{
	for(size_t index = m_scriptToolbars.Items().size(); index > 0; --index)
		DestroyScriptToolbarRuntime(m_scriptToolbars.Items()[index - 1]);
	if(::IsWindow(m_rebar)) { m_rebar.SendMessage(WM_SIZE); UpdateLayout(); }
}

ScriptToolbarRuntime* CMainFrame::FindScriptToolbarRuntime(HWND window)
{
	if(window == NULL) return NULL;
	for(size_t index = 0; index < m_scriptToolbars.Items().size(); ++index)
		if(m_scriptToolbars.Items()[index].window == window) return &m_scriptToolbars.Items()[index];
	return NULL;
}
void CMainFrame::DestroyScriptToolbarRuntime(ScriptToolbarRuntime& runtime)
{
	if(runtime.definition.id == L"scripts-main") return;
	if(::IsWindow(m_rebar))
	{
		int band = runtime.rebarBandId == 0 ? -1 : m_rebar.IdToIndex(runtime.rebarBandId);
		if(band < 0 && runtime.window != NULL)
			for(int index = m_rebar.GetBandCount() - 1; index >= 0; --index)
			{
				REBARBANDINFO info = {}; info.cbSize = sizeof(info); info.fMask = RBBIM_CHILD;
				if(m_rebar.GetBandInfo(index, &info) && info.hwndChild == runtime.window) { band = index; break; }
			}
		if(band >= 0) m_rebar.DeleteBand(band);
	}
	if(runtime.window != NULL)
	{
		UIRemoveToolBar(runtime.window);
		const int catalog = m_aButtons.FindKey(runtime.window); if(catalog >= 0) m_aButtons.RemoveAt(catalog);
		const int defaults = m_aDefaultButtons.FindKey(runtime.window); if(defaults >= 0) m_aDefaultButtons.RemoveAt(defaults);
		if(::IsWindow(runtime.window)) { ::RemoveWindowSubclass(runtime.window, ToolbarCustomizeSubclassProc, runtime.rebarBandId); ::SendMessage(runtime.window, TB_SETIMAGELIST, 0, 0); ::DestroyWindow(runtime.window); }
	}
	if(runtime.images != NULL) { ::ImageList_Destroy(runtime.images); runtime.images = NULL; }
	runtime.window = NULL;
	runtime.rebarBandId = 0;
}

bool CMainFrame::PopulateScriptToolbarRuntime(ScriptToolbarRuntime& runtime)
{
	if(runtime.window == NULL || !::IsWindow(runtime.window)) return false;
	CToolBarCtrl toolbar = runtime.window;
	TBBUTTONS catalog;
	if(!GetAvailableButtons(runtime.window, catalog)) return false;
	for(int index = 0; index < m_scripts.Menu().Count(); ++index)
	{
		const ScriptDescriptor& script = m_scripts.Menu().Item(index);
		if(script.isFolder || script.commandId < 1) continue;
		const UINT command = ID_SCRIPT_BASE + script.commandId;
		bool present = false;
		for(int button = 0; button < catalog.GetSize(); ++button)
			if(catalog[button].idCommand == static_cast<int>(command)) { present = true; break; }
		if(!present)
		{
			const FbeScripts::VisualResource& visual = m_scripts.Menu().VisualAt(index);
			AddTbButton(runtime.window, script.name, command, TBSTATE_ENABLED, script.path, visual.icon, visual.bitmap);
			if(!GetAvailableButtons(runtime.window, catalog)) return false;
		}
	}
	std::vector<PortableToolbarItem> items = runtime.definition.items;
	for(size_t item = 0; item < items.size(); ++item)
		if(!items[item].separator && (!items[item].scriptUid.IsEmpty() || !items[item].relativePath.IsEmpty()))
		{
			items[item].command = 0;
			for(int script = 0; script < m_scripts.Menu().Count(); ++script)
				if(!m_scripts.Menu().Item(script).isFolder && m_scripts.Menu().Item(script).commandId > 0 &&
					(m_scripts.Menu().Item(script).uid == items[item].scriptUid || (items[item].scriptUid.IsEmpty() && !items[item].relativePath.IsEmpty() && m_scripts.Menu().Item(script).relativePath == items[item].relativePath)))
				{ items[item].command = ID_SCRIPT_BASE + m_scripts.Menu().Item(script).commandId; break; }
		}
	std::vector<TBBUTTON> buttons(catalog.GetSize());
	for(int index = 0; index < catalog.GetSize(); ++index) buttons[index] = catalog[index];
	return ToolbarLayoutAdapter::Apply(toolbar, items, buttons);
}

UINT CMainFrame::AllocateScriptToolbarBandId() const
{
	std::vector<UINT> occupied;
	for(int band = 0; band < static_cast<int>(m_rebar.GetBandCount()); ++band)
	{
		REBARBANDINFO info = {}; info.cbSize = sizeof(info); info.fMask = RBBIM_ID;
		if(m_rebar.GetBandInfo(band, &info)) occupied.push_back(info.wID);
	}
	for(UINT candidate = SCRIPT_TOOLBAR_BAND_ID_FIRST; candidate <= SCRIPT_TOOLBAR_BAND_ID_LAST; ++candidate)
	{
		bool used = false;
		for(size_t index = 0; index < occupied.size(); ++index)
			if(occupied[index] == candidate) { used = true; break; }
		if(!used) return candidate;
	}
	return 0;
}

bool CMainFrame::CreateScriptToolbarRuntime(ScriptToolbarRuntime& runtime)
{
	if(runtime.definition.id == L"scripts-main" || !runtime.definition.visible) return runtime.window != NULL;
	if(runtime.window != NULL && ::IsWindow(runtime.window)) return PopulateScriptToolbarRuntime(runtime);
	CImageList images;
	runtime.window = ToolbarFactory::CreateCommandToolbarCtrl(m_hWnd, images, IDR_SCRIPTS,
		_Settings.InterfaceIconDpi(UiMetrics::DpiForWindow(m_hWnd)), ATL_SIMPLE_TOOLBAR_PANE_STYLE | TBSTYLE_LIST | CCS_ADJUSTABLE, ATL_IDW_TOOLBAR, _Settings.GetScriptIconSize());
	if(runtime.window == NULL) return false;
	runtime.images = images.Detach();
	SetDialogFontForToolbarRow(runtime.window);
	CToolBarCtrl toolbar = runtime.window;
	toolbar.SetExtendedStyle(TBSTYLE_EX_MIXEDBUTTONS | TBSTYLE_EX_DOUBLEBUFFER);
	if(!InitToolBar(toolbar, IDR_SCRIPTS) || !UIAddToolBar(toolbar) || !PopulateScriptToolbarRuntime(runtime))
		{ DestroyScriptToolbarRuntime(runtime); return false; }
	ToolbarFactory::AutoSizeToolbar(runtime.window);
	const UINT bandId = AllocateScriptToolbarBandId();
	if(bandId == 0 || !AddSimpleReBarBandCtrl(m_rebar, toolbar, static_cast<int>(bandId), NULL, TRUE, 0, FALSE)) { DestroyScriptToolbarRuntime(runtime); return false; }
	for(int band = 0; band < static_cast<int>(m_rebar.GetBandCount()); ++band)
	{
		REBARBANDINFO info = {}; info.cbSize = sizeof(info); info.fMask = RBBIM_CHILD | RBBIM_ID;
		if(m_rebar.GetBandInfo(band, &info) && info.hwndChild == runtime.window) { runtime.rebarBandId = info.wID; break; }
	}
	if(runtime.rebarBandId == 0) { DestroyScriptToolbarRuntime(runtime); return false; }
	if(!NormalizeScriptToolbarRuntimeBand(runtime)) { DestroyScriptToolbarRuntime(runtime); return false; }
	::SetWindowSubclass(runtime.window, ToolbarCustomizeSubclassProc, runtime.rebarBandId, reinterpret_cast<DWORD_PTR>(this));
	if(m_testFailAfterCustomToolbarCreates > 0 && --m_testFailAfterCustomToolbarCreates == 0) { DestroyScriptToolbarRuntime(runtime); return false; }
	return true;
}

bool CMainFrame::NormalizeScriptToolbarRuntimeBand(ScriptToolbarRuntime& runtime)
{
	const int band = m_rebar.IdToIndex(runtime.rebarBandId);
	if(band < 0 || runtime.window == NULL || !::IsWindow(runtime.window)) return false;

	RECT runtimeRect = {}; ::GetWindowRect(runtime.window, &runtimeRect);
	const LRESULT runtimeButtonSize = ::SendMessage(runtime.window, TB_GETBUTTONSIZE, 0, 0);
	int rowHeight = runtimeRect.bottom - runtimeRect.top;
	rowHeight = (std::max)(rowHeight, static_cast<int>(HIWORD(runtimeButtonSize)));

	// The stock Scripts toolbar is the authoritative row metric at the current
	// DPI.  It also supplies a non-zero height while a newly-created panel is
	// intentionally empty.
	if(::IsWindow(m_ScriptsToolbar))
	{
		RECT stockRect = {}; ::GetWindowRect(m_ScriptsToolbar, &stockRect);
		const LRESULT stockButtonSize = ::SendMessage(m_ScriptsToolbar, TB_GETBUTTONSIZE, 0, 0);
		const int stockHeight = (std::max)(static_cast<int>(stockRect.bottom - stockRect.top), static_cast<int>(HIWORD(stockButtonSize)));
		if(stockHeight > 0) rowHeight = stockHeight;
	}
	if(rowHeight <= 0) return false;

	REBARBANDINFO info = {}; info.cbSize = sizeof(info); info.fMask = RBBIM_CHILDSIZE;
	info.cxMinChild = (std::max)(0L, runtimeRect.right - runtimeRect.left);
	info.cyMinChild = rowHeight;
	info.cyChild = rowHeight;
	info.cyMaxChild = rowHeight;
	return m_rebar.SetBandInfo(band, &info) != FALSE;
}

bool CMainFrame::SetScriptToolbarRuntimeVisible(ScriptToolbarRuntime& runtime, bool visible)
{
	if(runtime.definition.id == L"scripts-main")
	{
		const int band = runtime.rebarBandId == 0 ? -1 : m_rebar.IdToIndex(runtime.rebarBandId);
		if(band < 0) return false;
		return m_rebar.ShowBand(band, visible) != FALSE;
	}
	if(visible) return CreateScriptToolbarRuntime(runtime);
	DestroyScriptToolbarRuntime(runtime);
	return true;
}

bool CMainFrame::ReorderScriptToolbarRuntimeBands(const std::vector<ScriptToolbarDefinition>& definitions)
{
	ScriptToolbarRuntime* main = m_scriptToolbars.Find(L"scripts-main");
	int insertion = main == NULL || main->rebarBandId == 0 ? -1 : m_rebar.IdToIndex(main->rebarBandId);
	if(insertion < 0) return false;
	++insertion;
	for(size_t definition = 0; definition < definitions.size(); ++definition)
	{
		if(definitions[definition].id == L"scripts-main" || !definitions[definition].visible) continue;
		ScriptToolbarRuntime* runtime = m_scriptToolbars.Find(definitions[definition].id);
		if(runtime == NULL || runtime->rebarBandId == 0) return false;
		const int band = m_rebar.IdToIndex(runtime->rebarBandId);
		if(band < 0) return false;
		// RB_MOVEBAND does not report success when the band is already in the
		// requested slot.  This is the normal case for an unchanged first custom
		// panel, not a failed delta.
		if(band != insertion && !m_rebar.MoveBand(band, insertion)) return false;
		++insertion;
	}
	return true;
}

bool CMainFrame::InitializeScripts()
{
	if(m_testFailNextInitializeScripts) { m_testFailNextInitializeScripts = false; return false; }
	PortableToolbarLayout persistedToolbars;
	bool hasPersistedMainDefinition = false;
	std::vector<ScriptToolbarDefinition> definitions;
	if(FbeScripts::ScriptToolbarPersistence::Load(persistedToolbars))
		for(size_t index = 0; index < persistedToolbars.scriptToolbars.size(); ++index)
		{
			definitions.push_back(persistedToolbars.scriptToolbars[index]);
			if(persistedToolbars.scriptToolbars[index].id == L"scripts-main") hasPersistedMainDefinition = true;
		}
	return InitializeScriptsFromDefinitions(definitions, hasPersistedMainDefinition);
}

bool CMainFrame::InitializeScriptsFromDefinitions(const std::vector<ScriptToolbarDefinition>& definitions, bool hasPersistedMainDefinition)
{
	const std::vector<CHotkeysGroup> previousHotkeys = _Settings.m_hotkey_groups;
	ReleaseScriptResources();
	for(UINT command = ID_SCRIPT_BASE; command <= ID_SCRIPT_BASE + SCRIPT_COMMAND_COUNT; ++command) {
		ThemeManager::UnregisterNativeMenuBitmap(command);
		// WTL appends command images (and Vista menu bitmaps) on every AddIcon.
		// Remove old mappings before rebuilding, including duplicates from an
		// earlier scan, while preserving all non-script menu images.
		while(m_MenuBar.RemoveImage(command)) {}
	}
	for(UINT command = SCRIPT_FOLDER_MENU_ID_BASE; command <= SCRIPT_FOLDER_MENU_ID_BASE + SCRIPT_FOLDER_MENU_ID_COUNT; ++command) {
		ThemeManager::UnregisterNativeMenuBitmap(command);
		while(m_MenuBar.RemoveImage(command)) {}
	}
	DestroyScriptToolbarRuntimeControls();
	m_scriptToolbars.Reset();
	for(size_t index = 0; index < definitions.size(); ++index) m_scriptToolbars.Add(definitions[index]);
	if(m_scriptToolbars.Find(L"scripts-main") == NULL) { ScriptToolbarDefinition main; main.id = L"scripts-main"; main.name = L"Scripts"; m_scriptToolbars.Add(main); }
	// The main toolbar is created with the frame and has its own lifecycle.
	// Custom toolbar HWNDs are created only after the script catalogue, command
	// IDs and visual resources are available below.
	for(size_t index = 0; index < m_scriptToolbars.Items().size(); ++index)
	{
		ScriptToolbarRuntime& runtime = m_scriptToolbars.Items()[index];
		if(runtime.definition.id != L"scripts-main") continue;
		runtime.window = m_ScriptsToolbar;
		if(::IsWindow(m_rebar))
			for(int band = 0; band < static_cast<int>(m_rebar.GetBandCount()); ++band)
			{
				REBARBANDINFO info = {}; info.cbSize = sizeof(info); info.fMask = RBBIM_CHILD | RBBIM_ID;
				if(m_rebar.GetBandInfo(band, &info) && info.hwndChild == m_ScriptsToolbar) { runtime.rebarBandId = info.wID; if(hasPersistedMainDefinition) m_rebar.ShowBand(band, runtime.definition.visible); break; }
			}
	}
	StartupTrace::Event(L"plugin", L"P100", L"script directory resolved");
	CString serializedCommandIds;
	HMENU mainMenu = m_MenuBar.GetMenu();
	const int menuBitmapSize = UiMetrics::ScaleForDpi(16, _Settings.InterfaceIconDpi(UiMetrics::DpiForWindow(m_hWnd)));
	if(m_scripts.Initialize(_Settings.GetScriptsFolder(), _Settings.GetScriptCommandIds(), serializedCommandIds, ::GetSubMenu(mainMenu, 6),
		FbeLoadRuntimeStringByKey(L"fbe.menu.scripts.empty", L"No scripts"), menuBitmapSize,
		[this](const CString& path) {
			if(!_Settings.CheckScriptsOnStartup() || FbeScripts::IsDocumentController(path)) return true;
			FbeScriptDiagnostics::ScopedDialogSuppression suppressDialogs;
			ScriptDiscoveryRuntime runtime(this);
			return runtime.Started() && SUCCEEDED(ScriptLoad(path)) && ScriptFindFunc(L"Run");
		},
		[this](const ScriptDescriptor& script, const FbeScripts::VisualResource& visual, UINT command) {
			if(!script.isFolder) AddTbButton(m_ScriptsToolbar, script.name, command, TBSTATE_ENABLED, script.path, visual.icon, visual.bitmap);
			if(visual.bitmap != NULL) m_MenuBar.AddBitmap(visual.bitmap, command); else if(visual.icon != NULL) m_MenuBar.AddIcon(visual.icon, command);
			ThemeManager::RegisterNativeMenuBitmap(command, visual.NativeMenuBitmap(), false, true);
		},
		[this](ScriptDescriptor& script) { InitScriptHotkey(script); })) _Settings.SetScriptCommandIds(serializedCommandIds);
	StartupTrace::Event(L"plugin", L"P116", L"script catalog and menu initialized");
	// Recover assignments of scripts that disappeared from the preceding scan.
	// Current in-memory choices take precedence over the persisted snapshot.
	_Settings.LoadHotkeyGroups();
	for(auto& group : _Settings.m_hotkey_groups)
		if(group.m_reg_name == L"Scripts")
			for(auto& hotkey : group.m_hotkeys)
				for(const auto& previousGroup : previousHotkeys)
					if(previousGroup.m_reg_name == group.m_reg_name)
						for(const auto& previous : previousGroup.m_hotkeys)
							if(previous.m_reg_name == hotkey.m_reg_name) {
								hotkey.m_accel.fVirt = previous.m_accel.fVirt;
								hotkey.m_accel.key = previous.m_accel.key;
							}
	RebuildRuntimeHotkeys();
	StartupTrace::Event(L"plugin", L"P118", L"script toolbar restoration started");
	for(size_t toolbarIndex = 0; toolbarIndex < m_scriptToolbars.Items().size(); ++toolbarIndex)
		if(m_scriptToolbars.Items()[toolbarIndex].definition.id != L"scripts-main" && m_scriptToolbars.Items()[toolbarIndex].definition.visible && !CreateScriptToolbarRuntime(m_scriptToolbars.Items()[toolbarIndex]))
		{
			DestroyScriptToolbarRuntimeControls();
			return false;
		}
	for(size_t toolbarIndex = 0; toolbarIndex < m_scriptToolbars.Items().size(); ++toolbarIndex)
	{
		ScriptToolbarRuntime& runtime = m_scriptToolbars.Items()[toolbarIndex];
		if(runtime.window == NULL) continue;
		if(runtime.definition.id == L"scripts-main" && !hasPersistedMainDefinition)
		{
			// Until the profile has a saved definition, positional drops still
			// need the resource buttons that are already visible on the toolbar.
			if(!ToolbarLayoutAdapter::Capture(runtime.window, runtime.definition.items)) return false;
			continue;
		}
		TBBUTTONS available; if(!GetAvailableButtons(runtime.window, available)) continue;
		std::vector<TBBUTTON> catalog(available.GetSize()); for(int buttonIndex = 0; buttonIndex < available.GetSize(); ++buttonIndex) catalog[buttonIndex] = available[buttonIndex];
		std::vector<PortableToolbarItem> items = runtime.definition.items;
		for(size_t itemIndex = 0; itemIndex < items.size(); ++itemIndex) if(!items[itemIndex].separator && !items[itemIndex].scriptUid.IsEmpty())
			for(int scriptIndex = 0; scriptIndex < m_scripts.Menu().Count(); ++scriptIndex) { const ScriptDescriptor& script = m_scripts.Menu().Item(scriptIndex); if(!script.isFolder && script.uid == items[itemIndex].scriptUid && script.commandId > 0) { items[itemIndex].command = ID_SCRIPT_BASE + script.commandId; break; } }
		if(!ToolbarLayoutAdapter::Apply(runtime.window, items, catalog)) {
			DestroyScriptToolbarRuntimeControls();
			return false;
		}
	}
	if(!ReorderScriptToolbarRuntimeBands(definitions)) { DestroyScriptToolbarRuntimeControls(); return false; }
	StartupTrace::Event(L"plugin", L"P119", L"script toolbars restored");
	StartupTrace::Event(L"plugin", L"P120", L"scripts collected");
	StartupTrace::Event(L"plugin", L"P130", L"scripts sorted");
	ApplyMainRebarTheme(m_rebar);
	ApplyRuntimeMainFrameMenuLocalization(mainMenu);
	RefreshScriptToolbarViewMenu();
	RefreshNavigationScriptTree();
	// Localization above replaced captions after the hotkey rebuild.
	FillMenuWithHkeys(mainMenu);
	return true;
}

void CMainFrame::InitializeBundledPlugins()
{
	HMENU file = ::GetSubMenu(m_MenuBar.GetMenu(), 0);
	const FilePluginMenus menus = FindFilePluginMenus(file);
	if(menus.importPosition < 0 || menus.exportPosition < 0)
		StartupTrace::Event(L"plugin", L"P200", L"plugin-menu-placeholder-missing");
	m_plugins.Initialize(menus.importPosition >= 0 ? ::GetSubMenu(file, menus.importPosition) : NULL,
		menus.exportPosition >= 0 ? ::GetSubMenu(file, menus.exportPosition) : NULL,
		[](const PluginDescriptor& plugin) { return FbeLoadRuntimeStringByKey(plugin.menuKey, plugin.menu); },
		[this](const PluginDescriptor& plugin, UINT command, const CString& menu) {
			CString hotkeyText(menu); hotkeyText.Remove(L'&');
			const CString type = FbeLoadRuntimeStringByKey(plugin.type == L"Import" ? L"fbe.hotkey.plugins.import" : L"fbe.hotkey.plugins.export", plugin.type);
			RegisterPluginHotkey(plugin.clsidText, command, type + CString(L" | ") + hotkeyText);
		},
		[this](const PluginDescriptor& plugin, UINT command) {
			int width = 16, height = 16;
			if(m_MenuBar.m_hImageList) ::ImageList_GetIconSize(m_MenuBar.m_hImageList, &width, &height);
			CIcon icon(PluginUiController::LoadMenuIcon(plugin, width, height));
			if(!icon.IsNull()) m_MenuBar.AddIcon(icon, command);
		});
	if (menus.importPosition >= 0)
		::AppendMenuW(::GetSubMenu(file, menus.importPosition), MF_STRING, ID_FILE_BATCH_IMPORT,
			FbeLoadRuntimeStringByKey(L"fbe.batch_conversion.import_menu", L"Batch import..."));
	if (menus.exportPosition >= 0)
		::AppendMenuW(::GetSubMenu(file, menus.exportPosition), MF_STRING, ID_FILE_BATCH_EXPORT,
			FbeLoadRuntimeStringByKey(L"fbe.batch_conversion.export_menu", L"Batch export..."));
	StartupTrace::Event(L"plugin", L"P140", L"import plugins initialized");
	StartupTrace::Event(L"plugin", L"P150", L"export plugins initialized");
}

void CMainFrame::InitializeRecentDocumentsMenu()
{
	HMENU file = ::GetSubMenu(m_MenuBar.GetMenu(), 0);
	const int recentPosition = FindTopLevelMenuPositionByCommand(file, ID_FILE_MRU_FIRST);
	HMENU sub = recentPosition >= 0 ? ::GetSubMenu(file, recentPosition) : NULL;
	m_recentDocuments.List().SetMenuHandle(sub);
	RefreshMruEmptyStateText(m_recentDocuments.List());
	m_recentDocuments.List().SetMaxEntries(m_recentDocuments.List().m_nMaxEntries_Max - 1);
	if (DeploymentContext::RegistryPersistenceAllowed() &&
		::GetFileAttributesW(U::GetSettingsDir() + L"MRU.xml") == INVALID_FILE_ATTRIBUTES)
		m_recentDocuments.List().ReadFromRegistry(_Settings.GetKeyPath());
	else FbeRecentDocuments::ReadPortableMru(m_recentDocuments.List());
	m_recentDocuments.List().SetMaxEntries(m_recentDocuments.List().m_nMaxEntries_Max - 1);
	FbeRecentDocuments::RemoveLegacyArchiveMruEntries(m_recentDocuments.List());
	FbeRecentDocuments::AddArchiveMruRecordsToList(m_recentDocuments.List());
	StartupTrace::Event(L"plugin", L"P160", L"MRU initialized");
}

LRESULT CMainFrame::OnCreate(UINT, WPARAM, LPARAM, BOOL&)
{
	StartupTrace::AppendTestStartupBreadcrumb("mainframe-oncreate-enter");
	StartupTrace::AppendTestStartupBreadcrumb("mainframe-ui-create-start");
  StartupTrace::Event(L"mainframe", L"M100", L"OnCreate started");
  StartupTrace::Event(L"settings", L"G100", L"application settings applied");
	m_clipboard_listener_registered = ::AddClipboardFormatListener(m_hWnd) != FALSE;
	RefreshClipboardState();
	UiMetrics::UpdateForWindow(m_hWnd);
  m_editor_view_state.SetCtrlTabActive(false);

  // create command bar window
  // CW_USEDEFAULT is ignored for child windows (zero geometry). Supplying
  // the effective rectangle avoids ATL's overflowing sentinel subtraction.
  RECT childBounds = {};
  m_MenuBar.SetAlphaImages(true);
	HWND hWndCmdBar = m_MenuBar.Create(m_hWnd, childBounds, NULL, ATL_SIMPLE_CMDBAR_PANE_STYLE);
  // attach menu
  ApplyRuntimeMainFrameMenuLocalization(GetMenu());
  m_MenuBar.AttachMenu(GetMenu());
	// Keep WTL popup tracking and keyboard navigation. The outer frame supplies
	// palette drawing for the command-bar surface and its labels.
	::SetWindowSubclass(m_hWnd, MainMenuBarThemeProc, kMainMenuBarThemeSubclassId,
		reinterpret_cast<DWORD_PTR>(hWndCmdBar));
	::SetWindowSubclass(hWndCmdBar, MainMenuBarWindowThemeProc,
		kMainMenuBarWindowThemeSubclassId, 0);
	m_MenuBar.ApplyUiFont();
  // remove old menu
  SetMenu(NULL);
  // load command bar images
  m_MenuBar.LoadImages(IDR_MAINFRAME_SMALL);
	UpdateStandardSvgMenuIcons(m_MenuBar);
	if (HICON qualityIcon = ::LoadIconW(_Module.GetResourceInstance(), MAKEINTRESOURCEW(IDI_FB2_QUALITY)))
		m_MenuBar.AddIcon(qualityIcon, ID_FILE_QUALITY_CHECK);
  const HINSTANCE applicationModule = ATL::_AtlBaseModule.GetModuleInstance();
	UpdateFb2FileMenuIcons(m_MenuBar, applicationModule, UiMetrics::DpiForWindow(m_hWnd));
  AddCommandBarBitmapFromModule(m_MenuBar, applicationModule,
    IDB_TOOLS_REFRESH_SCRIPTS, ID_TOOLS_REFRESH_SCRIPTS);
  AddCommandBarBitmapFromModule(m_MenuBar, applicationModule,
    IDB_PASTE_TEXT, ID_EDIT_PASTE_TEXT);
  RegisterOwnedNativeMenuBitmap(applicationModule, IDB_PASTE_TEXT,
    ID_EDIT_PASTE_TEXT, UiMetrics::DpiForWindow(m_hWnd));
  RegisterOwnedNativeMenuBitmap(applicationModule, IDB_TOOLS_REFRESH_SCRIPTS,
    ID_TOOLS_REFRESH_SCRIPTS, UiMetrics::DpiForWindow(m_hWnd));
  AddCommandBarBitmapFromModule(m_MenuBar, applicationModule,
    IDB_TABLE_INSERT_ROW_ABOVE, ID_TABLE_INSERT_ROW_ABOVE);
  AddCommandBarBitmapFromModule(m_MenuBar, applicationModule,
    IDB_TABLE_INSERT_ROW_BELOW, ID_TABLE_INSERT_ROW_BELOW);
  AddCommandBarBitmapFromModule(m_MenuBar, applicationModule,
    IDB_TABLE_INSERT_COLUMN_LEFT, ID_TABLE_INSERT_COLUMN_LEFT);
  AddCommandBarBitmapFromModule(m_MenuBar, applicationModule,
    IDB_TABLE_INSERT_COLUMN_RIGHT, ID_TABLE_INSERT_COLUMN_RIGHT);
  AddCommandBarBitmapFromModule(m_MenuBar, applicationModule,
    IDB_TABLE_DELETE_TABLE, ID_TABLE_DELETE_TABLE);
  AddCommandBarBitmapFromModule(m_MenuBar, applicationModule,
    IDB_TABLE_DELETE_ROW, ID_TABLE_DELETE_ROW);
  AddCommandBarBitmapFromModule(m_MenuBar, applicationModule,
    IDB_TABLE_DELETE_COLUMN, ID_TABLE_DELETE_COLUMN);
  AddCommandBarBitmapFromModule(m_MenuBar, applicationModule,
    IDB_TABLE_MAKE_HEADER_CELLS, ID_TABLE_MAKE_HEADER_CELLS);
  AddCommandBarBitmapFromModule(m_MenuBar, applicationModule,
    IDB_TABLE_MAKE_NORMAL_CELLS, ID_TABLE_MAKE_NORMAL_CELLS);
	const struct { UINT bitmap; UINT command; } nativeTableMenuBitmaps[] = {
		{ IDB_TABLE_INSERT_ROW_ABOVE, ID_TABLE_INSERT_ROW_ABOVE },
		{ IDB_TABLE_INSERT_ROW_BELOW, ID_TABLE_INSERT_ROW_BELOW },
		{ IDB_TABLE_DELETE_TABLE, ID_TABLE_DELETE_TABLE },
		{ IDB_TABLE_DELETE_ROW, ID_TABLE_DELETE_ROW },
		{ IDB_TABLE_INSERT_COLUMN_LEFT, ID_TABLE_INSERT_COLUMN_LEFT },
		{ IDB_TABLE_INSERT_COLUMN_RIGHT, ID_TABLE_INSERT_COLUMN_RIGHT },
		{ IDB_TABLE_DELETE_COLUMN, ID_TABLE_DELETE_COLUMN },
		{ IDB_TABLE_MAKE_HEADER_CELLS, ID_TABLE_MAKE_HEADER_CELLS },
		{ IDB_TABLE_MAKE_NORMAL_CELLS, ID_TABLE_MAKE_NORMAL_CELLS }
	};
	for(size_t index = 0; index < _countof(nativeTableMenuBitmaps); ++index)
		RegisterOwnedNativeMenuBitmap(applicationModule, nativeTableMenuBitmaps[index].bitmap, nativeTableMenuBitmaps[index].command, UiMetrics::DpiForWindow(m_hWnd));

	const UINT iconDpi = _Settings.InterfaceIconDpi(UiMetrics::DpiForWindow(m_hWnd));
	m_CmdToolbar = ToolbarFactory::CreateCommandToolbarCtrl(m_hWnd, m_commandToolbarImages, IDR_MAINFRAME, iconDpi,
		ATL_SIMPLE_TOOLBAR_PANE_STYLE | TBSTYLE_LIST | CCS_ADJUSTABLE, ATL_IDW_TOOLBAR, _Settings.GetMainToolbarIconSize());
	if (!m_CmdToolbar || !InitToolBar(m_CmdToolbar, IDR_MAINFRAME))
	{
		StartupTrace::Error(L"toolbar", L"TB209", L"failed to create the application-owned command toolbar image list");
		if (m_CmdToolbar) m_CmdToolbar.SetImageList(NULL);
		m_commandToolbarImages.Destroy();
		if (m_CmdToolbar) m_CmdToolbar.DestroyWindow();
		return -1;
	}
	m_CmdToolbar.SetExtendedStyle(TBSTYLE_EX_MIXEDBUTTONS);
	const int qualityImageSize = UiMetrics::ScaleForDpi(_Settings.GetMainToolbarIconSize(), iconDpi);
	const int qualityImageIndex = AddFb2FileToolbarIcon(m_commandToolbarImages, applicationModule, IDI_FB2_QUALITY, qualityImageSize);
	if(qualityImageIndex < 0) return -1;
	TBBUTTON qualityButton = {};
	qualityButton.iBitmap = qualityImageIndex;
	qualityButton.idCommand = ID_FILE_QUALITY_CHECK;
	qualityButton.fsState = TBSTATE_ENABLED;
	qualityButton.fsStyle = TBSTYLE_BUTTON;
	if(!AddToolbarButton(m_CmdToolbar, qualityButton,
		StripMenuMnemonics(FbeLoadRuntimeStringByKey(L"fbe.menu.idr_mainframe.file.quality_check", L"FB2 Quality Check")))) return -1;
	const int validateIndex = m_CmdToolbar.CommandToIndex(ID_FILE_VALIDATE);
	if(validateIndex >= 0) m_CmdToolbar.InsertButton(validateIndex + 1, &qualityButton);
	const int defaultIndex = m_aDefaultButtons.FindKey(m_CmdToolbar);
	if(defaultIndex >= 0) {
		TBBUTTONS previous = m_aDefaultButtons.GetValueAt(defaultIndex), extended;
		for(int index = 0; index < previous.GetSize(); ++index) {
			extended.Add(previous[index]);
			if(previous[index].idCommand == ID_FILE_VALIDATE) extended.Add(qualityButton);
		}
		m_aDefaultButtons.GetValueAt(defaultIndex) = extended;
	}
	for (size_t index = 0; index < kTableToolbarCommandCount; ++index)
	{
    m_table_toolbar_image_indices[index] = -1;
  }
  for (size_t index = 0; index < kTableToolbarCommandCount; ++index)
  {
    const TableToolbarCommand& command = kTableToolbarCommands[index];
		const int imageIndex = ToolbarFactory::AddBitmapFromModule(static_cast<HIMAGELIST>(m_commandToolbarImages), applicationModule, command.bitmapResourceId, qualityImageSize);
    m_table_toolbar_image_indices[index] = imageIndex;
    if (imageIndex < 0) continue;
    TBBUTTON button = {};
    button.iBitmap = imageIndex;
    button.idCommand = command.commandId;
    button.fsState = TBSTATE_ENABLED;
    button.fsStyle = TBSTYLE_BUTTON;
    button.iString = 1;
		AddToolbarButton(m_CmdToolbar, button, StripMenuMnemonics(FbeLoadRuntimeStringByKey(command.localizationKey, command.fallbackText)));
	}
	int fb2FileImages[_countof(kFb2FileCommandImages)] = {};
	for(size_t index = 0; index < _countof(kFb2FileCommandImages); ++index) {
		const auto& image = kFb2FileCommandImages[index];
		fb2FileImages[index] = AddFb2FileToolbarIcon(m_commandToolbarImages, applicationModule, image.resource, qualityImageSize);
		if(fb2FileImages[index] < 0) return -1;
		TBBUTTON button = {};
		button.iBitmap = fb2FileImages[index];
		button.idCommand = image.command;
		button.fsState = TBSTATE_ENABLED;
		button.fsStyle = BTNS_BUTTON;
		if(!AddToolbarButton(m_CmdToolbar, button, GetRuntimeToolbarToolTipText(image.command))) return -1;
		if(image.command == ID_FILE_MERGE_FB2) {
			const TBBUTTONS& catalog = m_aButtons.GetValueAt(m_aButtons.FindKey(m_CmdToolbar));
			button = catalog[catalog.GetSize() - 1];
			const int qualityPosition = m_CmdToolbar.CommandToIndex(ID_FILE_QUALITY_CHECK);
			if(qualityPosition >= 0) m_CmdToolbar.InsertButton(qualityPosition + 1, &button);
			if(defaultIndex >= 0) {
				const TBBUTTONS previous = m_aDefaultButtons.GetValueAt(defaultIndex);
				TBBUTTONS extended;
				for(int i = 0; i < previous.GetSize(); ++i) {
					extended.Add(previous[i]);
					if(previous[i].idCommand == ID_FILE_QUALITY_CHECK) extended.Add(button);
				}
				m_aDefaultButtons.GetValueAt(defaultIndex) = extended;
			}
		}
	}
	// Restore commands toolbar layout and position
	if (DeploymentContext::RegistryPersistenceAllowed())
		m_CmdToolbar.RestoreState(HKEY_CURRENT_USER, _Settings.GetKeyPath() + L"\\Toolbars", L"CommandToolbar");
	else
		RestorePortableToolbarLayout(m_CmdToolbar, false);
	for(size_t index = 0; index < _countof(kFb2FileCommandImages); ++index) {
		TBBUTTONINFO info = {};
		info.cbSize = sizeof(info);
		info.dwMask = TBIF_IMAGE;
		info.iImage = fb2FileImages[index];
		m_CmdToolbar.SetButtonInfo(kFb2FileCommandImages[index].command, &info);
	}
  for (size_t index = 0; index < kTableToolbarCommandCount; ++index)
  {
    if (m_table_toolbar_image_indices[index] < 0) continue;
    TBBUTTONINFO info = {};
    info.cbSize = sizeof(info);
    info.dwMask = TBIF_IMAGE;
    info.iImage = m_table_toolbar_image_indices[index];
    m_CmdToolbar.SetButtonInfo(kTableToolbarCommands[index].commandId, &info);
  }
  UIAddToolBar(m_CmdToolbar);

	CImageList scriptsImages;
	m_ScriptsToolbar = ToolbarFactory::CreateCommandToolbarCtrl(m_hWnd, scriptsImages, IDR_SCRIPTS,
		iconDpi, ATL_SIMPLE_TOOLBAR_PANE_STYLE | TBSTYLE_LIST | CCS_ADJUSTABLE, ATL_IDW_TOOLBAR, _Settings.GetScriptIconSize());
	if(!m_ScriptsToolbar) return -1;
	m_scriptsToolbarImages = scriptsImages.Detach();
	SetDialogFontForToolbarRow(m_ScriptsToolbar);
  m_ScriptsToolbar.SetExtendedStyle(TBSTYLE_EX_MIXEDBUTTONS | TBSTYLE_EX_DOUBLEBUFFER);
  InitToolBar(m_ScriptsToolbar, IDR_SCRIPTS);
	CImageList scriptsToolbarImages = m_ScriptsToolbar.GetImageList();
	m_scriptsToolbarBaseImageCount = scriptsToolbarImages ? scriptsToolbarImages.GetImageCount() : 0;
	::SetWindowSubclass(m_CmdToolbar, ToolbarCustomizeSubclassProc, 1, reinterpret_cast<DWORD_PTR>(this));
	::SetWindowSubclass(m_ScriptsToolbar, ToolbarCustomizeSubclassProc, 2, reinterpret_cast<DWORD_PTR>(this));
  UIAddToolBar(m_ScriptsToolbar);

	if(!m_contextAttributeBars.Create(m_hWnd))
		return -1;
	CreateSimpleReBar(ATL_SIMPLE_REBAR_NOBORDER_STYLE);
	AutoSizeToolbar(m_CmdToolbar);
	AutoSizeToolbar(m_ScriptsToolbar);
	AddSimpleReBarBand(hWndCmdBar, 0, TRUE, 0);
	AddSimpleReBarBand(m_CmdToolbar, 0, TRUE, 0, FALSE);
	AddSimpleReBarBand(m_ScriptsToolbar, 0, TRUE, 0, FALSE);
	AddSimpleReBarBand(m_contextAttributeBars.LinksBar(), 0, TRUE, 0, TRUE);
	AddSimpleReBarBand(m_contextAttributeBars.TableBar(), 0, TRUE, 0, TRUE);
	AddSimpleReBarBand(m_contextAttributeBars.TableBar2(), 0, TRUE, 0, TRUE);
	m_rebar = m_hWndToolBar;
	ApplyMainRebarTheme(m_rebar);
	ApplyMainMenuRebarBandTheme(m_rebar, hWndCmdBar);
	ApplyContextAttributeRebarBandTheme(m_rebar, m_contextAttributeBars);
	// Context bars own child ComboBox heights; synchronize their rebar bands after metrics.
	m_contextAttributeBars.NormalizeRebarBands(m_rebar);
	m_rebar.SendMessage(WM_SIZE);
	UpdateLayout();
	StartupTrace::Event(L"mainframe", L"M110", L"menus and toolbars created");

  // create status bar
  CreateSimpleStatusBar();
  m_status.SubclassWindow(m_hWndStatusBar);
	ThemeManager::ApplyToWindow(m_status);
	::SetWindowSubclass(m_status, StatusBarThemeProc, kStatusBarThemeSubclassId, 0);
  int panes[] =
  {
	  ID_DEFAULT_PANE,
	  ID_PANE_POSITION,
	  ID_PANE_SELECTION,
	  ID_PANE_CHAR,
	  ID_PANE_ENCODING,
	  ID_PANE_VALIDATION,
	  ID_PANE_INS
  };
  m_status.SetPanes(panes, sizeof(panes)/sizeof(panes[0]));
	m_status.SetFont(UiMetrics::DialogFont());
  m_current_dpi = GetWindowDpi(m_hWnd);
  m_status.SetPaneText(ID_PANE_POSITION, L"");
  m_status.SetPaneText(ID_PANE_SELECTION, L"");
  m_status.SetPaneText(ID_PANE_CHAR, L"");
  m_status.SetPaneText(ID_PANE_ENCODING, L"");
  m_status.SetPaneText(ID_PANE_VALIDATION, L"");

	// load insert/overwrite abbreviations
	FbeLoadString(_Module.GetResourceInstance(), IDS_PANE_INS, strINS, MAX_LOAD_STRING);
	FbeLoadString(_Module.GetResourceInstance(), IDS_PANE_OVR, strOVR, MAX_LOAD_STRING);
	UpdateStatusBar();

  // create splitter
  m_hWndClient = m_splitter.Create(m_hWnd,childBounds,NULL,WS_CHILD|WS_VISIBLE|WS_CLIPSIBLINGS|WS_CLIPCHILDREN);
  m_splitter.SetSplitterExtendedStyle(0);

  // The outer splitter remains responsible for the document tree. Its right
  // pane is a horizontal editor/results splitter so Find All never creates a
  // floating top-level window.
  m_editor_results_splitter.Create(m_splitter, childBounds, NULL, WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_CLIPCHILDREN);
  m_editor_results_splitter.SetSplitterExtendedStyle(SPLIT_BOTTOMALIGNED);

  // create splitter contents
//  m_document_tree.Create(m_splitter);
//  m_document_tree.SetTitle(L"Document Tree");
  StartupTrace::AppendTestStartupBreadcrumb("mshtml-view-create-start");
  m_view.Create(m_editor_results_splitter,childBounds,NULL,WS_CHILD|WS_VISIBLE|WS_CLIPSIBLINGS|WS_CLIPCHILDREN);
	StartupTrace::AppendTestStartupBreadcrumb("mshtml-view-create-complete");
	 m_find_results_pane.Create(m_editor_results_splitter, childBounds, NULL, WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_CLIPCHILDREN);

  // create a tree
  /*m_dummy_pane.Create(m_document_tree,rcDefault,NULL,WS_CHILD|WS_VISIBLE|WS_CLIPSIBLINGS|WS_CLIPCHILDREN,WS_EX_CLIENTEDGE);
  m_document_tree.SetClient(m_dummy_pane);
  m_document_tree.Create(m_dummy_pane, rcDefault);
  m_document_tree.SetBkColor(::GetSysColor(COLOR_WINDOW));
  m_dummy_pane.SetSplitterPane(0,m_document_tree);
  m_dummy_pane.SetSinglePaneMode(SPLIT_PANE_LEFT);*/

  // create a source view
	if(!m_source.Create(m_view))
		return -1;
  m_view.AttachWnd(m_source);
	m_source.ApplyConfiguration(BuildSourceEditorConfig());
  StartupTrace::Event(L"mainframe", L"M120", L"editor controls created");

  // initialize a new blank document
  StartupTrace::AppendTestStartupBreadcrumb("document-create-start");
  m_doc=new FB::Doc(*this);
  FB::Doc::m_active_doc = m_doc;
	StartupTrace::AppendTestStartupBreadcrumb("document-create-complete");
  bool start_with_params = false;
  CString startupFileName;
  // ????????? ???? ?? ????????? ??????, ???? ?? ??? ???????.
  if (_ARGV.GetSize()>0 && !_ARGV[0].IsEmpty())
  {
    const DWORD fullPathLength = ::GetFullPathName(_ARGV[0], 0, NULL, NULL);
    if (fullPathLength > 0)
    {
      LPTSTR fullPath = startupFileName.GetBuffer(fullPathLength);
      const DWORD written = ::GetFullPathName(_ARGV[0], fullPathLength, fullPath, NULL);
      startupFileName.ReleaseBuffer(written > 0 ? written : 0);
      if (written == 0)
        startupFileName = _ARGV[0];
    }
    else
      startupFileName = _ARGV[0];

	StartupTrace::AppendTestStartupBreadcrumb("document-open-request");
	StartupTrace::AppendTestStartupBreadcrumb("document-load-start");
	ResolvedOpenDocument startupResolved;
	const bool startupArchive = DetectDocumentContainerKind(startupFileName) != DocumentContainerKind::None;
	FbeArchive::Error startupArchiveError;
	const bool startupResolvedOk = !startupArchive || FbeArchiveUi::ResolveOpenRequest(startupFileName, startupResolved, NULL, &startupArchiveError);
	if (!startupResolvedOk && startupArchiveError.code != FbeArchive::ErrorCode::None)
		FbeArchiveUi::ShowError(m_hWnd, startupArchiveError);
	DocumentOpenSource startupSource = startupArchive ? DocumentOpenSource() : DocumentOpenSource::Normal(startupFileName);
	if (startupArchive) { startupSource.location = startupResolved.location; startupSource.rawBytes = startupResolved.rawBytes; }
    if (startupResolvedOk && DocumentLoader::Load(*m_doc, m_view, startupSource))
	{
		StartupTrace::AppendTestStartupBreadcrumb("document-load-complete");
      start_with_params = true;
	  if (startupArchive) m_document_session.OpenArchive(startupResolved.location); else m_document_session.OpenNormal(startupFileName, m_doc->GetDocumentFileType());
	}
    else
	{
		StartupTrace::AppendTestStartupBreadcrumb("document-load-complete");
		// added by SeNS: create blank document, and load incorrect XML to Scintilla
		delete m_doc;
		m_doc=new FB::Doc(*this);
		FB::Doc::m_active_doc = m_doc;
		if (!m_doc->CreateBlank(m_view)) return -1;
		m_document_session.NewDocument();
		m_bad_xml = true;
	}
  } else
  {
	if (!m_doc->CreateBlank(m_view)) return -1;
	m_document_session.NewDocument();
  }

  StartupTrace::Event(L"mainframe", L"M130", L"document content created");

  if (_Settings.FastMode()) {
		m_doc->SetFastMode(true);
		UISetCheck(ID_VIEW_FASTMODE, TRUE);
  } else
    m_doc->SetFastMode(false);

  AttachDocument(m_doc, start_with_params);
  if (!start_with_params) m_doc->PositionNewCaret();
	StartupTrace::AppendTestStartupBreadcrumb("document-attached");
  StartupTrace::Event(L"mainframe", L"M140", L"document attached");
  UISetCheck(ID_VIEW_BODY,1);

  StartupTrace::AppendTestStartupBreadcrumb("document-tree-create-start");
  // The title-less CPaneContainer wrapper internally supplies rcDefault.
  // Call the same ATL base with the effective child geometry instead.
  static_cast<ATL::CWindowImpl<CPaneContainer>&>(m_document_tree).Create(m_splitter,
    childBounds, NULL, WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | WS_CLIPCHILDREN);
	StartupTrace::AppendTestStartupBreadcrumb("document-tree-create-complete");
  StartupTrace::Event(L"mainframe", L"M150", L"document tree initialized");

  if (AU::_ARGS.start_in_desc_mode)
	ShowView(DESC);

  // init plugins&MRU list
  StartupTrace::AppendTestStartupBreadcrumb("plugins-init-start");
  // The unattended background regression exercises the live MSHTML document,
  // not plug-in discovery.  In its disposable portable runtime, avoid touching
  // the optional plug-in/script/MRU surface: hosted workers can block there
  // before the scenario message is posted.  Normal editor startup and every
  // other scenario retain the full initialization path.
  if (RuntimeTests::IsScenario(L"editor-background-runtime"))
  {
    StartupTrace::AppendTestStartupBreadcrumb("plugins-init-skipped-runtime-test");
  }
  else
  {
	InitializeExtensionUi();
  }
  StartupTrace::AppendTestStartupBreadcrumb("plugins-init-complete");
  StartupTrace::Event(L"mainframe", L"M160", L"plugins and MRU initialized");

  StartupTrace::AppendTestStartupBreadcrumb("mainframe-layout-start");
  // setup splitter
	 m_editor_results_splitter.SetSplitterPanes(m_view, m_find_results_pane);
	 m_editor_results_splitter.SetSinglePaneMode(SPLIT_PANE_LEFT);
  m_splitter.SetSplitterPanes(m_document_tree, m_editor_results_splitter);

  // hide elements
  if (_Settings.ViewStatusBar())
  {
	  UISetCheck(ID_VIEW_STATUS_BAR, 1);
  }
  else
  {
	  m_status.ShowWindow(SW_HIDE);
	  UISetCheck(ID_VIEW_STATUS_BAR, FALSE);
  }

  if (_Settings.ViewDocumentTree())
  {
	  UISetCheck(ID_VIEW_TREE, 1);
	  const auto view = m_editor_view_state.Current();
	  if (view == BODY || (view == DESC && _Settings.ShowTreeInDescription()))
		  RebuildDocumentTree();
  }
  else
  {
	  m_document_tree.ShowWindow(SW_HIDE);
	  UISetCheck(ID_VIEW_TREE, FALSE);
      m_splitter.SetSinglePaneMode(SPLIT_PANE_RIGHT);
  }

  // load toolbar settings
  for (int j=ATL_IDW_BAND_FIRST;j<ATL_IDW_BAND_FIRST+5;++j)
    UISetCheck(j,TRUE);
  REBARBANDINFO   rbi;
  memset(&rbi,0,sizeof(rbi));
  rbi.cbSize=sizeof(rbi);
  rbi.fMask=RBBIM_SIZE|RBBIM_STYLE;
  CString     tbs(_Settings.GetToolbarsSettings());
  const TCHAR *cp=tbs;
  bool restoredCustomBand = false;
  for (int bn=0;;) {
    const TCHAR	  *ce=_tcschr(cp,_T(';'));
    if (!ce)
      break;
    int id, style, cx;
    const CString entry(cp, static_cast<int>(ce - cp));
    if (_stscanf(entry,_T("%d,%d,%d"),&id,&style,&cx)!=3)
      break;
    cp=ce+1;
	const bool custom = id >= static_cast<int>(SCRIPT_TOOLBAR_BAND_ID_FIRST) && id <= static_cast<int>(SCRIPT_TOOLBAR_BAND_ID_LAST);
	if(custom) {
		const int styleOffset = entry.Find(L',') + 1;
		const int widthOffset = entry.Find(L',', styleOffset) + 1;
		const int keyOffset = entry.Find(L',', widthOffset);
		if(keyOffset < 0) continue;
		CString key = entry.Mid(keyOffset + 1);
		key.Replace(L"%3B", L";");
		key.Replace(L"%25", L"%");
		const ScriptToolbarRuntime* runtime = m_scriptToolbars.Find(key);
		if(!runtime || runtime->rebarBandId == 0 || !runtime->definition.visible) continue;
		id = runtime->rebarBandId;
		style &= ~RBBS_HIDDEN;
	}
    int idx=m_rebar.IdToIndex(id);
	if(idx < 0)
	  continue;
    if(!m_rebar.GetBandInfo(idx,&rbi)) continue;
    rbi.fStyle &= ~(RBBS_BREAK|RBBS_HIDDEN);
    style &= RBBS_BREAK|RBBS_HIDDEN;
    rbi.fStyle |= style;
    rbi.cx=cx;
    if(!m_rebar.SetBandInfo(idx,&rbi)) continue;
    if (idx!=bn)
      if(!m_rebar.MoveBand(idx,bn)) continue;
    UISetCheck(id,style & RBBS_HIDDEN ? FALSE : TRUE);
	++bn;
	restoredCustomBand = restoredCustomBand || custom;
  }
  if(!restoredCustomBand && m_scriptToolbars.Items().size() > 1) {
	std::vector<ScriptToolbarDefinition> definitions;
	for(const auto& runtime : m_scriptToolbars.Items()) definitions.push_back(runtime.definition);
	ReorderScriptToolbarRuntimeBands(definitions);
  }
  m_rebar.SendMessage(WM_SIZE);
  UpdateLayout();

  StartupTrace::AppendTestStartupBreadcrumb("mainframe-layout-complete");
  // register object for message filtering and idle updates
	StartupTrace::AppendTestStartupBreadcrumb("mainframe-message-hooks-start");
  CMessageLoop* pLoop = _Module.GetMessageLoop();
  ATLASSERT(pLoop != NULL);
  pLoop->AddMessageFilter(this);
  pLoop->AddIdleHandler(this);
	StartupTrace::AppendTestStartupBreadcrumb("mainframe-message-hooks-complete");

  CComPtr<IDropTarget> fileDrop;
  HRESULT dropRegistration = FbeShellDrop::FileDropTarget::Create(m_hWnd, nullptr, &fileDrop);
  if (SUCCEEDED(dropRegistration)) dropRegistration = ::RegisterDragDrop(m_hWnd, fileDrop);
  if (FAILED(dropRegistration))
    StartupTrace::HResult(L"window", L"W134", dropRegistration, L"Register frame drop target");
  ::DragAcceptFiles(m_hWnd, TRUE);

  // Modification by Pilgrim
  BOOL bVisible = _Settings.ViewDocumentTree();
  m_document_tree.ShowWindow(bVisible ? SW_SHOWNOACTIVATE : SW_HIDE);
  UISetCheck(ID_VIEW_TREE, bVisible);
  m_splitter.SetSinglePaneMode(bVisible ? SPLIT_PANE_NONE : SPLIT_PANE_RIGHT);

  if(start_with_params)
  {
	  if (m_document_session.Location().IsArchive()) FbeRecentDocuments::RememberArchiveMruRecord(m_recentDocuments.List(), m_document_session.Location());
	  else FbeRecentDocuments::RememberNormalMruRecord(m_recentDocuments.List(), startupFileName);
  	  if(_Settings.RestoreFilePosition())
	  {
			m_restore_pos_cmdline = true;
	  }
  }

  StartupTrace::AppendTestStartupBreadcrumb("keyboard-layout-start");
  // Change keyboard layout
  if (_Settings.GetChangeKeybLayout())
  {
	  CString layout = _Settings.GetKeyboardLayoutId();
	  if(layout.IsEmpty()) layout = ResolveLegacyKeyboardLayoutId(_Settings.GetKeybLayout()).c_str();
	  if(!layout.IsEmpty() && !LoadKeyboardLayout(layout, KLF_ACTIVATE))
		  StartupTrace::Warning(L"startup", L"ST126", L"Configured keyboard layout could not be loaded.");
	}
	StartupTrace::AppendTestStartupBreadcrumb("keyboard-layout-complete");

  // added by SeNS: create blank document, and load incorrect XML to Scintilla
  if (m_bad_xml)
	if (!LoadToScintilla(startupFileName)) return -1;

  // Added by SeNS
  StartupTrace::AppendTestStartupBreadcrumb("speller-init-start");
  if (m_Speller && m_Speller->Enabled())
  {
	if (!m_Speller->Available())
		UIEnable(ID_TOOLS_SPELLCHECK, false, true);
	else
		UIEnable(ID_TOOLS_SPELLCHECK, true, true);
	m_Speller->SetCheckRussianYoUsage(_Settings.GetCheckRussianYoUsage());
	m_Speller->SetHighlightMisspells(_Settings.GetHighlightMisspells());
  }
  else UIEnable(ID_TOOLS_SPELLCHECK, false, true);
	StartupTrace::AppendTestStartupBreadcrumb("speller-init-complete");

	// Restore scripts toolbar layout and position
	StartupTrace::AppendTestStartupBreadcrumb("scripts-toolbar-restore-start");
	RestorePortableToolbarLayout(m_ScriptsToolbar, true);
	StartupTrace::AppendTestStartupBreadcrumb("scripts-toolbar-restore-complete");

  g_hasPreviousDiagnosticCrash=false;
  if(m_diagnostic_crash_discovery.Start(true)) SetTimer(DIAGNOSTIC_DISCOVERY_TIMER_ID,100);
  StartupTrace::AppendTestStartupBreadcrumb("mainframe-finalize-start");
	ThemeManager::ApplyToWindow(m_hWnd);
	FontPreviewCoverage::Install(m_hWnd, []() -> FontPreviewCoverage::Palette {
		if(!ThemeManager::UsesPaletteSurface()) return {};
		return {ThemeManager::Brush(THEME_COLOR_SELECTION_BACKGROUND), ThemeManager::SelectionTextColor(),
			ThemeManager::ControlColor(), ThemeManager::TextColor()};
	}, [](wchar_t* buffer, int capacity) {
		::lstrcpynW(buffer, FbeLoadRuntimeStringByKey(L"fbe.font_preview.partial_cyrillic",
			L"This font supports only part of the Russian alphabet."), capacity);
	});
  m_need_title_update = true;
	StartupTrace::AppendTestStartupBreadcrumb("mainframe-finalize-complete");
  StartupTrace::Event(L"mainframe", L"M199", L"OnCreate completed");
	StartupTrace::AppendTestStartupBreadcrumb("mainframe-ui-create-complete");
	StartupTrace::AppendTestStartupBreadcrumb("mainframe-oncreate-exit");
  return 0;
}

LRESULT CMainFrame::OnDestroy(UINT /* unused: uMsg */, WPARAM /* unused: wParam */, LPARAM /* unused: lParam */, BOOL& bHandled)
{
    CloseModelessControllers();
    ::RevokeDragDrop(m_hWnd);
    MSG pendingDrop{};
    while (::PeekMessageW(&pendingDrop, m_hWnd, WM_DROPFILES, WM_DROPFILES, PM_REMOVE))
        ::DragFinish(reinterpret_cast<HDROP>(pendingDrop.wParam));
    FontPreviewCoverage::Uninstall(m_hWnd);
    FbeScripts::Status::Invalidate(m_hWnd);
    m_ui_watchdog.Stop();
    KillTimer(DIAGNOSTIC_DISCOVERY_TIMER_ID);
    m_diagnostic_crash_discovery.Stop();
	HideCaretMarker();
	if(m_script_card_window.IsWindow()) m_script_card_window.DestroyWindow();
	if (m_clipboard_listener_registered)
	{
		::RemoveClipboardFormatListener(m_hWnd);
		m_clipboard_listener_registered = false;
	}
	::RemoveWindowSubclass(m_hWnd, MainMenuBarThemeProc, kMainMenuBarThemeSubclassId);
	if(::IsWindow(m_MenuBar))
		::RemoveWindowSubclass(m_MenuBar, MainMenuBarWindowThemeProc, kMainMenuBarWindowThemeSubclassId);
	if(::IsWindow(m_CmdToolbar)) ::RemoveWindowSubclass(m_CmdToolbar, ToolbarCustomizeSubclassProc, 1);
	if(::IsWindow(m_ScriptsToolbar)) ::RemoveWindowSubclass(m_ScriptsToolbar, ToolbarCustomizeSubclassProc, 2);
	if(::IsWindow(m_status)) ::RemoveWindowSubclass(m_status, StatusBarThemeProc, kStatusBarThemeSubclassId);
	ReleaseOwnedNativeMenuBitmaps();
	g_rebarBaseStyles.erase(m_rebar);
	g_rebarBaseBandStyles.erase(m_rebar);
	m_source.Destroy();
  KillTimer(RECOVERY_TIMER_ID);
  DestroyAcceleratorTable(m_hAccel);
	m_contextAttributeBars.Destroy();
	if (::IsWindow(m_CmdToolbar)) m_CmdToolbar.SetImageList(NULL);
	m_commandToolbarImages.Destroy();
	if (::IsWindow(m_ScriptsToolbar)) m_ScriptsToolbar.SetImageList(NULL);
	if(m_scriptsToolbarImages != NULL) { ::ImageList_Destroy(m_scriptsToolbarImages); m_scriptsToolbarImages = NULL; }
	for(size_t index = 0; index < m_scriptToolbars.Items().size(); ++index)
	{
		ScriptToolbarRuntime& runtime = m_scriptToolbars.Items()[index];
		if(runtime.definition.id == L"scripts-main") continue;
		if(::IsWindow(runtime.window)) ::SendMessage(runtime.window, TB_SETIMAGELIST, 0, 0);
		if(runtime.images != NULL) { ::ImageList_Destroy(runtime.images); runtime.images = NULL; }
	}
	// WTL's default CFrameWindowImpl handler posts WM_QUIT with code 1 for
	// every top-level window.  A normal editor close, including a successful
	// unattended Save, is a successful process termination.
	::PostQuitMessage(0);
	bHandled=TRUE;
  return 0;
}

LRESULT CMainFrame::OnClipboardUpdate(UINT, WPARAM, LPARAM, BOOL&)
{
	RefreshClipboardState();
	UpdateClipboardCommands();
	InvalidateUi(UiDirtyClipboard | UiDirtyToolbar);
	return 0;
}

LRESULT CMainFrame::OnBodyScroll(UINT, WPARAM, LPARAM, BOOL&)
{
	HideCaretMarker();
	// This notification comes from the real post-scroll MSHTML event.  Do not
	// turn scrolling into a selection or command-state update.
	InvalidateUi(UiDirtyScroll);
	return 0;
}

LRESULT CMainFrame::OnDescriptionFormChanged(UINT, WPARAM, LPARAM, BOOL&)
{
	// The view has observed an actual editable-form mutation.  Keep title and
	// save state event-driven instead of polling IHTMLInputTextElement::value.
	m_need_title_update = true;
	MarkRecoveryDirty();
	InvalidateUi(UiDirtyDocument | UiDirtyToolbar | UiDirtyStatus);
	return 0;
}

LRESULT CMainFrame::OnDescriptionFocusChanged(UINT, WPARAM, LPARAM, BOOL&)
{
	UpdateClipboardCommands();
	InvalidateUi(UiDirtyToolbar);
	return 0;
}

LRESULT CMainFrame::OnQueryEndSession(UINT, WPARAM, LPARAM, BOOL&)
{
    m_ui_watchdog.Pause();
	HideCaretMarker();
	SaveRecoveryNow();
	return TRUE;
}

LRESULT CMainFrame::OnEndSession(UINT, WPARAM wParam, LPARAM, BOOL&)
{
    if(wParam) m_ui_watchdog.Stop(); else m_ui_watchdog.Resume();
	if(wParam) HideCaretMarker();
	if (wParam)
	{
		SaveRecoveryNow();
		KillTimer(RECOVERY_TIMER_ID);
	}
	return 0;
}
void CMainFrame::PersistProfileState()
{
	_Settings.SetViewStatusBar(m_status.IsWindowVisible() != 0);
    _Settings.SetSplitterPos(m_splitter.GetSplitterPos());
	if (m_editor_results_splitter.IsWindow() && m_editor_results_splitter.GetSinglePaneMode() == SPLIT_PANE_NONE)
	{
		RECT resultsClient = {}; m_editor_results_splitter.GetClientRect(&resultsClient);
		const int height = resultsClient.bottom - m_editor_results_splitter.GetSplitterPos();
		if (height > 0) _Settings.SetFindResultsPaneHeight(MulDiv(height, 96, m_current_dpi ? m_current_dpi : 96));
	}
    WINDOWPLACEMENT wpl;
    wpl.length=sizeof(wpl);
    GetWindowPlacement(&wpl);
	_Settings.SetWindowPosition(wpl);
	if (DeploymentContext::RegistryPersistenceAllowed())
		FbeRecentDocuments::WriteRegistryMruWithoutArchive(m_recentDocuments.List(), _Settings.GetKeyPath());
	if (!DeploymentContext::RegistryPersistenceAllowed() ||
		::GetFileAttributesW(U::GetSettingsDir() + L"MRU.xml") != INVALID_FILE_ATTRIBUTES)
		FbeRecentDocuments::WritePortableMru(m_recentDocuments.List());
	// Save toolbar layout
	if (DeploymentContext::RegistryPersistenceAllowed())
	{
		m_CmdToolbar.SaveState(HKEY_CURRENT_USER, _Settings.GetKeyPath() + L"\\Toolbars", L"CommandToolbar");
	}
	SavePortableToolbarLayout();

	CString toolbarBands = CaptureToolbarBandSettings();
	_Settings.SetToolbarsSettings(toolbarBands);
	_Settings.SaveHotkeyGroups();
	_Settings.SaveWords();
}

LRESULT CMainFrame::OnClose(UINT /*uMsg*/, WPARAM /*wParam*/, LPARAM /*lParam*/, BOOL& /*bHandled*/)
{
  if (m_closing_modeless_controllers) return 0;
  if (m_pruning_modeless_controllers) {
    m_editor_close_after_modeless_poll = true;
    return 0;
  }
  if (m_document_close_active || !FbeScripts::ExecutionContexts().empty() || m_automation_controller_token) return 0;
  if (m_doc && m_doc->RecoverySnapshotInProgress() && m_script_exit_mode == FbeScripts::SaveMode::None) return 0;
  const auto scriptMode = m_script_exit_mode;
  m_script_exit_mode = FbeScripts::SaveMode::None;
  const bool scriptExit = scriptMode != FbeScripts::SaveMode::None;
  if (scriptExit) {
    HRESULT result = CheckAutomationTransition();
    if (SUCCEEDED(result)) {
      FbeScripts::ScriptExecutionScope scope(CString{});
      m_document_close_active = true;
      struct ExitCheck { bool& active; ~ExitCheck() { active = false; } } check{m_document_close_active};
      result = ResolveAutomationSaveMode(scriptMode);
    }
    if (FAILED(result)) {
      const bool saved = result == FbeScripts::SavedWithPendingState;
      StartupTrace::HResult(L"script-api", L"SA173", result,
          saved ? FbeScripts::SavedWithPendingStateMessage : L"Deferred ExitApplication cancelled");
      CString message;
      if (saved) message = FbeScripts::SavedWithPendingStateMessage;
      else message.Format(L"ExitApplication: 0x%08lX", static_cast<unsigned long>(result));
      SetTransientStatus(message);
      return 0;
    }
  }
    m_ui_watchdog.Pause();
	HideCaretMarker();
  // Batch jobs have neither an operator nor an interactive close contract.
  // Their individual scenario handlers have already saved or recorded failure
  // before posting WM_CLOSE, so never let DiscardChanges() show a modal prompt.
  // The save-decision close regression deliberately exercises that prompt.
	wchar_t testMode[4] = {};
	const bool unattendedTest = ::GetEnvironmentVariable(L"FBE_NEXT_TEST_MODE", testMode, _countof(testMode)) == 1 && testMode[0] == L'1' &&
		!RuntimeTests::IsScenario(L"save-decision-quit-close") &&
        !RuntimeTests::IsScenario(L"save-decision-reentrant-close");
	const bool unattendedBatch = !AU::_ARGS.source_memory_benchmark_path.IsEmpty() &&
		!RuntimeTests::IsScenario(L"save-decision-quit-close") &&
        !RuntimeTests::IsScenario(L"save-decision-reentrant-close");
	if (scriptExit || unattendedTest || unattendedBatch || DiscardChanges())
  {
    CloseModelessControllers();
    m_ui_watchdog.Stop();
	m_recovery.DeleteIfWritten();
	// added by SeNS
	if (m_Speller)
	{
		m_Speller->EndDocumentCheck();
		m_Speller->SetEnabled(false);
	}
    PersistProfileState();
    _Settings.Save();
	_Settings.Close();

	DefWindowProc(WM_CLOSE,0,0);
	// A handled, successful close must not be reported as a process failure.
	// In particular, unattended Save/benchmark runs use WM_CLOSE to finish.
	return 0;
  }
  m_ui_watchdog.Resume();
  return 0;
}

void CMainFrame::ReportRecoveryFailure()
{
    const CString message(FbeLoadRuntimeStringByKey(L"fbe.recovery.save_failed",
        L"Recovery could not be updated. The previous recovery copy, if any, was preserved."));
    ::SendMessage(m_hWnd, AU::WM_SETSTATUSTEXT, 0, reinterpret_cast<LPARAM>(message.GetString()));
}

bool CMainFrame::SaveRecoveryNow(bool forceBinary)
{
	// Detect binary-only edits even in forced shutdown paths; never copy a
    // complete Scintilla buffer for a clean document with unchanged binary.
    if (!m_doc) return true;
    FB::Doc::RecoveryBinarySnapshot binaryBefore;
    if (!m_doc->CaptureRecoveryBinaries(binaryBefore)) { ReportRecoveryFailure(); return false; }
    const GUID identityBefore = m_doc->ClipboardIdentity();
    const ULONGLONG generationBefore = m_recovery_generation;
    const bool binaryChanged = !m_recoveryBinaryValid || m_recoveryBinaryIdentity != identityBefore ||
        !FB::Doc::SameRecoveryBinaries(m_recoveryBinarySnapshot, binaryBefore);
    const bool documentChanged = DocChanged();
	if (!documentChanged && !forceBinary && !binaryChanged)
	{
		++g_recoveryDiagnostics.skippedClean;
		g_recoveryDiagnostics.Report();
		return true;
	}
	++g_recoveryDiagnostics.attempts;
	std::vector<char> sourceText;
	const bool sourceActive = IsSourceActive();
	if (sourceActive)
	{
		const LRESULT textLength = m_source.SendMessage(SCI_GETLENGTH);
		sourceText.resize(static_cast<size_t>(textLength) + 1);
		m_source.SendMessage(SCI_GETTEXT, textLength + 1, reinterpret_cast<LPARAM>(sourceText.data()));
	}
	FbeRecovery::SnapshotRequest request; request.documentChanged = documentChanged || forceBinary || binaryChanged; request.sourceActive = sourceActive; request.sourceXmlInvalid = m_bad_xml;
	request.sourceText = sourceText.empty() ? NULL : sourceText.data(); request.sourceTextLength = sourceText.empty() ? 0 : sourceText.size() - 1; request.location = m_document_session.Location();
	const bool saved = m_doc && m_recovery.Save(*m_doc, request);
	if (saved)
	{
		if (m_doc && m_doc->ClipboardIdentity() == identityBefore) {
            m_recovery_saved_generation = generationBefore;
            m_recovery_typing_deadline = 0;
            m_recoveryBinarySnapshot.swap(binaryBefore);
            m_recoveryBinaryIdentity = identityBefore;
            m_recoveryBinaryValid = true;
        }
		++g_recoveryDiagnostics.written;
	} else ReportRecoveryFailure();
	g_recoveryDiagnostics.Report();
	return saved;
}

void CMainFrame::MarkRecoveryDirty()
{
	++m_recovery_generation;
	m_recovery_last_edit_tick = ::GetTickCount();
}

bool CMainFrame::TryAutoRecovery()
{
    using FbeRecovery::BackgroundResult;
    const bool applicable = m_doc && m_document_session.HasDocument() &&
        m_doc->ClipboardIdentity() == m_backgroundRecoveryIdentity;
    // During UI-only preparation a newer edit or switch to Source invalidates
    // the initial live state. After the worker starts, the earlier immutable
    // snapshot can still be published and its newer generation rescheduled.
    const bool preparationApplicable = applicable && m_recovery_generation == m_backgroundRecoveryGeneration &&
        !IsSourceActive() && !m_bad_xml;
    const auto background = m_recovery.FinishBackground(applicable, m_document_session.Location(), preparationApplicable);
    if (background != BackgroundResult::Pending && StartupTrace::Enabled()) {
        switch (background) {
        case BackgroundResult::Idle: StartupTrace::Event(L"recovery", L"R140", L"timer finish idle"); break;
        case BackgroundResult::Saved: StartupTrace::Event(L"recovery", L"R141", L"timer published"); break;
        case BackgroundResult::Failed: StartupTrace::Event(L"recovery", L"R142", L"timer background failed"); break;
        case BackgroundResult::Discarded: StartupTrace::Event(L"recovery", L"R143", L"timer background discarded"); break;
        default: break;
        }
    }
    if (background == BackgroundResult::Pending) {
        SetTimer(RECOVERY_TIMER_ID, RECOVERY_BACKGROUND_POLL_MS);
        return true;
    }
    if (background == BackgroundResult::Saved) {
        m_recovery_saved_generation = m_backgroundRecoveryGeneration;
        m_recoveryBinarySnapshot.swap(m_backgroundRecoveryBinaries);
        m_recoveryBinaryIdentity = m_backgroundRecoveryIdentity;
        m_recoveryBinaryValid = true;
        ++g_recoveryDiagnostics.written;
        g_recoveryDiagnostics.Report();
    }
    m_backgroundRecoveryBinaries.clear();
    m_backgroundRecoveryIdentity = GUID_NULL;
    if (background == BackgroundResult::Saved || background == BackgroundResult::Failed) {
        if (background == BackgroundResult::Failed) ReportRecoveryFailure();
        const bool newerRevision = background == BackgroundResult::Saved &&
            m_recovery_generation != m_recovery_saved_generation;
        SetTimer(RECOVERY_TIMER_ID, newerRevision ? RECOVERY_TYPING_DEBOUNCE_MS : RECOVERY_INTERVAL_MS);
        return background == BackgroundResult::Saved;
    }
    // A successful Save may have left an owned snapshot temporarily locked,
    // even if the current document is clean or has already been closed.
    if (!m_recovery.RetryPendingCleanup()) {
        StartupTrace::Event(L"recovery", L"R144", L"timer cleanup blocked");
        ReportRecoveryFailure();
        SetTimer(RECOVERY_TIMER_ID, RECOVERY_INTERVAL_MS);
        return false;
    }
    if (!m_doc || !m_document_session.HasDocument()) {
        SetTimer(RECOVERY_TIMER_ID, RECOVERY_INTERVAL_MS);
        return true;
    }
    FB::Doc::RecoveryBinarySnapshot current;
    StartupTrace::Event(L"recovery", L"R145", L"timer binary capture started");
    const bool captured = m_doc->CaptureRecoveryBinaries(current);
    StartupTrace::Event(L"recovery", captured ? L"R146" : L"R147", L"timer binary capture result");
    const bool binaryChanged = !captured || !m_recoveryBinaryValid ||
        m_recoveryBinaryIdentity != m_doc->ClipboardIdentity() ||
        !FB::Doc::SameRecoveryBinaries(m_recoveryBinarySnapshot, current);
	if (!DocChanged() && !binaryChanged)
	{
        StartupTrace::Event(L"recovery", L"R148", L"timer clean document");
		m_recovery_typing_deadline = 0;
		++g_recoveryDiagnostics.skippedClean;
		g_recoveryDiagnostics.Report();
		SetTimer(RECOVERY_TIMER_ID, RECOVERY_INTERVAL_MS);
		return true;
	}
	if (m_recovery_generation == m_recovery_saved_generation && !binaryChanged)
	{
        StartupTrace::Event(L"recovery", L"R149", L"timer generation unchanged");
		m_recovery_typing_deadline = 0;
		SetTimer(RECOVERY_TIMER_ID, RECOVERY_INTERVAL_MS);
		return true;
	}
	const DWORD sinceEdit = ::GetTickCount() - m_recovery_last_edit_tick;
	if (m_recovery_last_edit_tick != 0 && sinceEdit < RECOVERY_TYPING_DEBOUNCE_MS)
	{
		const ULONGLONG now = ::GetTickCount64();
		if (!m_recovery_typing_deadline)
			m_recovery_typing_deadline = now + RECOVERY_MAX_TYPING_DEFERRAL_MS;
		if (now < m_recovery_typing_deadline)
		{
			++g_recoveryDiagnostics.deferredTyping;
			g_recoveryDiagnostics.Report();
			const UINT debounceRemaining = RECOVERY_TYPING_DEBOUNCE_MS - sinceEdit;
			const UINT remaining = (std::min)(debounceRemaining, static_cast<UINT>(m_recovery_typing_deadline - now));
			SetTimer(RECOVERY_TIMER_ID, (std::max)(1U, remaining));
			return true;
		}
	}
	m_recovery_typing_deadline = 0;
	if (IsSourceActive() || m_bad_xml) {
		const bool saved = SaveRecoveryNow(binaryChanged);
		SetTimer(RECOVERY_TIMER_ID, RECOVERY_INTERVAL_MS);
		return saved;
	}
	++g_recoveryDiagnostics.attempts;
	const GUID identity = m_doc->ClipboardIdentity();
	const ULONGLONG generation = m_recovery_generation;
	StartupTrace::Event(L"recovery", L"R150", L"timer begin background");
	const bool started = captured && m_recovery.BeginBackground(*m_doc, m_document_session.Location());
	StartupTrace::Event(L"recovery", started ? L"R151" : L"R152", L"timer background start result");
	if (started) {
		m_backgroundRecoveryBinaries.swap(current);
		m_backgroundRecoveryIdentity = identity;
		m_backgroundRecoveryGeneration = generation;
	} else ReportRecoveryFailure();
	g_recoveryDiagnostics.Report();
	SetTimer(RECOVERY_TIMER_ID, started ? RECOVERY_BACKGROUND_POLL_MS : RECOVERY_INTERVAL_MS);
	return started;
}
void CMainFrame::TryRestoreRecovery()
{
	// Unattended runtime scenarios must not inherit or prompt for a previous
	// session.  The two recovery scenarios below are the sole explicit tests of
	// this UI path and retain its production behavior.
	wchar_t testMode[4] = {};
	const bool unattendedTest = ::GetEnvironmentVariable(L"FBE_NEXT_TEST_MODE", testMode, _countof(testMode)) == 1 && testMode[0] == L'1';
	// -b runs an unattended batch job.  A recovery prompt would leave that job
	// blocked forever, and the document passed on its command line is already
	// the caller's explicit recovery choice.
	const bool unattendedBatch = !AU::_ARGS.source_memory_benchmark_path.IsEmpty();
	if ((unattendedTest || unattendedBatch) && !RuntimeTests::IsScenario(L"archive-recovery-verify") && !RuntimeTests::IsScenario(L"archive-recovery-external-verify") && !RuntimeTests::IsScenario(L"normal-recovery-verify") && !RuntimeTests::IsScenario(L"recovery-mismatch-verify") && !RuntimeTests::IsScenario(L"recovery-mismatch-verify-old") && !RuntimeTests::IsScenario(L"recovery-mismatch-verify-old-standalone") && !RuntimeTests::IsScenario(L"recovery-cleanup-verify"))
		return;
	FbeRecovery::RestoreCandidate candidate;
	if (!m_recovery.GetRestoreCandidate(_ARGV.GetSize() > 0, candidate)) return;

	if (!RuntimeTests::IsScenario(L"archive-recovery-verify") && !RuntimeTests::IsScenario(L"archive-recovery-external-verify") && !RuntimeTests::IsScenario(L"normal-recovery-verify") && !RuntimeTests::IsScenario(L"recovery-mismatch-verify") && !RuntimeTests::IsScenario(L"recovery-mismatch-verify-old") && !RuntimeTests::IsScenario(L"recovery-mismatch-verify-old-standalone") && !RuntimeTests::IsScenario(L"recovery-cleanup-verify") && U::MessageBox(MB_YESNO | MB_ICONQUESTION, IDS_RECOVERY_CAPTION, IDS_RECOVERY_MSG) != IDYES)
		return;

	// The recovery prompt can outlive the snapshot it described. Revalidate
	// the captured pair after consent and keep publications excluded while its
	// bytes are loaded and the matching archive identity is installed.
	CHandle restoreLease;
	if (!m_recovery.AcquireRestoreLease(candidate, restoreLease)) {
		try { StartupTrace::Warning(L"recovery", L"R137", L"restore deferred: snapshot identity changed or transaction busy"); }
		catch (...) {} // A deferred restore must leave startup usable even under memory pressure.
		return;
	}

	// Recovery replaces the startup document before it is ever shown to the
	// user.  MSHTML can report that disposable document dirty while it finishes
	// initialization; it must not turn recovery into a Save prompt.
	if (m_doc) m_doc->MarkSavePoint();
	if (IsSourceActive()) m_source.SendMessage(SCI_SETSAVEPOINT);
	if (LoadFile(candidate.snapshotPath) == OK)
	{
		m_recovery.CommitRestoredIdentity(*m_doc, m_document_session, candidate);
		// CompleteRestore revalidates ownership under a fresh lock. Release the
		// loading lease first; a later replacement must not be adopted for cleanup.
		restoreLease.Close();
		m_doc->ResetSavePoint();
		if (m_bad_xml)
			m_bad_filename = L"Untitled.fb2";
		m_recovery.CompleteRestore(candidate);
	}
}

LRESULT CMainFrame::OnFontChange(UINT, WPARAM, LPARAM, BOOL& handled)
{
	EditorFontFamilies::Invalidate();
	FontPreviewCoverage::Invalidate(m_hWnd);
	handled = FALSE;
	return 0;
}

LRESULT CMainFrame::OnSettingChange(UINT message, WPARAM, LPARAM, BOOL&)
{
	if(message == WM_SETTINGCHANGE) UiMetrics::InvalidateSystemFonts();
	ThemeManager::RefreshSystemTheme();
	UiMetrics::UpdateForWindow(m_hWnd);
	if (::IsWindow(m_MenuBar)) m_MenuBar.ApplyUiFont();
	if (::IsWindow(m_CmdToolbar)) { SetDialogFontForToolbarRow(m_CmdToolbar); AutoSizeToolbar(m_CmdToolbar); }
	if (::IsWindow(m_ScriptsToolbar)) { SetDialogFontForToolbarRow(m_ScriptsToolbar); AutoSizeToolbar(m_ScriptsToolbar); }
	for(const auto& runtime : m_scriptToolbars.Items())
		if(::IsWindow(runtime.window)) { SetDialogFontForToolbarRow(runtime.window); AutoSizeToolbar(runtime.window); }
	if(message == WM_SETTINGCHANGE && m_find_results_pane.IsWindow()) m_find_results_pane.ApplyDpi();
	m_contextAttributeBars.UpdateMetrics();
	if (::IsWindow(m_rebar)) m_contextAttributeBars.NormalizeRebarBands(m_rebar);
	if (::IsWindow(m_rebar)) m_rebar.SendMessage(WM_SIZE);
	UpdateLayout();
	if (::IsWindow(m_hWndStatusBar)) m_status.SetFont(UiMetrics::DialogFont());
	if (m_doc)
		m_doc->ApplyThemeAppearance();
	if (m_source.IsWindow())
	{
		m_source.UpdateMetrics(BuildSourceEditorConfig());
		m_source.SendMessage(SCI_COLOURISE, 0, -1);
	}
	if (m_document_tree.IsWindow())
	{
		if (m_document_tree.m_tree.IsWindow())
			m_document_tree.m_tree.UpdateDpiMetrics();
		if (m_document_tree.m_tree.m_tree.IsWindow())
			m_document_tree.m_tree.m_tree.SetBkColor(ThemeManager::WindowColor());
	}
	RedrawWindow(NULL, NULL, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_FRAME);
	if (m_doc && !m_document_session.HasDocument()) PresentClosedDocument();
	return 0;
}
void CMainFrame::UpdateTableCommandState()
{
	const bool body = m_editor_view_state.Current() == BODY && m_doc != NULL;
	MSHTML::IHTMLElementPtr currentCell(body ? MSHTML::IHTMLElementPtr(FbeTable::FindTableCell(m_selection_context.tableCell)) : MSHTML::IHTMLElementPtr());
	FbeTable::Grid grid;
	const bool validCell = currentCell && FbeTable::BuildGrid(FbeTable::FindTableElement(currentCell), grid) && FbeTable::FindCell(grid, currentCell) >= 0;
	const bool canDeleteRow = validCell && grid.rows.size() > 1;
	const bool canDeleteColumn = validCell && grid.columns > 1;
	bool hasTd = false, hasTh = false;
	if(validCell)
	{
		std::vector<MSHTML::IHTMLElementPtr> cells;
		auto& view = m_doc->m_body;
		if(view.m_table_logical_selection) cells = view.m_table_selection_cells;
		else if(!FbeTable::GetSelectedCells(view.Document(), currentCell, cells)) cells.push_back(currentCell);
		for(size_t index = 0; index < cells.size(); ++index)
		{
			const CString tag(cells[index] ? static_cast<LPCWSTR>(cells[index]->tagName) : L"");
			hasTd = hasTd || tag.CompareNoCase(L"TD") == 0;
			hasTh = hasTh || tag.CompareNoCase(L"TH") == 0;
		}
	}
	UIEnable(ID_TABLE_INSERT_ROW_ABOVE, validCell); UIEnable(ID_TABLE_INSERT_ROW_BELOW, validCell);
	UIEnable(ID_TABLE_DELETE_TABLE, validCell);
	UIEnable(ID_TABLE_DELETE_ROW, canDeleteRow);
	UIEnable(ID_TABLE_INSERT_COLUMN_LEFT, validCell); UIEnable(ID_TABLE_INSERT_COLUMN_RIGHT, validCell);
	UIEnable(ID_TABLE_DELETE_COLUMN, canDeleteColumn);
	UIEnable(ID_TABLE_TOGGLE_HEADER_CELL, validCell);
	UIEnable(ID_TABLE_MAKE_HEADER_CELLS, hasTd); UIEnable(ID_TABLE_MAKE_NORMAL_CELLS, hasTh);
}

bool CMainFrame::RebuildCommandToolbarImages(UINT dpi)
{
    if(!m_CmdToolbar.IsWindow()) return false;
    dpi = _Settings.InterfaceIconDpi(dpi);
    struct PreparedImages {
        CImageList images;
        ~PreparedImages() { if(images) images.Destroy(); }
    } prepared;
    CImageList& replacement=prepared.images;
    if(ToolbarFactory::RebuildFailurePoint()==ToolbarFactory::RebuildFailure::Create ||
        !ToolbarFactory::CreateCommandToolbarImages(replacement,IDR_MAINFRAME,dpi,_Settings.GetMainToolbarIconSize())) return false;
    const HINSTANCE module=ATL::_AtlBaseModule.GetModuleInstance();
    const int imageSize=UiMetrics::ScaleForDpi(_Settings.GetMainToolbarIconSize(),dpi ? dpi : 96);
    const int qualityImage=AddFb2FileToolbarIcon(replacement, module, IDI_FB2_QUALITY, imageSize);
    if(qualityImage<0) return false;
    std::vector<int> imageIndices(kTableToolbarCommandCount);
    for(size_t i=0;i<kTableToolbarCommandCount;++i) {
        imageIndices[i]=ToolbarFactory::AddBitmapFromModule(replacement,module,kTableToolbarCommands[i].bitmapResourceId,imageSize);
        if(imageIndices[i]<0) return false;
    }
    int fb2FileImages[_countof(kFb2FileCommandImages)] = {};
    for(size_t i = 0; i < _countof(kFb2FileCommandImages); ++i) {
        fb2FileImages[i] = AddFb2FileToolbarIcon(replacement, module, kFb2FileCommandImages[i].resource, imageSize);
        if(fb2FileImages[i] < 0) return false;
    }
    if(ToolbarFactory::RebuildFailurePoint()==ToolbarFactory::RebuildFailure::Prepared) return false;
    const HIMAGELIST oldImages=m_commandToolbarImages,previous=m_CmdToolbar.GetImageList(),next=replacement;
    int oldWidth=0,oldHeight=0;
    if(!::ImageList_GetIconSize(oldImages,&oldWidth,&oldHeight)) return false;
    const LRESULT oldButtonSize=m_CmdToolbar.SendMessage(TB_GETBUTTONSIZE);
    std::vector<TBBUTTON> buttons;
    for(int i=0;i<m_CmdToolbar.GetButtonCount();++i) { TBBUTTON button={};if(!m_CmdToolbar.GetButton(i,&button))return false;buttons.push_back(button); }
    RECT oldBounds={};m_CmdToolbar.GetWindowRect(&oldBounds);::MapWindowPoints(NULL,::GetParent(m_CmdToolbar),reinterpret_cast<POINT*>(&oldBounds),2);
    int bandIndex=-1;REBARBANDINFO oldBand={};oldBand.cbSize=sizeof(oldBand);oldBand.fMask=RBBIM_CHILD|RBBIM_CHILDSIZE;
    if(m_rebar.IsWindow()) for(int i=0;i<static_cast<int>(m_rebar.GetBandCount());++i) {
        if(m_rebar.GetBandInfo(i,&oldBand)&&oldBand.hwndChild==m_CmdToolbar) {bandIndex=i;break;}
    }
    auto rollback=[&]() {
        m_CmdToolbar.SetImageList(NULL);
        const bool detached=m_CmdToolbar.GetImageList()==NULL;
        bool restored=detached;
        if(detached) {
            restored=(m_CmdToolbar.SendMessage(TB_SETBITMAPSIZE,0,MAKELPARAM(oldWidth,oldHeight))!=FALSE)&&restored;
            restored=(m_CmdToolbar.SendMessage(TB_SETBUTTONSIZE,0,oldButtonSize)!=FALSE)&&restored;
        }
        m_CmdToolbar.SetImageList(previous);
        restored=(m_CmdToolbar.GetImageList()==previous)&&restored;
        for(const auto& button:buttons) if(!(button.fsStyle&BTNS_SEP)) {
            TBBUTTONINFO info={};info.cbSize=sizeof(info);info.dwMask=TBIF_IMAGE|TBIF_STATE;info.iImage=button.iBitmap;info.fsState=button.fsState;
            restored=(m_CmdToolbar.SetButtonInfo(button.idCommand,&info)!=FALSE)&&restored;
        }
        if(bandIndex>=0) {oldBand.fMask=RBBIM_CHILDSIZE;restored=(m_rebar.SetBandInfo(bandIndex,&oldBand)!=FALSE)&&restored;m_rebar.SendMessage(WM_SIZE);}
        restored=(m_CmdToolbar.SetWindowPos(NULL,oldBounds.left,oldBounds.top,oldBounds.right-oldBounds.left,oldBounds.bottom-oldBounds.top,SWP_NOZORDER|SWP_NOACTIVATE)!=FALSE)&&restored;
        // Only the HWND's read-back determines which owned list must survive.
        // Never destroy a replacement still referenced by the native control.
        if(m_CmdToolbar.GetImageList()==next) {
            m_commandToolbarImages.Destroy();m_commandToolbarImages.Attach(replacement.Detach());
        }
        if(!restored) {
            ::RemovePropW(m_CmdToolbar,L"FBE.Toolbar.DarkImages");
            ::SetPropW(m_CmdToolbar,L"FBE.Toolbar.ImageRestoreFailed",reinterpret_cast<HANDLE>(1));
            StartupTrace::Error(L"toolbar",L"TB235",L"command toolbar rollback rejected; bound image list retained safely");
        }
        m_CmdToolbar.Invalidate();return false;
    };
    // Detach before TB_SETBITMAPSIZE, which can replace the control's internal
    // image storage. Read back TB_GETIMAGELIST; TB_SETIMAGELIST returns the OLD list.
    m_CmdToolbar.SetImageList(NULL);
    if(m_CmdToolbar.GetImageList()!=NULL) return rollback();
    if(!ToolbarFactory::ApplyCommandToolbarMetrics(m_CmdToolbar,IDR_MAINFRAME,dpi,_Settings.GetMainToolbarIconSize())) return rollback();
    m_CmdToolbar.SetImageList(next);
    if(m_CmdToolbar.GetImageList()!=next) return rollback();
    TBBUTTONINFO info={};info.cbSize=sizeof(info);info.dwMask=TBIF_IMAGE;info.iImage=qualityImage;
    if(m_CmdToolbar.CommandToIndex(ID_FILE_QUALITY_CHECK)>=0&&!m_CmdToolbar.SetButtonInfo(ID_FILE_QUALITY_CHECK,&info)) return rollback();
    for(size_t i=0;i<kTableToolbarCommandCount;++i) {
        info.iImage=imageIndices[i];
        if(m_CmdToolbar.CommandToIndex(kTableToolbarCommands[i].commandId)>=0 &&
            !m_CmdToolbar.SetButtonInfo(kTableToolbarCommands[i].commandId,&info)) return rollback();
    }
    for(size_t i = 0; i < _countof(kFb2FileCommandImages); ++i) {
        const UINT command = kFb2FileCommandImages[i].command;
        info.iImage = fb2FileImages[i];
        if(m_CmdToolbar.CommandToIndex(command) >= 0 && !m_CmdToolbar.SetButtonInfo(command, &info)) return rollback();
    }
    AutoSizeToolbar(m_CmdToolbar);
    if(bandIndex>=0) {
        REBARBANDINFO band=oldBand;band.fMask=RBBIM_CHILDSIZE;
        band.cyMinChild=band.cyChild=band.cyMaxChild=HIWORD(m_CmdToolbar.SendMessage(TB_GETBUTTONSIZE));
        if(!m_rebar.SetBandInfo(bandIndex,&band)) return rollback();
        m_rebar.SendMessage(WM_SIZE);
    }
    if(!::SetPropW(m_CmdToolbar,L"FBE.Toolbar.DarkImages",CommandToolbarPalette()))return rollback();
    ::RemovePropW(m_CmdToolbar,L"FBE.Toolbar.ImageRestoreFailed");
    m_commandToolbarImages.Detach();m_commandToolbarImages.Attach(replacement.Detach());
    if(oldImages) ::ImageList_Destroy(oldImages);
    for(size_t i=0;i<kTableToolbarCommandCount;++i)m_table_toolbar_image_indices[i]=imageIndices[i];
    return true;
}

bool CMainFrame::RebuildScriptToolbarImages(HWND window, HIMAGELIST& ownedImages, UINT dpi)
{
	if(!::IsWindow(window)) return false;
	dpi = _Settings.InterfaceIconDpi(dpi);
	struct PreparedImages { CImageList images; ~PreparedImages() { if(images) images.Destroy(); } } prepared;
	CImageList& replacement = prepared.images;
	if(!ToolbarFactory::CreateCommandToolbarImages(replacement, IDR_SCRIPTS, dpi, _Settings.GetScriptIconSize())) return false;
	const int imageSize = UiMetrics::ScaleForDpi(_Settings.GetScriptIconSize(), dpi);
	std::vector<std::pair<UINT, int> > imageIndices;
	for(int scriptIndex = 0; scriptIndex < m_scripts.Menu().Count(); ++scriptIndex)
	{
		const ScriptDescriptor& script = m_scripts.Menu().Item(scriptIndex);
		if(script.isFolder || script.commandId < 1) continue;
		const FbeScripts::VisualResource& visual = m_scripts.Menu().VisualAt(scriptIndex);
		const int image = ToolbarFactory::AddScriptToolbarImage(replacement, script.path, visual.icon, visual.bitmap, imageSize);
		imageIndices.push_back(std::make_pair(ID_SCRIPT_BASE + script.commandId, image));
	}
	CToolBarCtrl toolbar = window;
	const HIMAGELIST nextImages = replacement, previousImages = toolbar.GetImageList();
	if(previousImages != ownedImages || !previousImages) return false;
	int oldWidth = 0, oldHeight = 0;
	if(!::ImageList_GetIconSize(previousImages, &oldWidth, &oldHeight)) return false;
	const LRESULT oldButtonSize = toolbar.SendMessage(TB_GETBUTTONSIZE);
	std::vector<TBBUTTON> oldButtons;
	for(int index = 0; index < toolbar.GetButtonCount(); ++index) {
		TBBUTTON button = {};
		if(!toolbar.GetButton(index, &button)) return false;
		oldButtons.push_back(button);
	}
	auto rollback = [&]() {
		toolbar.SetImageList(NULL);
		const bool detached = toolbar.GetImageList() == NULL;
		bool restored = detached;
		if(detached) {
			restored = (toolbar.SendMessage(TB_SETBITMAPSIZE, 0, MAKELPARAM(oldWidth, oldHeight)) != FALSE) && restored;
			restored = (toolbar.SendMessage(TB_SETBUTTONSIZE, 0, oldButtonSize) != FALSE) && restored;
		}
		toolbar.SetImageList(previousImages);
		restored = (toolbar.GetImageList() == previousImages) && restored;
		for(const auto& button : oldButtons) if(!(button.fsStyle & BTNS_SEP)) {
			TBBUTTONINFO info = {}; info.cbSize = sizeof(info); info.dwMask = TBIF_IMAGE | TBIF_STATE;
			info.iImage = button.iBitmap; info.fsState = button.fsState;
			restored = (toolbar.SetButtonInfo(button.idCommand, &info) != FALSE) && restored;
		}
		if(toolbar.GetImageList() == nextImages) {
			::ImageList_Destroy(ownedImages);
			ownedImages = replacement.Detach();
		}
		if(!restored) {
			::SetPropW(window, L"FBE.Toolbar.ImageRestoreFailed", reinterpret_cast<HANDLE>(1));
			StartupTrace::Error(L"toolbar", L"TB236", L"script toolbar rollback rejected; bound image list retained safely");
		}
		toolbar.Invalidate();
		return false;
	};
	toolbar.SetImageList(NULL);
	if(toolbar.GetImageList() != NULL) return rollback();
	if(!ToolbarFactory::ApplyCommandToolbarMetrics(window, IDR_SCRIPTS, dpi, _Settings.GetScriptIconSize())) return rollback();
	toolbar.SetImageList(nextImages);
	if(toolbar.GetImageList() != nextImages) return rollback();
	ToolbarFactory::SetDialogFontForToolbarRow(window);
	// Attaching the image list can change the control's calculated button
	// dimensions. Reapply the requested size after attachment, without calling
	// TB_SETBITMAPSIZE while the list is owned by the toolbar.
	const int buttonSize = UiMetrics::ToolbarButtonSize(_Settings.GetScriptIconSize(), dpi);
	if(!toolbar.SendMessage(TB_SETBUTTONSIZE, 0, MAKELPARAM(buttonSize, buttonSize))) return rollback();
	ToolbarFactory::AutoSizeToolbar(window);
	for(const auto& image : imageIndices) {
		TBBUTTONINFO button = {}; button.cbSize = sizeof(button); button.dwMask = TBIF_IMAGE; button.iImage = image.second;
		if(toolbar.CommandToIndex(image.first) >= 0 && !toolbar.SetButtonInfo(image.first, &button)) return rollback();
	}
	ownedImages = replacement.Detach();
	::ImageList_Destroy(previousImages);
	::RemovePropW(window, L"FBE.Toolbar.ImageRestoreFailed");
	TBBUTTONS catalog;
	if(GetAvailableButtons(window, catalog))
	{
		for(int button = 0; button < catalog.GetSize(); ++button)
			for(size_t script = 0; script < imageIndices.size(); ++script)
				if(catalog[button].idCommand == static_cast<int>(imageIndices[script].first)) catalog[button].iBitmap = imageIndices[script].second;
		m_aButtons.SetAt(window, catalog);
	}
	return true;
}

bool CMainFrame::UpdateScriptToolbarDpiMetrics(UINT dpi)
{
	struct Snapshot {
		HWND window = NULL;
		HIMAGELIST* owned = NULL;
		HIMAGELIST backup = NULL;
		int width = 0, height = 0, band = -1;
		LRESULT buttonSize = 0;
		RECT bounds = {};
		REBARBANDINFO bandInfo = {};
		std::vector<TBBUTTON> buttons;
		TBBUTTONS catalog;
		bool hasCatalog = false;
		~Snapshot() { if(backup) ::ImageList_Destroy(backup); }
	};
	std::vector<std::unique_ptr<Snapshot>> snapshots;
	auto capture = [&](HWND window, HIMAGELIST& owned) {
		auto saved = std::make_unique<Snapshot>();
		saved->window = window; saved->owned = &owned;
		if(!::IsWindow(window) || !owned || reinterpret_cast<HIMAGELIST>(::SendMessage(window, TB_GETIMAGELIST, 0, 0)) != owned ||
			!::ImageList_GetIconSize(owned, &saved->width, &saved->height)) return false;
		saved->backup = ::ImageList_Duplicate(owned);
		if(!saved->backup) return false;
		saved->buttonSize = ::SendMessage(window, TB_GETBUTTONSIZE, 0, 0);
		if(!::GetWindowRect(window, &saved->bounds)) return false;
		::MapWindowPoints(NULL, ::GetParent(window), reinterpret_cast<POINT*>(&saved->bounds), 2);
		CToolBarCtrl toolbar = window;
		for(int index = 0; index < toolbar.GetButtonCount(); ++index) {
			TBBUTTON button = {};
			if(!toolbar.GetButton(index, &button)) return false;
			saved->buttons.push_back(button);
		}
		saved->hasCatalog = GetAvailableButtons(window, saved->catalog) != FALSE;
		if(m_rebar.IsWindow()) for(int index = 0; index < static_cast<int>(m_rebar.GetBandCount()); ++index) {
			REBARBANDINFO band = {}; band.cbSize = sizeof(band); band.fMask = RBBIM_CHILD | RBBIM_CHILDSIZE;
			if(m_rebar.GetBandInfo(index, &band) && band.hwndChild == window) { saved->band = index; saved->bandInfo = band; break; }
		}
		snapshots.push_back(std::move(saved));
		return true;
	};
	if(!capture(m_ScriptsToolbar, m_scriptsToolbarImages)) return false;
	for(size_t index = 0; index < m_scriptToolbars.Items().size(); ++index)
	{
		ScriptToolbarRuntime& runtime = m_scriptToolbars.Items()[index];
		if(runtime.definition.id == L"scripts-main" || !::IsWindow(runtime.window)) continue;
		if(!capture(runtime.window, runtime.images)) return false;
	}
	auto rollback = [&]() {
		for(auto& item : snapshots) {
			Snapshot& saved = *item;
			CToolBarCtrl toolbar = saved.window;
			HIMAGELIST current = *saved.owned;
			toolbar.SetImageList(NULL);
			bool restored = toolbar.GetImageList() == NULL;
			if(restored) {
				restored = (toolbar.SendMessage(TB_SETBITMAPSIZE, 0, MAKELPARAM(saved.width, saved.height)) != FALSE) && restored;
				restored = (toolbar.SendMessage(TB_SETBUTTONSIZE, 0, saved.buttonSize) != FALSE) && restored;
				toolbar.SetImageList(saved.backup);
				if(toolbar.GetImageList() == saved.backup) {
					*saved.owned = saved.backup; saved.backup = NULL;
					if(current) ::ImageList_Destroy(current);
				} else restored = false;
			}
			for(const auto& button : saved.buttons) if(!(button.fsStyle & BTNS_SEP)) {
				TBBUTTONINFO info = {}; info.cbSize = sizeof(info); info.dwMask = TBIF_IMAGE | TBIF_STATE;
				info.iImage = button.iBitmap; info.fsState = button.fsState;
				restored = (toolbar.SetButtonInfo(button.idCommand, &info) != FALSE) && restored;
			}
			if(saved.hasCatalog && !saved.backup) m_aButtons.SetAt(saved.window, saved.catalog);
			if(saved.band >= 0) {
				saved.bandInfo.fMask = RBBIM_CHILDSIZE;
				restored = (m_rebar.SetBandInfo(saved.band, &saved.bandInfo) != FALSE) && restored;
			}
			restored = (::SetWindowPos(saved.window, NULL, saved.bounds.left, saved.bounds.top,
				saved.bounds.right - saved.bounds.left, saved.bounds.bottom - saved.bounds.top, SWP_NOZORDER | SWP_NOACTIVATE) != FALSE) && restored;
			if(!restored) {
				::SetPropW(saved.window, L"FBE.Toolbar.ImageRestoreFailed", reinterpret_cast<HANDLE>(1));
				StartupTrace::Error(L"toolbar", L"TB237", L"script toolbar group rollback rejected; bound image list retained safely");
			} else ::RemovePropW(saved.window, L"FBE.Toolbar.ImageRestoreFailed");
			toolbar.Invalidate();
		}
		if(m_rebar.IsWindow()) m_rebar.SendMessage(WM_SIZE);
		return false;
	};
	for(auto& item : snapshots)
		if(!RebuildScriptToolbarImages(item->window, *item->owned, dpi)) return rollback();
	if(!::IsWindow(m_rebar)) return true;
	for(int band = 0; band < static_cast<int>(m_rebar.GetBandCount()); ++band)
	{
		REBARBANDINFO info = {}; info.cbSize = sizeof(info); info.fMask = RBBIM_CHILD;
		if(!m_rebar.GetBandInfo(band, &info) || info.hwndChild != m_ScriptsToolbar) continue;
		RECT bounds = {}; ::GetWindowRect(m_ScriptsToolbar, &bounds);
		const LRESULT buttonSize = ::SendMessage(m_ScriptsToolbar, TB_GETBUTTONSIZE, 0, 0);
		const int height = static_cast<int>(HIWORD(buttonSize));
		info.fMask = RBBIM_CHILDSIZE;
		info.cyMinChild = info.cyChild = info.cyMaxChild = height;
		if(!m_rebar.SetBandInfo(band, &info)) return rollback();
		break;
	}
	for(size_t index = 0; index < m_scriptToolbars.Items().size(); ++index)
	{
		ScriptToolbarRuntime& runtime = m_scriptToolbars.Items()[index];
		if(runtime.definition.id != L"scripts-main" && ::IsWindow(runtime.window))
			if(!NormalizeScriptToolbarRuntimeBand(runtime)) return rollback();
	}
	m_rebar.SendMessage(WM_SIZE);
	return true;
}

void CMainFrame::RefreshScriptMenuBitmaps(UINT dpi)
{
	const int size = UiMetrics::ScaleForDpi(16, _Settings.InterfaceIconDpi(dpi));
	for(int i = 0; i < m_scripts.Menu().Count(); ++i)
	{
		auto& visual = m_scripts.Menu().VisualAt(i);
		if(!visual.menuCommand) continue;
		visual.SetMenuBitmapSize(size);
		ThemeManager::RegisterNativeMenuBitmap(visual.menuCommand, visual.NativeMenuBitmap(), false, true);
	}
}

bool CMainFrame::ApplyScriptIconSize()
{
	const UINT dpi = UiMetrics::DpiForWindow(m_hWnd);
	int width = 0, height = 0;
	if(!::ImageList_GetIconSize(m_scriptsToolbarImages, &width, &height)) return false;
	const int size = UiMetrics::ScaleForDpi(_Settings.GetScriptIconSize(), _Settings.InterfaceIconDpi(dpi));
	if((width != size || height != size) && !UpdateScriptToolbarDpiMetrics(dpi)) return false;
	m_document_tree.m_tree.m_tree.UpdateDpiMetrics(dpi);
	UpdateLayout();
	return true;
}

LRESULT CMainFrame::OnDpiChanged(UINT, WPARAM wParam, LPARAM lParam, BOOL&)
{
	const UINT newDpi = HIWORD(wParam);
	if (!newDpi || newDpi == m_current_dpi)
		return 0;

	const UINT oldDpi = m_current_dpi ? m_current_dpi : 96;
	const int splitterPosition = m_splitter.GetSplitterPos();
	const bool resultsVisible = m_editor_results_splitter.GetSinglePaneMode() == SPLIT_PANE_NONE;
	if (resultsVisible)
	{
		// Preserve the height the user actually dragged to before coordinates
		// become relative to the new DPI; do not restore an older setting.
		RECT resultsClient = {}; m_editor_results_splitter.GetClientRect(&resultsClient);
		const int height = resultsClient.bottom - m_editor_results_splitter.GetSplitterPos();
		if (height > 0) _Settings.SetFindResultsPaneHeight(MulDiv(height, 96, oldDpi));
	}
	const RECT* suggested = reinterpret_cast<const RECT*>(lParam);
	if (suggested)
	{
		SetWindowPos(NULL, suggested->left, suggested->top,
			suggested->right - suggested->left, suggested->bottom - suggested->top,
			SWP_NOACTIVATE | SWP_NOZORDER);
	}

	m_current_dpi = newDpi;
	UiMetrics::UpdateForWindow(m_hWnd);
	if(m_document_tree.IsWindow() && m_document_tree.m_tree.IsWindow())
		m_document_tree.m_tree.UpdateDpiMetrics(newDpi);
	RebuildOwnedNativeMenuBitmaps(ATL::_AtlBaseModule.GetModuleInstance(), newDpi);
	UpdateFb2FileMenuIcons(m_MenuBar, ATL::_AtlBaseModule.GetModuleInstance(), newDpi);
	RegisterCommandBarNativeMenuBitmaps(m_MenuBar, newDpi, m_plugins);
	RefreshScriptMenuBitmaps(newDpi);
	if (::IsWindow(m_MenuBar)) m_MenuBar.ApplyUiFont();
	if (::IsWindow(m_CmdToolbar)) { RebuildCommandToolbarImages(newDpi); SetDialogFontForToolbarRow(m_CmdToolbar); AutoSizeToolbar(m_CmdToolbar); }
	if (::IsWindow(m_ScriptsToolbar)) UpdateScriptToolbarDpiMetrics(newDpi);
	m_contextAttributeBars.UpdateMetrics();
	if (::IsWindow(m_rebar)) m_contextAttributeBars.NormalizeRebarBands(m_rebar);
	if (::IsWindow(m_hWndStatusBar)) m_status.SetFont(UiMetrics::DialogFont());
	if(m_source.IsWindow())
	{
		m_source.UpdateMetrics(BuildSourceEditorConfig());
	}
	if (splitterPosition >= 0)
		m_splitter.SetSplitterPos(MulDiv(splitterPosition, newDpi, oldDpi));
	if (resultsVisible)
		ApplyFindResultsPaneHeight();
	m_find_results_pane.ApplyDpi();

	m_rebar.SendMessage(WM_SIZE);
	m_status.SendMessage(WM_SIZE);
	UpdateLayout();
	UpdateStatusBarLayout();
	RedrawWindow(NULL, NULL, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_FRAME);
	if (m_doc)
	{
		m_doc->m_body.InvalidateSoftHyphenGeometry();
		m_doc->m_body.QueueNbspMarkerRefresh();
		m_doc->m_body.RefreshSearchHighlights();
		m_doc->m_body.RefreshSourceSearchPoint();
	}
	if (m_doc && !m_document_session.HasDocument()) PresentClosedDocument();
	return 0;
}

void CMainFrame::ApplyFindResultsPaneHeight()
{
	if (!m_editor_results_splitter.IsWindow()) return;
	RECT client = {}; m_editor_results_splitter.GetClientRect(&client);
	const UINT dpi = m_current_dpi ? m_current_dpi : 96;
	const int total = (std::max)(0, static_cast<int>(client.bottom - client.top));
	const int savedHeight = (std::max)(120, static_cast<int>(_Settings.GetFindResultsPaneHeight()));
	const int preferred = MulDiv(savedHeight, dpi, 96);
	const int minResults = MulDiv(120, dpi, 96);
	const int minEditor = MulDiv(160, dpi, 96);
	// WTL's splitter has one minimum for both panes.  Use 160 logical pixels
	// when there is room (which is stricter than the 120px Results minimum),
	// otherwise reduce it symmetrically so a tiny window never gets a negative
	// splitter position.
	m_editor_results_splitter.m_cxyMin = (std::min)(minEditor, total / 2);
	const int maxResults = (std::max)(0, total - minEditor);
	const int resultsHeight = total >= minResults + minEditor
		? (std::min)((std::max)(minResults, preferred), maxResults)
		: total / 2;
	m_editor_results_splitter.SetSplitterPos((std::max)(0, total - resultsHeight));
}

void CMainFrame::ConstrainFindResultsPaneSplitter()
{
	if (!m_editor_results_splitter.IsWindow() || m_editor_results_splitter.GetSinglePaneMode() != SPLIT_PANE_NONE) return;
	RECT client = {}; m_editor_results_splitter.GetClientRect(&client);
	const UINT dpi = m_current_dpi ? m_current_dpi : 96;
	const int total = (std::max)(0, static_cast<int>(client.bottom - client.top));
	m_editor_results_splitter.m_cxyMin = (std::min)(MulDiv(160, dpi, 96), total / 2);
	const int position = m_editor_results_splitter.GetSplitterPos();
	if (position >= 0) m_editor_results_splitter.SetSplitterPos(position);
}

void CMainFrame::ShowFindResultsPane(CFBEView* view, HWND dialog)
{
	if (view == NULL) return;
	const bool visible = m_editor_results_splitter.GetSinglePaneMode() == SPLIT_PANE_NONE;
	if (!visible || m_find_results_pane.AttachedView() != view) m_find_results_manual = false;
	if (!dialog) m_find_results_manual = true;
	m_find_results_dialog = m_find_results_manual ? NULL : dialog;
	m_find_results_pane.Attach(view);
	if (!visible) {
		m_editor_results_splitter.SetSinglePaneMode(SPLIT_PANE_NONE);
		ApplyFindResultsPaneHeight();
	}
	UISetCheck(ID_VIEW_FIND_RESULTS, TRUE);
	// Find All is modeless: do not steal focus from its dialog.
}

void CMainFrame::HideFindResultsPane()
{
	m_find_results_dialog = NULL;
	m_find_results_manual = false;
	UISetCheck(ID_VIEW_FIND_RESULTS, FALSE);
	if (!m_editor_results_splitter.IsWindow()) return;
	RECT client = {}; m_editor_results_splitter.GetClientRect(&client);
	const int height = client.bottom - m_editor_results_splitter.GetSplitterPos();
	const UINT dpi = m_current_dpi ? m_current_dpi : 96;
	if (height > 0) _Settings.SetFindResultsPaneHeight(MulDiv(height, 96, dpi));
	m_editor_results_splitter.SetSinglePaneMode(SPLIT_PANE_LEFT);
}

void CMainFrame::RefreshFindResultsPane(CFBEView* view)
{
	if (m_editor_results_splitter.GetSinglePaneMode() == SPLIT_PANE_NONE && view != NULL && m_find_results_pane.AttachedView() == view)
		m_find_results_pane.Refresh();
}

LRESULT CMainFrame::OnShowFindResultsPane(UINT, WPARAM view, LPARAM dialog, BOOL&) { ShowFindResultsPane(reinterpret_cast<CFBEView*>(view), reinterpret_cast<HWND>(dialog)); return 0; }
LRESULT CMainFrame::OnHideFindResultsPane(UINT, WPARAM, LPARAM, BOOL&) { HideFindResultsPane(); return 0; }
LRESULT CMainFrame::OnRefreshFindResultsPane(UINT, WPARAM view, LPARAM, BOOL&) { RefreshFindResultsPane(reinterpret_cast<CFBEView*>(view)); return 0; }
LRESULT CMainFrame::OnDetachFindResultsPane(UINT, WPARAM view, LPARAM, BOOL&)
{
	CFBEView* detached = reinterpret_cast<CFBEView*>(view);
	if (detached != NULL && m_find_results_pane.AttachedView() == detached)
	{
		m_find_results_pane.Detach(detached);
		HideFindResultsPane();
	}
	return 0;
}
LRESULT CMainFrame::OnSearchDialogClosed(UINT, WPARAM view, LPARAM dialog, BOOL&)
{
	auto* source = reinterpret_cast<CFBEView*>(view);
	if (source && m_find_results_dialog && m_find_results_dialog == reinterpret_cast<HWND>(dialog) &&
		m_find_results_pane.AttachedView() == source)
	{
		m_find_results_dialog = NULL;
		if (!source->HasNavigableFindResults()) HideFindResultsPane();
	}
	return 0;
}
LRESULT CMainFrame::OnViewFindResults(WORD, WORD, HWND, BOOL&)
{
	if (m_editor_results_splitter.GetSinglePaneMode() == SPLIT_PANE_NONE)
		HideFindResultsPane();
	else if (m_doc && m_document_session.HasDocument() && m_editor_view_state.Current() != DESC)
		ShowFindResultsPane(&m_doc->m_body, NULL);
	return 0;
}
LRESULT CMainFrame::OnTimer(UINT, WPARAM wParam, LPARAM, BOOL& bHandled)
{
    if (wParam == ClassicModelessTimer) {
        PruneModelessControllers();
        return 0;
    }
    if(wParam==DIAGNOSTIC_DISCOVERY_TIMER_ID) {
        bool unread=false;
        if(m_diagnostic_crash_discovery.Poll(unread)) {
            KillTimer(DIAGNOSTIC_DISCOVERY_TIMER_ID);
            if(!m_diagnostic_crash_result_superseded) { g_hasPreviousDiagnosticCrash=unread; m_need_title_update=true; }
        }
        return 0;
    }

	if(wParam == CARET_MARKER_TIMER_ID)
	{
		HideCaretMarker();
		return 0;
	}
	if (wParam == IMAGE_IMPORT_TEST_TIMER_ID)
	{
		KillTimer(IMAGE_IMPORT_TEST_TIMER_ID);
		PostMessage(AU::WM_SOURCE_MEMORY_BENCHMARK);
		return 0;
	}
	if (wParam != RECOVERY_TIMER_ID)
	{
		bHandled = FALSE;
		return 0;
	}

	TryAutoRecovery();


	return 0;
}

#include "testing/RuntimeTestScriptHotkeys.inl"

void CMainFrame::RebuildRuntimeHotkeys()
{
	std::vector<ACCEL> accelerators;
	for(const auto& group : _Settings.m_hotkey_groups)
		for(const auto& hotkey : group.m_hotkeys)
			if(hotkey.m_accel.key && hotkey.m_accel.cmd && hotkey.m_accel.fVirt)
				accelerators.push_back(hotkey.m_accel);
	HACCEL updated = accelerators.empty() ? NULL : ::CreateAcceleratorTable(accelerators.data(), static_cast<int>(accelerators.size()));
	if(!accelerators.empty() && !updated) return;
	if(m_hAccel) ::DestroyAcceleratorTable(m_hAccel);
	m_hAccel = updated;
	_Settings.keycodes = static_cast<int>(accelerators.size());
	if(::IsWindow(m_MenuBar)) FillMenuWithHkeys(m_MenuBar.GetMenu());
}

LRESULT CMainFrame::OnPostCreate(UINT, WPARAM, LPARAM, BOOL&)
{
	StartupTrace::AppendTestStartupBreadcrumb("postcreate-enter");
	// CreateEx has returned and no later creation message can reset DWM's
	// non-client state.  Reapply the selected title-bar theme at this boundary.
	ThemeManager::ApplyToWindow(m_hWnd);
	// Apply the persisted pane width before a recovery prompt enters its modal
	// loop, so the startup dialog never exposes the temporary default splitter.
	m_splitter.SetSplitterPos(_Settings.GetSplitterPos());
	// Reconcile delayed MSHTML initialization before recovery can replace the
	// document. Opened files require the full saved Description and binary guard.
	if ((_ARGV.GetSize() == 0 || _ARGV[0].IsEmpty()) && !m_bad_xml && m_doc)
		m_doc->ReconcileUnchangedStartupTemplate();
	else if (!m_bad_xml && m_doc && m_doc->m_namevalid)
		m_doc->ReconcileDescriptionSavepoint();
	StartupTrace::AppendTestStartupBreadcrumb("postcreate-recovery-start");
	TryRestoreRecovery();
	StartupTrace::AppendTestStartupBreadcrumb("postcreate-recovery-complete");
	const UINT_PTR recoveryTimer = SetTimer(RECOVERY_TIMER_ID, RECOVERY_INTERVAL_MS);
	StartupTrace::Event(L"recovery", recoveryTimer ? L"R153" : L"R154", L"startup timer arm result");

	_Settings.LoadHotkeyGroups();
	RebuildRuntimeHotkeys();
	if(RuntimeTests::IsScenario(L"script-hotkey-management-runtime")) {
		RunScriptHotkeyManagementTest(); return 0;
	}
	if(!RuntimeTests::IsScenario(L"custom-palette-manage")) RunPortableStateTestScenario();
	if (!_Settings.GetInterfacePaletteError().IsEmpty()) PostMessage(WM_APP + 0x173);
	StartupTrace::AppendTestStartupBreadcrumb("postcreate-before-runtime-dispatch");
    m_ui_watchdog.Start(m_hWnd);
    // Reconcile command-band height after initial theme and rebar setup.
    RebuildCommandToolbarImages(UiMetrics::DpiForWindow(m_CmdToolbar));
    UpdateLayout();
    m_CmdToolbar.RedrawWindow(NULL,NULL,RDW_INVALIDATE|RDW_ERASE|RDW_UPDATENOW);
	if (!AU::_ARGS.source_memory_benchmark_path.IsEmpty())
	{
		if (PostMessage(AU::WM_SOURCE_MEMORY_BENCHMARK))
			StartupTrace::AppendTestStartupBreadcrumb("runtime-message-posted");
		else
		{
			const DWORD error = ::GetLastError();
			StartupTrace::HResult(L"test", L"TST201", HRESULT_FROM_WIN32(error == ERROR_SUCCESS ? ERROR_GEN_FAILURE : error), L"failed to post runtime benchmark message");
		}
	}
	StartupTrace::AppendTestStartupBreadcrumb("postcreate-exit");
	return 0;
}

LRESULT CMainFrame::OnPaletteLoadWarning(UINT, WPARAM, LPARAM, BOOL&)
{
	const CString reason = _Settings.GetInterfacePaletteError();
	if(reason.IsEmpty()) return 0;
	CString message = FbeLoadRuntimeStringByKey(L"fbe.settings.palette.startup_error", L"The selected interface palette could not be loaded. The classic palette is being used.");
	message += L"\n\n";
	message += reason;
	U::MessageBox(m_hWnd, message, FbeLoadRuntimeStringByKey(L"fbe.settings.validation.caption", L"Settings"), MB_OK | MB_ICONWARNING);
	return 0;
}

static bool WritePortableStateTestText(const CString& path, const char* text)
{
	HANDLE file = ::CreateFile(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (file == INVALID_HANDLE_VALUE) return false;
	DWORD written = 0;
	const DWORD length = static_cast<DWORD>(strlen(text));
	const bool ok = ::WriteFile(file, text, length, &written, NULL) != FALSE && written == length;
	::CloseHandle(file);
	return ok;
}

static bool HasPortableStateToolbarWidth(const CString& settings, UINT bandId, int expectedWidth)
{
	int position = 0;
	CString entry = settings.Tokenize(L";", position);
	while (!entry.IsEmpty())
	{
		int id = 0, style = 0, width = 0;
		if (_stscanf(entry, L"%d,%d,%d", &id, &style, &width) == 3 &&
			id == static_cast<int>(bandId))
			return width == expectedWidth;
		entry = settings.Tokenize(L";", position);
	}
	return false;
}

namespace LegacyTodoTest {
static int messageCount = 0;
static CString messageText;
static BOOL CALLBACK CloseMessage(HWND dialog, LPARAM)
{
  wchar_t className[64] = {};
  ::GetClassNameW(dialog, className, _countof(className));
  const int button = ::GetDlgItem(dialog, IDOK) ? IDOK : IDCANCEL;
  if ((wcscmp(className, L"#32770") == 0 || wcscmp(className, L"FBEThemedMessageDialog") == 0) &&
      ::GetDlgItem(dialog, button) && !::GetPropW(dialog, L"FBE_LEGACY_TEST_CLOSED"))
  {
    ::SetPropW(dialog, L"FBE_LEGACY_TEST_CLOSED", reinterpret_cast<HANDLE>(1));
    ++messageCount;
    wchar_t text[4096] = {};
    ::GetDlgItemTextW(dialog, 65535, text, _countof(text));
    messageText += CString(text) + L"\r\n";
    ::PostMessage(dialog, WM_COMMAND, button, 0);
  }
  return TRUE;
}
static void CALLBACK CloseMessages(HWND, UINT, UINT_PTR, DWORD)
{
  ::EnumThreadWindows(::GetCurrentThreadId(), CloseMessage, 0);
}
struct MessageProbe {
  UINT_PTR timer;
  MessageProbe() : timer(::SetTimer(nullptr, 0, 30, CloseMessages)) { messageCount = 0; messageText.Empty(); }
  ~MessageProbe() { if (timer) ::KillTimer(nullptr, timer); }
};
}

static bool RunSourceRegexDiagnosticsForTest(CFBEView* view, CWindow source);
#include "testing\RuntimeTestScenarios.inl"

#include "ui\MainFrameRuntimeUi.inl"
// search&replace in scintilla
static bool SeedSourceFindPattern(CWindow source, CFBEView& view, AU::Search::XmlSearchMode mode, CString& pattern)
{
	if (!view.RememberSourceDialogSelection(source)) return false;
	const auto start = source.SendMessage(SCI_GETSELECTIONSTART);
	const auto end = source.SendMessage(SCI_GETSELECTIONEND);
	if (end <= start || end - start > INT_MAX) return false;
	const int bytes = static_cast<int>(end - start);
	const auto data = reinterpret_cast<const char*>(source.SendMessage(SCI_GETRANGEPOINTER, start, bytes));
	if (!data) return false;
	const int length = ::MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, data, bytes, nullptr, 0);
	if (length <= 0) return false;
	CString selection;
	if (::MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, data, bytes, selection.GetBufferSetLength(length), length) != length) {
		selection.ReleaseBuffer(0);
		return false;
	}
	selection.ReleaseBuffer(length);
	using namespace AU::Search;
	if (mode == XmlSearchMode::Scintilla && selection.FindOneOf(L"\r\n") >= 0) return true;
	const std::wstring_view literal(selection.GetString(), selection.GetLength());
	if (mode == XmlSearchMode::Extended) selection = EncodeXmlSearchEscapes(literal);
	if (mode == XmlSearchMode::Pcre2) selection = QuoteXmlPcre2Literal(literal);
	pattern = selection;
	return false;
}

static int BuildScintillaSearchFlags(int findFlags, bool useRegexp) {
  const int kFindWholeWord = 2; // FRF_WHOLE
  const int kFindMatchCase = 4; // FRF_CASE

  int flags=0;
  if (findFlags & kFindWholeWord)
    flags|=SCFIND_WHOLEWORD;
  if (findFlags & kFindMatchCase)
    flags|=SCFIND_MATCHCASE;
  if (useRegexp)
    flags|=SCFIND_REGEXP|SCFIND_CXX11REGEX;
  return flags;
}

struct ScopedMallocChar {
  char* value;
  explicit ScopedMallocChar(char* ptr = NULL) : value(ptr) {}
  ~ScopedMallocChar() { free(value); }
  char* get() const { return value; }
  char* release() { char* tmp = value; value = NULL; return tmp; }
private:
  ScopedMallocChar(const ScopedMallocChar&);
  ScopedMallocChar& operator=(const ScopedMallocChar&);
};

// Scintilla positions are UTF-8 byte offsets.  Advance only through Scintilla
// so a zero-length regexp match can never split a multi-byte code point.
static LRESULT ScintillaPositionAfter(CWindow source, LRESULT position)
{
  return source.SendMessage(SCI_POSITIONAFTER, position);
}

static int ScintillaPositionBefore(CWindow source, int position)
{
  return static_cast<int>(source.SendMessage(SCI_POSITIONBEFORE, position));
}

static bool PrepareScintillaRegexReplaceTarget(CWindow source, const CString& searchText, int findFlags) {
  CString patternText(searchText);
  // ??? SCI_REPLACETARGETRE ????? ?????? ???????? ????? ?? ???????? target,
  // ????? Scintilla ????? ???????? ?????? ??????? ????? TARGETFROMSELECTION.

  int patlen = 0;
  ScopedMallocChar pattern(AU::ToUtf8(patternText, patlen));
  if (pattern.get() == NULL)
    return false;

  source.SendMessage(SCI_TARGETFROMSELECTION);
  const auto targetStart = source.SendMessage(SCI_GETTARGETSTART);
  const auto targetEnd = source.SendMessage(SCI_GETTARGETEND);
  if (targetStart == targetEnd) {
    const auto line = source.SendMessage(SCI_LINEFROMPOSITION, targetStart);
    source.SendMessage(SCI_SETTARGETEND, source.SendMessage(SCI_GETLINEENDPOSITION, line));
  }
  source.SendMessage(SCI_SETSEARCHFLAGS,BuildScintillaSearchFlags(findFlags, true),0);
  source.SendMessage(SCI_SETSTATUS, SC_STATUS_OK);
  const auto matchPos = source.SendMessage(SCI_SEARCHINTARGET,patlen,(LPARAM)pattern.get());
  const bool readyToReplace = matchPos == targetStart &&
    source.SendMessage(SCI_GETTARGETEND) == targetEnd;
  return readyToReplace;
}

// Keep Source matches visible without changing the Scintilla selection or focus.
static void MoveSourceSearchDialogAway(HWND dialog, CWindow source)
{
	if (!::IsWindow(dialog) || !::IsWindowVisible(dialog) || !::IsWindow(source)) return;
	const sptr_t start = source.SendMessage(SCI_GETSELECTIONSTART);
	const sptr_t end = source.SendMessage(SCI_GETSELECTIONEND);
	const int startX = static_cast<int>(source.SendMessage(SCI_POINTXFROMPOSITION, 0, start));
	const int startY = static_cast<int>(source.SendMessage(SCI_POINTYFROMPOSITION, 0, start));
	const int endX = static_cast<int>(source.SendMessage(SCI_POINTXFROMPOSITION, 0, end));
	const int endY = static_cast<int>(source.SendMessage(SCI_POINTYFROMPOSITION, 0, end));
	const int line = static_cast<int>(source.SendMessage(SCI_LINEFROMPOSITION, start));
	const int height = static_cast<int>(source.SendMessage(SCI_TEXTHEIGHT, line));
	if (startX < 0 || startY < 0 || endX < 0 || endY < 0 || height <= 0) return;
	RECT client = {}, window = {}, match = {}, clipped = {};
	if (!::GetClientRect(source, &client) || !::GetWindowRect(dialog, &window)) return;
	if (startY == endY) { match = { (std::min)(startX, endX), startY, (std::max)(startX + 1, endX), startY + height }; }
	else { match = { client.left, (std::min)(startY, endY), client.right, (std::max)(startY, endY) + height }; }
	if (!::IntersectRect(&clipped, &match, &client)) return;
	::MapWindowPoints(source, nullptr, reinterpret_cast<POINT*>(&client), 2);
	::MapWindowPoints(source, nullptr, reinterpret_cast<POINT*>(&clipped), 2);
	MONITORINFO monitor = {}; monitor.cbSize = sizeof(monitor);
	if (!::GetMonitorInfo(::MonitorFromWindow(source, MONITOR_DEFAULTTONEAREST), &monitor)) return;
	const auto rect = [](const RECT& value) { return FBESearchViewport::Rect{ value.left, value.top, value.right, value.bottom }; };
	FBESearchViewport::Rect result = {};
	if (FBESearchViewport::DialogPositionForMatch(rect(window), rect(client), rect(monitor.rcWork), rect(clipped), result))
		::SetWindowPos(dialog, nullptr, result.left, result.top, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

class CSciFindDlg : public CFindDlgBase {
public:
  CWindow	m_source;

  CSciFindDlg(CFBEView *view,HWND src) :
    CFindDlgBase(view), m_source(src)
  {
  }
  virtual FbeSearchPresets::SearchUiContext SearchContext() const { return FbeSearchPresets::SearchUiContext::Source; }
  void PrefillSourceSelection() override
  {
      m_xml_multiline_seed_notice = SeedSourceFindPattern(m_source, *m_view, m_view->SourceSearchQuery().Mode, m_view->m_fo.pattern);
  }

  virtual void	DoFind() {
    GetData();
    if (m_view->SciFindNext(m_source,false,false)) {
      MoveSourceSearchDialogAway(CModelessDialogImpl<CFindDlgBase>::m_hWnd, m_source);
      SaveString();
      SaveHistory();
    }
    ShowXmlNavigationStatus();
  }
};

class CSciReplaceDlg : public CReplaceDlgBase {
public:
  static bool RunDiagnosticsForTest(CFBEView* view, CWindow source);
  CWindow	m_source;
  bool m_resume_after_zero_length = false;
	int m_zero_length_guard_start = -1;
	int m_zero_length_guard_end = -1;

  CSciReplaceDlg(CFBEView *view,HWND src) :
    CReplaceDlgBase(view), m_source(src)
  {
  }

  virtual FbeSearchPresets::SearchUiContext SearchContext() const { return FbeSearchPresets::SearchUiContext::Source; }
	void PrefillSourceSelection() override
	{
		m_xml_multiline_seed_notice = SeedSourceFindPattern(m_source, *m_view, m_view->SourceSearchQuery().Mode, m_view->m_fo.pattern);
	}

  virtual void DoFind() {
    const bool skipCurrentZeroLength = m_resume_after_zero_length;
	const int zeroLengthGuardStart = m_zero_length_guard_start;
	const int zeroLengthGuardEnd = m_zero_length_guard_end;
    m_resume_after_zero_length = false;
	m_zero_length_guard_start = -1;
	m_zero_length_guard_end = -1;
    const bool found = m_view->SciFindNext(m_source, false, false, skipCurrentZeroLength,
		zeroLengthGuardStart, zeroLengthGuardEnd);
    ShowXmlNavigationStatus();
    if (found) {
      MoveSourceSearchDialogAway(CModelessDialogImpl<CReplaceDlgBase>::m_hWnd, m_source);
      SaveString();
      SaveHistory();
      m_selvalid=true;
      MakeClose();
    }
  }
  virtual void DoReplace() {
    if (m_view->SourceSearchQuery().Mode != AU::Search::XmlSearchMode::Scintilla ||
        m_view->m_fo.scope == AU::Search::SearchScope::Selection) {
      std::size_t count = 0;
      AU::Search::SearchRange changed;
      const auto original = m_view->m_xml_last_hit;
      if (!m_view->ReplaceSource(m_source, false, count, changed)) {
        SetFindStatus(m_view->LastSearchError());
        return;
      }
      if (changed.Start != static_cast<std::size_t>(-1)) {
        const auto end = changed.Start + changed.Length;
        const auto caret = (m_view->m_fo.flags & CFBEView::FRF_REVERSE) ? changed.Start : end;
        m_source.SendMessage(SCI_SETSEL, caret, caret);
        if (!original.Length) {
          m_resume_after_zero_length = true;
          m_zero_length_guard_start = static_cast<int>(changed.Start);
          m_zero_length_guard_end = static_cast<int>(end);
        }
      }
      m_selvalid = false;
      DoFind();
      return;
    }
    m_view->ResetScintillaSearchError(m_source);
    if (m_selvalid) { // replace
      bool readyToReplace = true;
      if (m_view->IsXmlRegexp())
        readyToReplace = PrepareScintillaRegexReplaceTarget(m_source, m_view->m_fo.pattern, m_view->m_fo.flags);
      else
        m_source.SendMessage(SCI_TARGETFROMSELECTION);

      if (readyToReplace) {
		const int matchLength = static_cast<int>(m_source.SendMessage(SCI_GETTARGETEND) - m_source.SendMessage(SCI_GETTARGETSTART));
		const int zeroLengthGuardStart = static_cast<int>(m_source.SendMessage(SCI_GETTARGETSTART));
        CString replacementText(m_view->m_fo.replacement);
        DWORD   len=::WideCharToMultiByte(CP_UTF8,0,
		replacementText,replacementText.GetLength(),
		NULL,0,NULL,NULL);
        std::vector<char> tmp(len+1);
        if (!tmp.empty()) {
	  ::WideCharToMultiByte(CP_UTF8,0,
		        replacementText,replacementText.GetLength(),
		        tmp.data(),len,NULL,NULL);
	  tmp[len]='\0';
	  if (matchLength != 0 || len != 0)
	    m_source.SendMessage(m_view->IsXmlRegexp() ? SCI_REPLACETARGETRE : SCI_REPLACETARGET, len, (LPARAM)tmp.data());
	  if (matchLength == 0) {
		// DoFind() advances through SCI_POSITIONAFTER, including for UTF-8/non-BMP
		// text. Keep the complete source-to-result interval so the wrap pass
		// cannot rediscover this logical anchor inside newly inserted text.
		const int resume = static_cast<int>(m_source.SendMessage(SCI_GETTARGETEND));
		m_zero_length_guard_start = zeroLengthGuardStart;
		m_zero_length_guard_end = resume;
		m_source.SendMessage(SCI_SETSELECTIONSTART, resume);
		m_source.SendMessage(SCI_SETSELECTIONEND, resume);
		m_resume_after_zero_length = true;
	  }
        }
      }
      m_selvalid=false;
      if (m_view->IsXmlRegexp() && m_view->ReportScintillaRegexError(m_source)) return;
    }
    DoFind();
  }
  virtual void DoReplaceAll() {
    if (m_view->SourceSearchQuery().Mode != AU::Search::XmlSearchMode::Scintilla ||
        m_view->m_fo.scope == AU::Search::SearchScope::Selection) {
      std::size_t count = 0;
      AU::Search::SearchRange changed;
      if (!m_view->ReplaceSource(m_source, true, count, changed)) {
        SetFindStatus(m_view->LastSearchError());
        return;
      }
      CString status;
      status.Format(FbeLoadRuntimeStringByKey(L"fbe.replace.preview.completed", L"Replaced: %d"), static_cast<int>(count));
      SetFindStatus(CString());
      WriteFindStatus(status);
      SaveString();
      SaveHistory();
      if (count) MakeClose();
      m_selvalid = false;
      return;
    }
    m_view->ResetScintillaSearchError(m_source);
    if (m_view->m_fo.pattern.IsEmpty())
      return;

    const int flags = BuildScintillaSearchFlags(m_view->m_fo.flags, m_view->IsXmlRegexp());
    m_source.SendMessage(SCI_SETSEARCHFLAGS, flags, 0);
    auto end = m_source.SendMessage(SCI_GETLENGTH);
    m_source.SendMessage(SCI_SETTARGETSTART, 0);
    m_source.SendMessage(SCI_SETTARGETEND, end);

    // The source buffer stores logical XML characters, independently of
    // either editor's visual representations.
    const CString& patternText = m_view->m_fo.pattern;
    const CString& replacementText = m_view->m_fo.replacement;
    int patlen = 0;
    ScopedMallocChar pattern(AU::ToUtf8(patternText, patlen));
    if (pattern.get() == NULL)
      return;
    int replen = 0;
    ScopedMallocChar replacement(AU::ToUtf8(replacementText, replen));
    if (replacement.get() == NULL)
      return;

    m_source.SendMessage(SCI_SETSTATUS, SC_STATUS_OK);
    auto pos = m_source.SendMessage(SCI_SEARCHINTARGET, patlen, (LPARAM)pattern.get());
    if (m_view->IsXmlRegexp() && m_view->ReportScintillaRegexError(m_source))
    {
      return;
    }

    int num_repl = 0;
    if (pos != -1 && pos <= end) {
      auto last_match = pos;
      m_source.SendMessage(SCI_BEGINUNDOACTION);
      while (pos != -1) {
        const auto matchlen = m_source.SendMessage(SCI_GETTARGETEND) - m_source.SendMessage(SCI_GETTARGETSTART);
        auto rlen = matchlen;
        if (matchlen != 0 || replen != 0) {
          if (m_view->IsXmlRegexp())
            rlen = m_source.SendMessage(SCI_REPLACETARGETRE, replen, (LPARAM)replacement.get());
          else
            rlen = m_source.SendMessage(SCI_REPLACETARGET, replen, (LPARAM)replacement.get());
          if (rlen < 0) break;
          if (num_repl < INT_MAX) ++num_repl;
        }
        end += rlen - matchlen;
        const auto resume = matchlen == 0 ? m_source.SendMessage(SCI_GETTARGETEND) : pos + rlen;
        last_match = matchlen == 0 ? ScintillaPositionAfter(m_source, resume) : resume;
        if (last_match > end || (matchlen == 0 && last_match == resume) ||
            (!m_view->IsXmlRegexp() && last_match == end))
          pos = -1;
        else {
          m_source.SendMessage(SCI_SETTARGETSTART, last_match);
          m_source.SendMessage(SCI_SETTARGETEND, end);
          m_source.SendMessage(SCI_SETSTATUS, SC_STATUS_OK);
          pos = m_source.SendMessage(SCI_SEARCHINTARGET, patlen, (LPARAM)pattern.get());
          if (m_view->IsXmlRegexp() && m_source.SendMessage(SCI_GETSTATUS) != SC_STATUS_OK) {
            m_source.SendMessage(SCI_ENDUNDOACTION);
            m_view->ReportScintillaRegexError(m_source);
            return;
          }
        }
      }
      m_source.SendMessage(SCI_ENDUNDOACTION);
    }

    if (num_repl > 0) {
      SaveString();
      SaveHistory();
      U::MessageBox(MB_OK, IDS_REPL_ALL_CAPT, IDS_REPL_DONE_MSG, num_repl);
      MakeClose();
      m_selvalid = false;
    } else {
      U::MessageBox(MB_OK | MB_ICONEXCLAMATION, IDR_MAINFRAME, IDS_SEARCH_END_MSG, static_cast<LPCWSTR>(m_view->m_fo.pattern));
    }
  }
};

bool CSciReplaceDlg::RunDiagnosticsForTest(CFBEView* view, CWindow source)
{
  LegacyTodoTest::MessageProbe messages;
  if (!messages.timer) return false;
  source.SendMessage(SCI_SETTEXT, 0, reinterpret_cast<LPARAM>("aba"));
  source.SendMessage(SCI_SETSEL, 0, 0);
  view->m_xml_mode = AU::Search::XmlSearchMode::Scintilla;
  view->m_fo.flags = 0;
  view->m_fo.pattern = L"(";
  bool passed = !view->SciFindNext(source, false, false) && view->LastSearchErrorIsRegexp() &&
    view->LastSearchError().Find(L"(") >= 0 && view->LastSearchError().Find(L"1001") >= 0 && LegacyTodoTest::messageCount == 1;
  passed = !view->SciFindNext(source, false, false) && LegacyTodoTest::messageCount == 1 && passed;
  CSciReplaceDlg replace(view, source);
  replace.m_selvalid = true;
  replace.DoReplace();
  replace.DoReplaceAll();
  passed = view->LastSearchErrorIsRegexp() && LegacyTodoTest::messageCount == 1 && passed;
  view->m_fo.pattern = L"a";
  passed = view->SciFindNext(source, false, false) && view->LastSearchError().IsEmpty() && passed;
  view->m_fo.pattern = L"absent";
  passed = !view->SciFindNext(source, false, false) && !view->LastSearchErrorIsRegexp() && view->LastSearchError().IsEmpty() && LegacyTodoTest::messageCount == 1 && passed;
  view->m_fo.pattern = L"(";
  source.SendMessage(SCI_SETSEL, 3, 3);
  passed = !view->SciFindNext(source, false, false) && LegacyTodoTest::messageCount == 2 && passed;
  passed = !view->SciFindNext(source, false, false) && LegacyTodoTest::messageCount == 2 && passed;
  replace.DoReplaceAll();
  passed = LegacyTodoTest::messageCount == 2 && view->LastSearchErrorIsRegexp() && passed;
  source.SendMessage(SCI_SETTEXT, 0, reinterpret_cast<LPARAM>(""));
  passed = !view->SciFindNext(source, false, false) && view->LastSearchErrorIsRegexp() && LegacyTodoTest::messageCount == 2 && passed;
  source.SendMessage(SCI_SETTEXT, 0, reinterpret_cast<LPARAM>("aba"));
  view->m_fo.pattern = L"(a)";
  view->m_fo.replacement = L"\\1x";
  replace.DoReplaceAll();
  char text[64] = {};
  source.SendMessage(SCI_GETTEXT, _countof(text), reinterpret_cast<LPARAM>(text));
  passed = strcmp(text, "axbax") == 0 && !view->LastSearchErrorIsRegexp() && view->LastSearchError().IsEmpty() && passed;
  source.SendMessage(SCI_SETTEXT, 0, reinterpret_cast<LPARAM>("ab"));
  source.SendMessage(SCI_SETSEL, 0, 0);
  view->m_fo.pattern = L"(?=b)";
  view->m_fo.replacement = L"x";
  const int messagesBeforeReplace = LegacyTodoTest::messageCount;
  replace.m_selvalid = view->SciFindNext(source, false, false);
  passed = replace.m_selvalid && passed;
  replace.DoReplace();
  source.SendMessage(SCI_GETTEXT, _countof(text), reinterpret_cast<LPARAM>(text));
  // Exhausting the zero-length continuation is reported inline in Code.
  passed = strcmp(text, "axb") == 0 && LegacyTodoTest::messageCount == messagesBeforeReplace &&
    view->LastSearchError().IsEmpty() && view->m_search_navigation_notice.IsEmpty() && passed;
  source.SendMessage(SCI_UNDO);
  source.SendMessage(SCI_GETTEXT, _countof(text), reinterpret_cast<LPARAM>(text));
  passed = strcmp(text, "ab") == 0 && passed;
  source.SendMessage(SCI_REDO);
  source.SendMessage(SCI_GETTEXT, _countof(text), reinterpret_cast<LPARAM>(text));
  passed = strcmp(text, "axb") == 0 && passed;
  source.SendMessage(SCI_SETTEXT, 0, reinterpret_cast<LPARAM>("a"));
  source.SendMessage(SCI_EMPTYUNDOBUFFER);
  view->m_fo.pattern = L"\\b";
  replace.DoReplaceAll();
  source.SendMessage(SCI_GETTEXT, _countof(text), reinterpret_cast<LPARAM>(text));
  passed = strcmp(text, "xax") == 0 && passed;
  source.SendMessage(SCI_UNDO);
  source.SendMessage(SCI_GETTEXT, _countof(text), reinterpret_cast<LPARAM>(text));
  passed = strcmp(text, "a") == 0 && passed;
  return passed;
}

static bool RunSourceRegexDiagnosticsForTest(CFBEView* view, CWindow source)
{
  return CSciReplaceDlg::RunDiagnosticsForTest(view, source);
}

CMainFrame::~CMainFrame()
{
	if (m_bundledCardSync.joinable()) m_bundledCardSync.join();
	ReleaseScriptResources();
	ReleaseSourceSearchDialogs();
	delete m_doc;
}

void CMainFrame::ReleaseSourceSearchDialogs()
{
	// Both modeless dialog objects retain the current document's CFBEView.
	if (m_doc) {
		m_doc->m_body.CloseFindDialog(m_sci_find_dlg);
		m_doc->m_body.CloseFindDialog(m_sci_replace_dlg);
	}
	delete m_sci_find_dlg;
	delete m_sci_replace_dlg;
	m_sci_find_dlg = nullptr;
	m_sci_replace_dlg = nullptr;
}

LRESULT CMainFrame::OnUnhandledCommand(UINT /* unused: uMsg */, WPARAM wParam, LPARAM lParam, BOOL& /* unused: bHandled */)
{
	if (LOWORD(wParam) == ID_EDIT_PASTE_TEXT && IsSourceActive())
	{
		m_source.SendMessage(SCI_PASTE);
		return 0;
	}
	HWND hFocus = ::GetFocus();
	UINT idCtl = HIWORD(wParam);
	if ((idCtl == 0 || idCtl == 1) && IsSourceActive() && hFocus == m_source &&
		(LOWORD(wParam) == ID_EDIT_UNDO || LOWORD(wParam) == ID_EDIT_REDO)) {
		const bool redo = LOWORD(wParam) == ID_EDIT_REDO;
		if (m_source.SendMessage(redo ? SCI_CANREDO : SCI_CANUNDO))
			m_source.SendMessage(redo ? SCI_REDO : SCI_UNDO);
		else m_xml_script_backend.UndoFromSource(redo);
		return 0;
	}

	// only pass messages to the editors
	if (idCtl == 0 || idCtl == 1)
	{
		if (m_contextAttributeBars.ContainsFocus(hFocus))
				return ::SendMessage(hFocus, WM_COMMAND, wParam, lParam);

		// We need to check that the focused window is a web browser indeed
		if(hFocus == m_view.GetActiveWnd() || ::IsChild(m_view.GetActiveWnd(), hFocus))
		{
			if(IsSourceActive())
			{
				switch (LOWORD(wParam))
				{
					/*case ID_EDIT_UNDO:
						m_source.SendMessage(SCI_UNDO);
						break;*/
					case ID_EDIT_REDO:
						m_source.SendMessage(SCI_REDO);
						break;
					/*case ID_EDIT_CUT:
						m_source.SendMessage(SCI_CUT);
						break;
					case ID_EDIT_COPY:
						m_source.SendMessage(SCI_COPY);
						break;
					case ID_EDIT_PASTE:
						m_source.SendMessage(SCI_PASTE);
						break;*/
					case ID_EDIT_FIND:
						{
						if(!m_sci_find_dlg)
							m_sci_find_dlg = new CSciFindDlg(&m_doc->m_body, m_source);

						if(m_sci_find_dlg->IsValid())
							break;

						m_sci_find_dlg->ShowDialog();
						break;
						}
					case ID_EDIT_FINDNEXT:
						m_doc->m_body.SciFindNext(m_source, false, true);
						break;
					case ID_EDIT_REPLACE:
						{
							if(!m_sci_replace_dlg)
								m_sci_replace_dlg = new CSciReplaceDlg(&m_doc->m_body, m_source);

							if(m_sci_replace_dlg->IsValid())
							break;

							m_sci_replace_dlg->ShowDialog();
							break;
						}
				}
			}
			else
				return ActiveView().SendMessage(WM_COMMAND, wParam, 0);
		}

		if(hFocus == m_document_tree.m_hWnd || ::IsChild(m_document_tree.m_hWnd, hFocus))
			return m_doc->m_body.SendMessage(WM_COMMAND,wParam,0);
	}

	// Last chance to send common commands to any focused window
	switch (LOWORD(wParam))
	{
	case ID_EDIT_UNDO:
		::SendMessage(hFocus, WM_UNDO, 0, 0);
		break;
	case ID_EDIT_REDO:
		::SendMessage(hFocus, EM_REDO, 0, 0);
		break;
	case ID_EDIT_CUT:
		::SendMessage(hFocus, WM_CUT, 0, 0);
		break;
	case ID_EDIT_COPY:
		::SendMessage(hFocus, WM_COPY, 0, 0);
		break;
	case ID_EDIT_PASTE:
		::SendMessage(hFocus, WM_PASTE, 0, 0);
		break;
	case ID_EDIT_INS_SYMBOL:
		::SendMessage(hFocus, WM_CHAR, wParam, 0);
		break;
	}

	return 0;
}

LRESULT CMainFrame::OnDropFiles(UINT, WPARAM wParam, LPARAM, BOOL&)
{
  // Release the shell allocation even if a path allocation or COM call fails.
  struct DropFilesScope {
    HDROP handle;
    ~DropFilesScope() { ::DragFinish(handle); }
  } drop = { reinterpret_cast<HDROP>(wParam) };
  if (m_automation_controller_token) return 0;
  try
  {
    const UINT count = ::DragQueryFileW(drop.handle, 0xFFFFFFFF, nullptr, 0);
    std::vector<CString> paths;
    bool hasDocument = false;
    bool hasFolder = false;
    int importer = -1;
    for (UINT index = 0; index < count; ++index)
    {
      const UINT length = ::DragQueryFileW(drop.handle, index, nullptr, 0);
      CString path;
      wchar_t* buffer = path.GetBuffer(length + 1);
      const UINT copied = ::DragQueryFileW(drop.handle, index, buffer, length + 1);
      path.ReleaseBuffer(copied);
      if (path.IsEmpty()) continue;
      const DWORD attributes = ::GetFileAttributesW(path);
      if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY)) {
        hasFolder = true;
      } else {
        hasDocument = hasDocument || IsSupportedFictionBookFile(path) ||
          DetectDocumentContainerKind(path) != DocumentContainerKind::None;
        if (importer < 0 && attributes != INVALID_FILE_ATTRIBUTES) {
          const CString extension(ATLPath::FindExtension(path));
          for (int candidate = 0; candidate < m_plugins.ImportPlugins().GetSize(); ++candidate) {
            const auto* plugin = m_plugins.Manager().FindPlugin(m_plugins.ImportPlugins()[candidate]);
            if (plugin && !extension.IsEmpty() &&
              (extension.CompareNoCase(plugin->extension) == 0 ||
                std::any_of(plugin->alternateFormats.begin(), plugin->alternateFormats.end(),
                  [&](const auto& alternate) { return extension.CompareNoCase(alternate.extension.c_str()) == 0; }))) {
              importer = candidate;
              break;
            }
          }
        }
      }
      paths.push_back(path);
    }
    if (paths.empty()) return 0;
    if (hasFolder || (importer >= 0 && paths.size() > 1)) {
      ShowBatchConversionDialog(false, paths);
      return 0;
    }
    if (importer >= 0 && !hasDocument) {
      ImportBook(importer, paths.front());
      return 0;
    }
    if (hasDocument)
    {
      // A document drop keeps its established open/MRU behavior only when
      // unambiguous. Never replace the current book as part of a batch.
      if (paths.size() != 1)
      {
        U::MessageBox(m_hWnd, FbeLoadRuntimeStringByKey(L"fbe.drop.documents_batch",
          L"Drop one book or archive to open it, or drop images only. The current book has not been changed."),
          L"FictionBook Editor", MB_OK | MB_ICONWARNING);
        return 0;
      }
      if (LoadFile(paths.front()) == OK)
      {
        if (m_document_session.Location().IsArchive()) FbeRecentDocuments::RememberArchiveMruRecord(m_recentDocuments.List(), m_document_session.Location());
        else FbeRecentDocuments::RememberNormalMruRecord(m_recentDocuments.List(), m_doc->m_filename);
      }
      return 0;
    }
    if (!m_doc) {
      U::MessageBox(m_hWnd, FbeLoadRuntimeStringByKey(L"fbe.batch_conversion.unsupported_drop",
        L"The dropped files cannot be opened or imported.") + L"\n" + paths.front(),
        L"FictionBook Editor", MB_OK | MB_ICONWARNING);
      return 0;
    }
    const std::vector<ImageImportFileType> types = ImageImportFileTypes();
    MSHTML::IHTMLTxtRangePtr insertionRange(m_doc->m_body.Document()->selection->createRange());
    CComPtr<IOleUndoManager> undoManager;
    CComPtr<IOleParentUndoUnit> undoParent;
    m_doc->m_body.OpenDropUndoGroup(undoManager, undoParent);
    struct EndDropUndo {
      IOleUndoManager* manager;
      IOleParentUndoUnit* parent;
      bool open = true;
      HRESULT Close() {
        if (!open) return S_OK;
        const HRESULT closed = CFBEView::CloseDropUndoGroup(manager, parent, true);
        if (SUCCEEDED(closed)) open = false;
        return closed;
      }
      ~EndDropUndo() {
        const HRESULT closed = Close();
        if (FAILED(closed)) U::ReportError(closed);
      }
    } undo = { undoManager, undoParent };
    MSHTML::IHTMLElementPtr previous;
    for (const CString& path : paths)
    {
      bool supported = false;
      for (const ImageImportFileType& type : types)
        if (type.wildcard != L"*.*" && ::PathMatchSpecW(path, type.wildcard)) { supported = true; break; }
      if (!supported)
      {
        const CString message = FbeLoadRuntimeStringByKey(L"fbe.drop.unsupported",
          L"This file is not a supported image and was skipped:");
        U::MessageBox(m_hWnd, message + L"\n" + path, L"FictionBook Editor", MB_OK | MB_ICONWARNING);
        continue;
      }
      try
      {
        m_doc->m_body.SetFocus();
        if (insertionRange) insertionRange->select();
        if (!m_doc->m_body.bCall(L"InsImage"))
        {
          const CString message = FbeLoadRuntimeStringByKey(L"fbe.drop.image_position",
            L"Place the caret in a section paragraph before inserting this image:");
          U::MessageBox(m_hWnd, message + L"\n" + path, L"FictionBook Editor", MB_OK | MB_ICONWARNING);
          continue;
        }
        MSHTML::IHTMLElementPtr inserted;
        // Order is part of the same per-image DOM snapshot and transaction.
        if (FAILED(m_doc->m_body.AddImage(path, false, std::addressof(inserted), previous))) continue;
        if (inserted) { previous = inserted; insertionRange = m_doc->m_body.Document()->selection->createRange(); }
      }
      catch (_com_error& error) { U::ReportError(error); }
    }
    CheckError(undo.Close());
  }
  catch (_com_error& error) { U::ReportError(error); }
  catch (const std::bad_alloc&) { U::ReportError(E_OUTOFMEMORY); }
  return 0;
}

// drag & drop to the BODY window
LRESULT CMainFrame::OnNavigate(WORD, WORD, HWND, BOOL&)
{
  CString   url(m_doc->m_body.NavURL());
  if (!url.IsEmpty())
  {
	  CString ext(ATLPath::FindExtension(url));
	  if (IsSupportedFictionBookFile(url) || DetectDocumentContainerKind(url) != DocumentContainerKind::None)
	  {
		if (LoadFile(url)==OK)
		{
			if (m_document_session.Location().IsArchive()) FbeRecentDocuments::RememberArchiveMruRecord(m_recentDocuments.List(), m_document_session.Location());
			else FbeRecentDocuments::RememberNormalMruRecord(m_recentDocuments.List(), m_doc->m_filename);
		}
	  }
	  else if ((ext.CompareNoCase(L".JPG") == 0) || (ext.CompareNoCase(L".JPEG") == 0) || (ext.CompareNoCase(L".PNG") == 0))
	  {
		  m_doc->m_body.AddImage(url, false);
	  }
  }
  return 0;
}

// commands
#include "document/ClosedDocumentPresentation.inl"
LRESULT CMainFrame::OnFileNew(WORD, WORD, HWND, BOOL&)
{
  if (m_automation_controller_token || (m_doc && m_doc->RecoverySnapshotInProgress())) return 0;
  if (!DiscardChanges())
    return 0;

  DocumentLifecycleController lifecycle(*this, m_doc, m_document_session, m_view);
  if (lifecycle.NewDocument().Succeeded()) PresentNewDocument();
  return 0;
}

void CMainFrame::ResetSourceForNewDocument()
{
	m_source.SendMessage(SCI_SETREADONLY, FALSE);
	m_source.SendMessage(SCI_CLEARALL);
	m_source.SendMessage(SCI_EMPTYUNDOBUFFER);
	m_source.SendMessage(SCI_SETSAVEPOINT);
	ClearSourceValidationAnnotations();
	m_bad_xml = false; m_bad_filename.Empty();
}

void CMainFrame::PresentNewDocument()
{
	ResetSourceForNewDocument();
	AttachDocument(m_doc);
	// Closing a book leaves focus on the empty container. Focusing that same
	// container again does not forward WM_SETFOCUS to the new editor.
	if (::GetActiveWindow() == m_hWnd) m_doc->m_body.SetFocus();
	m_doc->PositionNewCaret();
	ResetStatusForDocument();
	// Attaching the freshly created template visits Description and Body, whose
	// initialization can update the DOM. Establish the baseline only here,
	// before returning control to the user; imported documents stay dirty.
	m_doc->MarkSavePoint();
	m_doc->CaptureNewTemplateBaseline();
}

LRESULT CMainFrame::OnFileOpen(WORD, WORD, HWND, BOOL& /* unused: bHandled */)
{
  if (LoadFile()==OK)
  {
	if (m_document_session.Location().IsArchive()) FbeRecentDocuments::RememberArchiveMruRecord(m_recentDocuments.List(), m_document_session.Location());
	else FbeRecentDocuments::RememberNormalMruRecord(m_recentDocuments.List(), m_doc->m_filename);
	if(_Settings.RestoreFilePosition())
	{
		int saved_pos = U::GetFileSelectedPos(m_doc->m_filename);
		GoTo(saved_pos);
	}
  }
  return 0;
}

LRESULT CMainFrame::OnFileOpenMRU(WORD /* unused: wNotifyCode */, WORD wID, HWND /* unused: hWndCtl */, BOOL& /* unused: bHandled */)
{
	CString filename;
	DocumentLocation archiveLocation;
	bool archiveMru = false;
	if (!m_recentDocuments.Resolve(wID, filename, archiveLocation, archiveMru)) return 0;

	const FILE_OP_STATUS result = archiveMru ? LoadFile(archiveLocation.storagePath, &archiveLocation) : LoadFile(filename);
	const DocumentLocation location = archiveMru ? archiveLocation : DocumentLocation();
	const DocumentLifecycleResult lifecycle = result == OK ? DocumentLifecycleController::Completed(location, archiveMru) :
		result == CANCELLED ? DocumentLifecycleController::Cancelled(location, archiveMru) :
		DocumentLifecycleController::Failed(location, archiveMru);
	switch(lifecycle.status)
	{
		case DocumentLifecycleStatus::Success:
			m_recentDocuments.OnOpened(wID, filename, archiveLocation, archiveMru);
			// added by SeNS
			if(_Settings.RestoreFilePosition())
			{
				int saved_pos = U::GetFileSelectedPos(m_doc->m_filename);
				GoTo(saved_pos);
			}
			break;
		case DocumentLifecycleStatus::Failed:
			m_recentDocuments.OnFailed(wID);
			break;
		case DocumentLifecycleStatus::Cancelled:
			if (archiveMru) m_recentDocuments.OnCancelledArchive(archiveLocation);
			break;
	}

	return 0;
}

LRESULT CMainFrame::OnFileSave(WORD, WORD, HWND, BOOL&)
{
  SaveFile(false);
  return 0;
}

LRESULT CMainFrame::OnFileSaveAs(WORD, WORD, HWND, BOOL&)
{
  SaveFile(true);
  return 0;
}

LRESULT CMainFrame::OnViewToolBar(WORD, WORD wID, HWND, BOOL&)
{
  int nBandIndex = m_rebar.IdToIndex(wID);
  BOOL bVisible = !IsBandVisible(wID);
  m_rebar.ShowBand(nBandIndex, bVisible);
  UISetCheck(wID, bVisible);

  if(wID == 60164 || wID == 60165)
  {
	if (wID == 60164) wID++; else wID--;
	nBandIndex = m_rebar.IdToIndex(wID);
	m_rebar.ShowBand(nBandIndex, bVisible);
	UISetCheck(wID, bVisible);
  }

  UpdateLayout();
  return 0;
}

LRESULT CMainFrame::OnViewStatusBar(WORD, WORD, HWND, BOOL&)
{
  BOOL bVisible = !m_status.IsWindowVisible();
  ::ShowWindow(m_hWndStatusBar, bVisible ? SW_SHOWNOACTIVATE : SW_HIDE);
  UISetCheck(ID_VIEW_STATUS_BAR, bVisible);
  UpdateLayout();
  return 0;
}

LRESULT CMainFrame::OnViewFastMode(WORD, WORD, HWND, BOOL&)
{
	bool mode = m_doc->GetFastMode();
    mode = !mode;
	m_doc->SetFastMode(mode);
	_Settings.SetFastMode(m_doc->GetFastMode(), true);
	UISetCheck(ID_VIEW_FASTMODE, mode);
	UpdateLayout();
	return 0;
}

namespace
{
LRESULT CALLBACK CaretMarkerWindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
	if(message == WM_NCHITTEST) return HTTRANSPARENT;
	if(message == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
	if(message == WM_PAINT)
	{
		PAINTSTRUCT paint = {};
		HDC dc = ::BeginPaint(window, &paint);
		RECT area = {};
		::GetClientRect(window, &area);
		HBRUSH brush = ::CreateSolidBrush(::GetSysColor(COLOR_HIGHLIGHT));
		::FillRect(dc, &area, brush);
		::DeleteObject(brush);
		::EndPaint(window, &paint);
		return 0;
	}
	return ::DefWindowProcW(window, message, wParam, lParam);
}

LRESULT CALLBACK CaretMarkerFocusProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam,
	UINT_PTR, DWORD_PTR reference)
{
	if(message == WM_KILLFOCUS || message == WM_NCDESTROY)
		static_cast<CMainFrame*>(reinterpret_cast<void*>(reference))->HideCaretMarker();
	return ::DefSubclassProc(window, message, wParam, lParam);
}
}

void CMainFrame::HideCaretMarker()
{
	KillTimer(CARET_MARKER_TIMER_ID);
	if(m_caret_marker_focus)
	{
		::RemoveWindowSubclass(m_caret_marker_focus, CaretMarkerFocusProc, 1);
		m_caret_marker_focus = NULL;
	}
	if(m_caret_marker)
	{
		::DestroyWindow(m_caret_marker);
		m_caret_marker = NULL;
	}
}

LRESULT CMainFrame::OnCaretMarkerActivation(UINT message, WPARAM wParam, LPARAM, BOOL& handled)
{
	if (m_doc)
	{
		if (message == WM_ACTIVATEAPP) m_doc->m_body.SetSearchOverlayApplicationActive(wParam != 0);
		else m_doc->m_body.RepositionSearchOverlay();
	}
	if((message == WM_ACTIVATEAPP && !wParam) ||
		(message == WM_ACTIVATE && LOWORD(wParam) == WA_INACTIVE))
	{
		HideCaretMarker();
		if(m_document_tree.m_tree.m_tree.IsWindow())
			m_document_tree.m_tree.m_tree.HideScriptPreviewOnDeactivate();
	}
	handled = FALSE;
	return 0;
}

LRESULT CMainFrame::OnViewShowTextCaret(WORD, WORD, HWND, BOOL&)
{
	if(IsSourceActive() || !m_doc || ::GetForegroundWindow() != m_hWnd)
	{
		HideCaretMarker();
		return 0;
	}
	HWND editorWindow = m_view.GetActiveWnd();
	HWND focus = ::GetFocus();
	if(!editorWindow || !focus || (focus != editorWindow && !::IsChild(editorWindow, focus)))
	{
		HideCaretMarker();
		return 0;
	}
	CFBEView* editor = &m_doc->m_body;
	if(!editor->HasDoc()) { HideCaretMarker(); return 0; }
	MSHTML::IDisplayServicesPtr display(editor->Document());
	MSHTML::IHTMLCaretPtr caret;
	if(!display || FAILED(display->GetCaret(&caret)) || !caret) { HideCaretMarker(); return 0; }
	long visible = 0;
	MSHTML::tagPOINT point = {};
	if(FAILED(caret->IsVisible(&visible)) || visible == 0 ||
		FAILED(caret->GetLocation(&point, true))) { HideCaretMarker(); return 0; }
	static const wchar_t className[] = L"FBE.Next.CaretMarker";
	WNDCLASSW windowClass = {};
	windowClass.lpfnWndProc = CaretMarkerWindowProc;
	windowClass.hInstance = _Module.GetModuleInstance();
	windowClass.lpszClassName = className;
	::RegisterClassW(&windowClass);
	const UINT dpi = UiMetrics::DpiForWindow(editorWindow);
	const int width = UiMetrics::ScaleForDpi(5, dpi);
	const int height = UiMetrics::ScaleForDpi(24, dpi);
	if(m_caret_marker && m_caret_marker_focus != focus) HideCaretMarker();
	if(!m_caret_marker)
	{
		m_caret_marker = ::CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_TRANSPARENT,
			className, L"", WS_POPUP, point.x - width / 2, point.y, width, height,
			m_hWnd, NULL, _Module.GetModuleInstance(), NULL);
		if(!m_caret_marker) return 0;
		if(!::SetWindowSubclass(focus, CaretMarkerFocusProc, 1, reinterpret_cast<DWORD_PTR>(this)))
		{
			HideCaretMarker();
			return 0;
		}
		m_caret_marker_focus = focus;
	}
	::SetWindowPos(m_caret_marker, HWND_TOPMOST, point.x - width / 2, point.y, width, height,
		SWP_NOACTIVATE | SWP_SHOWWINDOW);
	if(!SetTimer(CARET_MARKER_TIMER_ID, 1100)) HideCaretMarker();
	return 0;
}

LRESULT CMainFrame::OnViewTree(WORD, WORD, HWND, BOOL&)
{
	if(m_editor_view_state.Current() != BODY && !(m_editor_view_state.Current() == DESC && _Settings.ShowTreeInDescription()))
		return 0;

	BOOL bVisible = !_Settings.ViewDocumentTree();
	m_document_tree.ShowWindow(bVisible ? SW_SHOWNOACTIVATE : SW_HIDE);
	UISetCheck(ID_VIEW_TREE, bVisible);
	m_splitter.SetSinglePaneMode(bVisible ? SPLIT_PANE_NONE : SPLIT_PANE_RIGHT);
	_Settings.SetViewDocumentTree(bVisible != 0 , TRUE);
	if (bVisible) RebuildDocumentTree();

	return 0;
}

LRESULT CMainFrame::OnViewOptions(WORD, WORD, HWND, BOOL&)
{
	const DWORD previousInterfaceLanguage = _Settings.GetInterfaceLanguageID();
	const bool previousShowFullPathInWindowTitle = _Settings.GetShowFullPathInWindowTitle();
	const EditorConfigurationSnapshot previousConfiguration = CaptureEditorConfigurationSnapshot();
	bool bFind = m_doc->m_body.CloseFindDialog(m_doc->m_body.m_find_dlg);
	bool bReplace = m_doc->m_body.CloseFindDialog(m_doc->m_body.m_replace_dlg);

	bool bSciFind = m_doc->m_body.CloseFindDialog(m_sci_find_dlg);
	bool bSciRepl = m_doc->m_body.CloseFindDialog(m_sci_replace_dlg);

	int find_repl = (bFind || bSciFind) ? 1 : ((bReplace || bSciRepl) ? 2 : 0);

	if(ShowSettingsDialog(m_hWnd))
	{
		if(previousInterfaceLanguage != _Settings.GetInterfaceLanguageID())
		{
			FbeResetRuntimeLocalization();
			RefreshLocalizedMainFrameUi();
		}
		if (previousShowFullPathInWindowTitle != _Settings.GetShowFullPathInWindowTitle())
			m_need_title_update = true;

		const EditorConfigurationSnapshot currentConfiguration = CaptureEditorConfigurationSnapshot();
		if (!(previousConfiguration == currentConfiguration) || _Settings.NeedRestart())
		{
			if (HasOnlySoftHyphenConfigurationChanged(previousConfiguration, currentConfiguration))
			{
				if (m_doc) m_doc->m_body.QueueNbspMarkerRefresh();
				_Settings.Save();
			}
			else if (HasOnlyEditorBackgroundConfigurationChanged(previousConfiguration, currentConfiguration))
			{
				ApplyEditorBackgroundChanges();
			}
			else if (HasOnlySourceEditorConfigurationChanged(previousConfiguration, currentConfiguration))
			{
				ApplyXmlSourceEditorChanges();
			}
			else
			{
				ApplyConfChanges(HasDocumentStyleConfigurationChanged(previousConfiguration, currentConfiguration));
			}
		}
		else
		{
			// Окно общих настроек не меняет hotkey- или word-коллекции.
			// Их XML-сериализация здесь не нужна и могла аварийно завершиться
			// на старых пользовательских настройках при смене только языка.
			_Settings.Save();
		}
	}

	switch(find_repl)
	{
	case 1:
		SendMessage(WM_COMMAND, ID_EDIT_FIND, NULL);
		break;
	case 2:
		SendMessage(WM_COMMAND, ID_EDIT_REPLACE, NULL);
		break;
	}

	return 0;
}

namespace {
void ShowFb3PluginMessage(HWND owner, const CString& text, UINT icon)
{
  if (text.IsEmpty() || RuntimeTests::IsScenario(L"import-fb3") || RuntimeTests::IsScenario(L"export-fb3")) return;
  ::MessageBoxW(owner, text, L"FictionBook 3", MB_OK | icon);
}
}

LRESULT CMainFrame::OnToolsImport(WORD, WORD wID, HWND, BOOL&) {
  ImportBook(wID - ID_IMPORT_BASE);
  return 0;
}

LRESULT CMainFrame::OnBatchConversion(WORD, WORD command, HWND, BOOL&) {
  ShowBatchConversionDialog(command == ID_FILE_BATCH_EXPORT);
  return 0;
}

void CMainFrame::ShowBatchConversionDialog(bool exporting, const std::vector<CString>& paths) {
  std::vector<std::filesystem::path> inputs;
  for (const auto& path : paths) inputs.emplace_back(path.GetString());
  const auto formats = FbeConversion::AvailableFormats(m_plugins.Manager().GetPlugins());
  FbeConversion::ShowBatchConversion(m_hWnd,
    exporting ? FbeConversion::Direction::Export : FbeConversion::Direction::Import,
    formats, std::move(inputs), U::GetProgDirFile(L"FBEConvertCLI.exe").GetString(),
    [this, exporting](const FbeConversion::Format& format) {
      return FindBatchFormatSettings(exporting, format.id);
    });
}

std::function<HRESULT(HWND)> CMainFrame::FindBatchFormatSettings(bool exporting, const std::wstring& format) {
  auto& manager = m_plugins.Manager();
  const auto* descriptor = FbeConversion::FindConverter(manager.GetPlugins(),
    exporting ? FbeConversion::Direction::Export : FbeConversion::Direction::Import, format);
  if (!descriptor) return {};
  IUnknownPtr instance;
  if (FAILED(manager.CreateInstance(descriptor->clsid, instance))) return {};
  const CComQIPtr<IFBEConversionSettingsDialog> settings(instance);
  if (!settings) return {};
  const auto result = manager.NegotiateApi(descriptor->clsid, instance);
  return [settings, descriptor, result](HWND owner) {
    if (FAILED(result)) return result;
    PluginNoticeIcons icons(owner, descriptor);
    return settings->ShowConversionSettings(static_cast<LONGLONG>(reinterpret_cast<INT_PTR>(owner)));
  };
}

void CMainFrame::ImportBook(int pluginIndex, LPCWSTR sourcePath) {
  if (pluginIndex < 0 || pluginIndex >= m_plugins.ImportPlugins().GetSize()) return;
  const CLSID& pluginClsid = m_plugins.ImportPlugins()[pluginIndex];
  PluginNoticeIcons noticeIcons(m_hWnd, m_plugins.Manager().FindPlugin(pluginClsid));
  const PluginImportResult execution = m_plugin_execution.Import(m_plugins.Manager(),
    pluginClsid, m_hWnd, _Settings.GetInterfaceLanguageName(), sourcePath);
  if (execution.Cancelled()) return;
  if (!execution.Succeeded()) {
    if (!execution.error.IsEmpty()) ShowFb3PluginMessage(m_hWnd, execution.error, MB_ICONERROR);
    else if (execution.failure != PluginExecutionFailure::InterfaceUnavailable &&
      execution.failure != PluginExecutionFailure::ResultStream)
      U::ReportError(execution.hr);
    return;
  }
  try {
    if (!execution.document) {
      U::MessageBox(MB_OK|MB_ICONERROR, IDS_ERRMSGBOX_CAPTION, IDS_IMPORT_XML_ERR_MSG);
    } else if (DiscardChanges()) {
      DocumentLifecycleController lifecycle(*this, m_doc, m_document_session, m_view);
      if (lifecycle.Import(execution.document, execution.suggestedFilename).Succeeded()) {
        PresentImportedDocument();
        if (!execution.suggestedFilename.IsEmpty()) U::SetCurrentDirectoryToFile(execution.suggestedFilename);
        m_plugins.SetLastCommand(static_cast<UINT>(pluginIndex + ID_IMPORT_BASE));
        ShowFb3PluginMessage(m_hWnd, execution.warning, MB_ICONWARNING);
      } else U::ReportError(E_FAIL);
    }
  } catch (_com_error& error) { U::ReportError(error); }
  catch (const std::bad_alloc&) { U::ReportError(E_OUTOFMEMORY); }
}

void CMainFrame::PresentImportedDocument()
{
    m_source.SendMessage(SCI_SETREADONLY, FALSE);
    m_source.SendMessage(SCI_CLEARALL);
    m_source.SendMessage(SCI_EMPTYUNDOBUFFER);
    m_source.SendMessage(SCI_SETSAVEPOINT);
    ClearSourceValidationAnnotations();
    m_bad_xml = false; m_bad_filename.Empty();
    m_recovery.DeleteIfWritten();
    m_recovery_saved_generation = m_recovery_generation;
    AttachDocument(m_doc);
    ResetStatusForDocument();
}

LRESULT CMainFrame::OnToolsExport(WORD, WORD wID, HWND, BOOL&)
{
	if (!m_document_session.HasDocument()) return 0;
	wID -= ID_EXPORT_BASE;
	if(wID<m_plugins.ExportPlugins().GetSize())
	{
		const CLSID& pluginClsid = m_plugins.ExportPlugins()[wID];
		PluginNoticeIcons noticeIcons(m_hWnd, m_plugins.Manager().FindPlugin(pluginClsid));
		try
		{
			PluginExportRequest request;
			request.clsid = pluginClsid; request.owner = m_hWnd;
			request.interfaceLanguage = _Settings.GetInterfaceLanguageName();
			request.document = m_doc->CreateDOM(m_doc->m_encoding, false);
			request.sourceFilename = m_doc->m_namevalid ? m_doc->m_filename.GetString() : L"";
			request.documentEncoding = m_doc->m_encoding;
			const PluginExecutionResult execution = m_plugin_execution.Export(m_plugins.Manager(), request);
			if (execution.Cancelled()) return 0;
			if (!execution.Succeeded()) {
				if (!execution.error.IsEmpty()) ShowFb3PluginMessage(m_hWnd, execution.error, MB_ICONERROR);
				else if (execution.failure != PluginExecutionFailure::InterfaceUnavailable)
					U::ReportError(execution.hr);
				return 0;
			}
			m_plugins.SetLastCommand(wID + ID_EXPORT_BASE);
			ShowFb3PluginMessage(m_hWnd, execution.warning, MB_ICONWARNING);
			return 0;
		}
		catch(_com_error& e)
		{
			U::ReportError(e);
		}
	}
	return 0;
}

LRESULT CMainFrame::OnLastPlugin(WORD, WORD /* unused: wID */, HWND, BOOL&)
{
	if(m_plugins.LastCommand())
		::SendMessage(m_hWnd, WM_COMMAND, m_plugins.LastCommand(), NULL);
	return 0;
}

LRESULT CMainFrame::OnToolsWords(WORD, WORD, HWND, BOOL&)
{
	if(IsSourceActive())
		ShowView(BODY);

	if(m_Speller)
		m_Speller->EndDocumentCheck();

	bool bFind = m_doc->m_body.CloseFindDialog(m_doc->m_body.m_find_dlg);
	bool bReplace = m_doc->m_body.CloseFindDialog(m_doc->m_body.m_replace_dlg);

	int find_repl = bFind ? 1 : (bReplace ? 2 : 0);
	ShowWordsDialog(*m_doc, m_hWnd);

	switch(find_repl)
	{
	case 1:
		SendMessage(WM_COMMAND, ID_EDIT_FIND, NULL);
		break;
	case 2:
		SendMessage(WM_COMMAND, ID_EDIT_REPLACE, NULL);
		break;
	}

	return 0;
}

LRESULT CMainFrame::OnToolsOptions(WORD, WORD, HWND, BOOL&)
{
	SettingsOpenTrace trace(L"command");
	const DWORD previousInterfaceLanguage = _Settings.GetInterfaceLanguageID();
	const bool previousShowFullPathInWindowTitle = _Settings.GetShowFullPathInWindowTitle();
	const EditorConfigurationSnapshot previousConfiguration = [&] {
		SettingsOpenTrace::Stage stage(L"settings.capture_editor_configuration");
		return CaptureEditorConfigurationSnapshot();
	}();
	if(m_Speller) {
		SettingsOpenTrace::Stage stage(L"settings.stop_spellcheck");
		m_Speller->EndDocumentCheck();
	}

	auto closeFind = [&](auto& dialog, const wchar_t* name) {
		SettingsOpenTrace::Stage stage(name);
		return m_doc->m_body.CloseFindDialog(dialog);
	};
	const bool bFind = closeFind(m_doc->m_body.m_find_dlg, L"settings.close_find_replace.body_find");
	const bool bReplace = closeFind(m_doc->m_body.m_replace_dlg, L"settings.close_find_replace.body_replace");
	const bool bSciFind = closeFind(m_sci_find_dlg, L"settings.close_find_replace.source_find");
	const bool bSciRepl = closeFind(m_sci_replace_dlg, L"settings.close_find_replace.source_replace");
	if(SettingsOpenTrace::Current()) {
		SettingsOpenTrace::Count(L"settings.document_present", m_doc && m_document_session.HasDocument() ? 1 : 0);
		SettingsOpenTrace::Count(L"settings.find_replace_present", bFind || bReplace || bSciFind || bSciRepl ? 1 : 0);
		SettingsOpenTrace::Count(L"settings.spellcheck_enabled", _Settings.GetUseSpellChecker() ? 1 : 0);
	}

	int find_repl = (bFind || bSciFind) ? 1 : ((bReplace || bSciRepl) ? 2 : 0);

	if(ShowSettingsDialog(m_hWnd))
	{
		if(previousInterfaceLanguage != _Settings.GetInterfaceLanguageID())
		{
			FbeResetRuntimeLocalization();
			RefreshLocalizedMainFrameUi();
		}
		if (previousShowFullPathInWindowTitle != _Settings.GetShowFullPathInWindowTitle())
			m_need_title_update = true;

		const EditorConfigurationSnapshot currentConfiguration = CaptureEditorConfigurationSnapshot();
		if (!(previousConfiguration == currentConfiguration) || _Settings.NeedRestart())
		{
			if (HasOnlySoftHyphenConfigurationChanged(previousConfiguration, currentConfiguration))
			{
				if (m_doc) m_doc->m_body.QueueNbspMarkerRefresh();
			}
			else if (HasOnlyEditorBackgroundConfigurationChanged(previousConfiguration, currentConfiguration))
			{
				ApplyEditorBackgroundChanges(false);
			}
			else if (HasOnlySourceEditorConfigurationChanged(previousConfiguration, currentConfiguration))
			{
				ApplyXmlSourceEditorChanges(false);
			}
			else
			{
				ApplyConfChanges(HasDocumentStyleConfigurationChanged(previousConfiguration, currentConfiguration), false);
			}
		}
	}

	switch(find_repl)
	{
	case 1:
		SendMessage(WM_COMMAND, ID_EDIT_FIND, NULL);
		break;
	case 2:
		SendMessage(WM_COMMAND, ID_EDIT_REPLACE, NULL);
		break;
	}

	return 0;
}

LRESULT CMainFrame::OnProfileCommand(WORD, WORD command, HWND, BOOL&)
{
    const auto text = [](LPCWSTR key, LPCWSTR fallback) { return FbeLoadRuntimeStringByKey(key, fallback); };
    const auto label = text(L"fbe.profile.title", L"FBE Next profile");
    FbeProfile::RollbackReport rollback;
    const auto showError = [&](HRESULT error) {
        if (!rollback.empty()) {
            ShowProfileRollback(m_hWnd, label, rollback);
            return;
        }
        CString message = text(L"fbe.profile.failed", L"The profile operation could not be completed.");
        message += L"\r\n" + CString(_com_error(error).ErrorMessage());
        U::MessageBox(m_hWnd, message, label, MB_OK | MB_ICONWARNING);
    };
    if (command == ID_PROFILE_OPEN_FOLDER) {
        const auto result = reinterpret_cast<INT_PTR>(::ShellExecuteW(m_hWnd, L"open",
            DeploymentContext::SettingsDirectory().c_str(), nullptr, nullptr, SW_SHOWNORMAL));
        if (result <= 32) showError(HRESULT_FROM_WIN32(static_cast<DWORD>(result)));
        return 0;
    }
    if (m_automation_controller_token || !FbeScripts::ExecutionContexts().empty()) return 0;
    const bool exporting = command == ID_PROFILE_EXPORT;
    const CString title = exporting ? text(L"fbe.profile.export", L"Export profile") :
        text(L"fbe.profile.import", L"Import profile");
    try {
        if (!exporting && FbeProfile::HasQueuedProfile()) {
            const auto prompt = text(L"fbe.profile.cancel_pending",
                L"A profile change is scheduled for the next start. Cancel the scheduled operation?");
            if (U::MessageBox(m_hWnd, prompt, title, MB_YESNO | MB_DEFBUTTON2 | MB_ICONQUESTION) != IDYES)
                return 0;
            CheckError(FbeProfile::CancelQueuedProfile());
        }
        FbeProfile::Archive profile;
        FbeProfile::Selection all;
        all.set();
        CString preview;
        CString skipped;
        const CString zipLabel = text(L"fbe.profile.zip", L"FBE profile ZIP");
        const CString settingsLabel = text(L"fbe.profile.classic_settings", L"FBE Settings.xml");
        const COMDLG_FILTERSPEC filters[] = {{zipLabel, L"*.zip"}, {settingsLabel, L"Settings.xml"}};
        ModernFileDialog::Request request;
        request.title = title.GetString();
        request.save = exporting;
        request.fileMustExist = !exporting;
        request.pathMustExist = true;
        request.overwritePrompt = exporting;
        request.defaultExtension = L"zip";
        request.filters = filters;
        request.filterCount = exporting ? 1 : _countof(filters);
        const auto flush = [&]() {
            PersistProfileState();
            CString reason;
            if (!_Settings.TrySave(reason)) CheckError(HRESULT_FROM_WIN32(ERROR_WRITE_FAULT));
        };
        if (!exporting) {
            const auto source = ModernFileDialog::Show(m_hWnd, request);
            if (source.outcome == ModernFileDialog::Outcome::Cancelled) return 0;
            if (source.outcome != ModernFileDialog::Outcome::Accepted) CheckError(source.error);
            const auto& path = source.paths.front();
            const bool folder = _wcsicmp(::PathFindExtensionW(path.c_str()), L".xml") == 0;
            const auto result = folder ? FbeProfile::ReadFolderProfile(_Settings, path.c_str(), profile, skipped) :
                FbeProfile::ReadArchive(path.c_str(), profile);
            CheckError(result);
            preview.Format(text(L"fbe.profile.source", L"Source FBE %s."), profile.editorVersion.c_str());
            if (!skipped.IsEmpty()) {
                if (skipped.GetLength() > 150) skipped = skipped.Left(149) + L"…";
                preview += L"\r\n" + text(L"fbe.profile.skipped", L"Unsupported in this profile: ") + skipped;
            }
        }
        const auto available = exporting ? all : FbeProfile::AvailableComponents(profile);
        if (available.none()) CheckError(HRESULT_FROM_WIN32(ERROR_NO_DATA));
        const bool canRestore = profile.backupComponents != 0;
        std::unique_ptr<FbeProfile::AssignmentPreview> inspector;
        if (!exporting) inspector = std::make_unique<FbeProfile::AssignmentPreview>(std::move(profile), _Settings);
        CProfileTransferDialog dialog(title, preview, available, exporting, canRestore, inspector.get());
        if (dialog.DoModal(m_hWnd) != IDOK) return 0;
        if (exporting) {
            flush();
            auto selected = dialog.selected;
            // Toolbar and hotkey assignments carry script identities with them.
            if (selected.test(static_cast<size_t>(FbeProfile::Component::Toolbars)) ||
                selected.test(static_cast<size_t>(FbeProfile::Component::Hotkeys)))
                selected.set(static_cast<size_t>(FbeProfile::Component::ScriptIdentity));
            const auto captured = FbeProfile::CaptureProfile(_Settings, profile, selected, dialog.backup);
            CheckError(captured);
            if (captured == S_FALSE) CheckError(HRESULT_FROM_WIN32(ERROR_NO_DATA));
            request.initialFileName = dialog.backup ? L"FBE-profile-backup.zip" : L"FBE-profile.zip";
            const auto destination = ModernFileDialog::Show(m_hWnd, request);
            if (destination.outcome == ModernFileDialog::Outcome::Cancelled) return 0;
            if (destination.outcome != ModernFileDialog::Outcome::Accepted) CheckError(destination.error);
            CheckError(FbeProfile::WriteArchive(destination.paths.front().c_str(), profile, true, &rollback));
            U::MessageBox(m_hWnd, text(L"fbe.profile.exported", L"The profile archive was saved."), label, MB_OK | MB_ICONINFORMATION);
        } else {
            profile = inspector->Finish();
            FbeProfile::KeepComponents(profile, dialog.selected);
            const auto mode = dialog.restoreMode;
            if (mode == FbeProfile::RestoreMode::Import && profile.files.empty())
                CheckError(HRESULT_FROM_WIN32(ERROR_NO_DATA));
            flush();
            FbeProfile::AssignmentReport checked;
            CheckError(FbeProfile::InspectAssignments(profile, FbeProfile::AvailableComponents(profile), _Settings, checked, mode));
            FbeProfile::RestorePlan approval;
            if (mode == FbeProfile::RestoreMode::Exact) {
                CheckError(FbeProfile::PrepareExactRestore(profile, _Settings, approval));
                CString confirmation, details;
                confirmation.Format(text(L"fbe.profile.restore_exact",
                    L"Files to delete from the profile: %u. Continue with exact restoration?"),
                    static_cast<unsigned>(approval.removals.size()));
                for (const auto& file : approval.removals) {
                    const auto& path = file.native();
                    if (path.rfind(LR"(\\?\UNC\)", 0) == 0) details += L"\\\\" + CString(path.c_str() + 8);
                    else details += path.rfind(LR"(\\?\)", 0) == 0 ? path.c_str() + 4 : path.c_str();
                    details += L"\r\n";
                }
                CProfileReviewDialog review(title, confirmation, details, true);
                if (review.DoModal(m_hWnd) != IDOK) return 0;
            }
            CString snapshot;
            CheckError(FbeProfile::QueueProfile(std::move(profile), _Settings, snapshot, mode,
                mode == FbeProfile::RestoreMode::Exact ? &approval : nullptr));
            CString message = text(L"fbe.profile.restart", L"The profile is ready. Close all FBE Next windows and restart the editor to apply it.");
            if (!snapshot.IsEmpty()) message += L"\r\n\r\n" + text(L"fbe.profile.automatic_backup", L"Backup of the current profile: ") + snapshot;
            U::MessageBox(m_hWnd, message, label, MB_OK | MB_ICONINFORMATION);
        }
    } catch (const _com_error& error) { showError(error.Error()); }
    catch (const CAtlException& error) { showError(error.m_hr); }
    catch (const std::bad_alloc&) { showError(E_OUTOFMEMORY); }
    catch (const std::system_error&) { showError(HRESULT_FROM_WIN32(ERROR_NOT_ENOUGH_MEMORY)); }
    return 0;
}

LRESULT CMainFrame::OnToolsOpenDiagnosticLog(WORD, WORD, HWND, BOOL&)
{
	if(!m_diagnostic_commands.OpenCurrentLog())
	{
		U::MessageBox(m_hWnd,
			GetDiagnosticTraceText(L"fbe.trace.open_failed", L"Не удалось открыть диагностический журнал."),
			GetDiagnosticTraceText(L"fbe.trace.caption", L"Диагностический журнал"), MB_OK | MB_ICONERROR);
	}
	return 0;
}

LRESULT CMainFrame::OnToolsOpenDiagnosticFolder(WORD, WORD, HWND, BOOL&)
{
	if (!m_diagnostic_commands.OpenLogFolder())
		U::MessageBox(m_hWnd, GetDiagnosticTraceText(L"fbe.trace.open_folder_failed", L"Could not open the diagnostic log folder."),
			GetDiagnosticTraceText(L"fbe.trace.caption", L"Diagnostic trace"), MB_OK | MB_ICONERROR);
	return 0;
}

LRESULT CMainFrame::OnToolsCopyDiagnosticLogPath(WORD, WORD, HWND, BOOL&)
{
	const CString currentLogPath(m_diagnostic_commands.CurrentLogPath());
	bool copied = !currentLogPath.IsEmpty() && ::OpenClipboard(m_hWnd);
	if (copied)
	{
		::EmptyClipboard();
		const SIZE_T bytes = (static_cast<SIZE_T>(currentLogPath.GetLength()) + 1) * sizeof(wchar_t);
		HGLOBAL data = ::GlobalAlloc(GMEM_MOVEABLE, bytes);
		void* target = data ? ::GlobalLock(data) : NULL;
		if (!target) { if (data) ::GlobalFree(data); copied = false; }
		else {
			memcpy(target, static_cast<LPCWSTR>(currentLogPath), bytes); ::GlobalUnlock(data);
			copied = ::SetClipboardData(CF_UNICODETEXT, data) != NULL;
			if (!copied) ::GlobalFree(data);
		}
		::CloseClipboard();
	}
	if (!copied)
		U::MessageBox(m_hWnd, GetDiagnosticTraceText(L"fbe.trace.copy_path_failed", L"Could not copy the diagnostic log path."),
			GetDiagnosticTraceText(L"fbe.trace.caption", L"Diagnostic trace"), MB_OK | MB_ICONERROR);
	return 0;
}

LRESULT CMainFrame::OnToolsClearDiagnosticLogs(WORD, WORD, HWND, BOOL&)
{
	const CString caption(GetDiagnosticTraceText(L"fbe.trace.caption", L"Diagnostic trace"));
	if (U::MessageBox(m_hWnd, GetDiagnosticTraceText(L"fbe.trace.clear_confirmation", L"Clear old diagnostic logs? The current log will be preserved."), caption, MB_YESNO | MB_ICONQUESTION) != IDYES)
		return 0;
	const StartupTrace::DiagnosticLogCleanupResult cleanup = m_diagnostic_commands.ClearOldLogSessions();
	if (cleanup.sessionsFound == 0 && cleanup.filesFailed == 0)
	{
		StartupTrace::Event(L"diagnostic", L"DG122", L"no old trace sessions found");
		U::MessageBox(m_hWnd, GetDiagnosticTraceText(L"fbe.trace.clear_empty", L"No old diagnostic logs were found."), caption, MB_OK | MB_ICONINFORMATION);
	}
	else if (cleanup.filesFailed == 0 && cleanup.sessionsPartiallyDeleted == 0 && cleanup.sessionsFailed == 0)
	{
		CString details; details.Format(L"sessions-found=%u; sessions-fully-deleted=%u; sessions-partially-deleted=%u; sessions-failed=%u; files-deleted=%u", cleanup.sessionsFound, cleanup.sessionsFullyDeleted, cleanup.sessionsPartiallyDeleted, cleanup.sessionsFailed, cleanup.filesDeleted);
		StartupTrace::Event(L"diagnostic", L"DG120", details);
		CString message; message.Format(GetDiagnosticTraceText(L"fbe.trace.clear_completed_details", L"Deleted %u diagnostic sessions (%u files)."), cleanup.sessionsFullyDeleted, cleanup.filesDeleted);
		U::MessageBox(m_hWnd, message, caption, MB_OK | MB_ICONINFORMATION);
	}
	else
	{
		CString details; details.Format(L"sessions-fully-deleted=%u; sessions-partially-deleted=%u; sessions-failed=%u; files-deleted=%u; files-failed=%u; win32-error=%lu", cleanup.sessionsFullyDeleted, cleanup.sessionsPartiallyDeleted, cleanup.sessionsFailed, cleanup.filesDeleted, cleanup.filesFailed, static_cast<unsigned long>(cleanup.lastError));
		StartupTrace::Error(L"diagnostic", L"DG121", details);
		const bool partiallyDeleted = cleanup.sessionsFullyDeleted != 0 || cleanup.sessionsPartiallyDeleted != 0 || cleanup.filesDeleted != 0;
		CString message;
		if (partiallyDeleted)
			message.Format(GetDiagnosticTraceText(L"fbe.trace.clear_partial", L"Fully deleted sessions: %u\nPartially deleted sessions: %u\nFailed sessions: %u\nDeleted files: %u\nFailed files: %u."), cleanup.sessionsFullyDeleted, cleanup.sessionsPartiallyDeleted, cleanup.sessionsFailed, cleanup.filesDeleted, cleanup.filesFailed);
		else
			message.Format(GetDiagnosticTraceText(L"fbe.trace.clear_delete_failed", L"Could not delete %u diagnostic log files; Win32 error %lu."), cleanup.filesFailed, static_cast<unsigned long>(cleanup.lastError));
		U::MessageBox(m_hWnd, message, caption, MB_OK | MB_ICONERROR);
	}
	return 0;
}
LRESULT CMainFrame::OnToolsCreateDiagnosticPackage(WORD, WORD, HWND, BOOL&)
{
    DiagnosticDialog dialog(m_diagnostic_commands,&m_ui_watchdog); dialog.Show(m_hWnd);
    if(dialog.CatalogReady()) { m_diagnostic_crash_result_superseded=true; g_hasPreviousDiagnosticCrash=dialog.HasUnreviewedCrashes(); }
    m_need_title_update=true; return 0;
}
LRESULT CMainFrame::OnToolsDiagnosticTrace(WORD, WORD, HWND, BOOL&)
{
    DiagnosticDialog dialog(m_diagnostic_commands,&m_ui_watchdog); dialog.Show(m_hWnd);
    if(dialog.CatalogReady()) { m_diagnostic_crash_result_superseded=true; g_hasPreviousDiagnosticCrash=dialog.HasUnreviewedCrashes(); }
    m_need_title_update=true; return 0;
}

LRESULT CMainFrame::OnToolsRefreshScripts(WORD, WORD, HWND, BOOL&)
{
	// Rebuild only script-owned presentation. The current document and general
	// settings remain live while discovery refreshes menus, the tree and UID
	// based toolbar/hotkey bindings.
	InitializeScripts();
	if (!m_document_session.HasDocument()) PresentClosedDocument();
	return 0;
}

LRESULT CMainFrame::OnToolsScript(WORD /* unused: wNotifyCode */, WORD wID, HWND /* unused: hWndCtl */, BOOL& /* unused: bHandled */)
{
    if (m_automation_controller_token || !m_document_session.HasDocument()) return 0;
	wID -= ID_SCRIPT_BASE;

  // ??????? ?? FBE ? ?? FBW ??????????? ?? ???????. ? FBE ??????? ??????????? ????? Active Scripting
  // ? ???????? ? ???? ??????????? ????? ?????????.
  // ? FBW ??????? ??????????? ? ????? HTML ?????????
	for(int i = 0; i < m_scripts.Menu().Count(); ++i)
	{
		if(m_scripts.Menu().Item(i).commandId == -1) continue;

		if(!m_scripts.Menu().Item(i).isFolder && m_scripts.Menu().Item(i).commandId == wID)
		{
			if (IsSourceActive() && !FbeScripts::IsDocumentController(m_scripts.Menu().Item(i).path)) break;
			RunScriptCommand(m_scripts.Menu().Item(i).path);
			m_scripts.SetLastScript(m_scripts.Menu().Item(i));
			break;
		}
	}

  return 0;
}

void CMainFrame::RunScriptCommand(const CString& path, std::shared_ptr<FbeScripts::ScriptResourceLifetime> initialProgress)
{
	if (m_automation_controller_token || !FbeScripts::ExecutionContexts().empty()) return;
	// Copy before entering either host. MSHTML may pump messages and refresh the menu.
	const CString scriptPath(path);
	if (HasModelessController(scriptPath)) return;
	const bool classic = ScriptCards::UsesClassicController(scriptPath);
	if (FbeScripts::IsDocumentController(scriptPath) || classic) {
		HRESULT result = E_FAIL;
		try {
			FbeScripts::ScriptExecutionScope scope(scriptPath, nullptr, true);
			FbeScripts::ExecutionContexts().back().progressResources = std::move(initialProgress);
			FbeScripts::ExecutionContexts().back().classicCompatibility = classic;
			m_automation_controller_token = FbeScripts::CurrentExecutionContext()->token;
			struct Controller { long& token; ~Controller() { token = 0; } } controller{m_automation_controller_token};
			result = RunDocumentController(scriptPath);
		} catch (const _com_error& error) { result = error.Error(); }
		catch (const std::bad_alloc&) { result = E_OUTOFMEMORY; }
		catch (const CAtlException& error) { result = error.m_hr; }
		if (FAILED(result)) StartupTrace::HResult(L"script-api", L"SA185", result, L"Document controller failed");
	} else if (m_document_session.HasDocument()) m_doc->RunScript(scriptPath);
	if (m_script_exit_mode != FbeScripts::SaveMode::None) PostMessage(WM_CLOSE);
}

LRESULT CMainFrame::OnEditInsSymbol(WORD /* unused: wNotifyCode */, WORD wID, HWND /* unused: hWndCtl */, BOOL& /* unused: bHandled */)
{
	static int symHkGroup = -1;
	if(symHkGroup == -1)
	{
		for(unsigned int i = 0; i < _Settings.m_hotkey_groups.size(); ++i)
		{
			if(_Settings.m_hotkey_groups[i].m_reg_name == L"Symbols")
			{
				symHkGroup = i;
				break;
			}
		}
	}
	std::vector<CHotkey>& symHotkeys = _Settings.m_hotkey_groups[symHkGroup].m_hotkeys;

	wchar_t c = NULL;
	for(unsigned int i = 0; i < symHotkeys.size(); ++i)
	{
		if(symHotkeys[i].m_accel.cmd == wID)
		{
			c = symHotkeys[i].m_char_val;
			break;
		}
	}

	if(c)
	{
		::SendMessage(::GetFocus(), WM_CHAR, c, NULL);

		/*IServiceProviderPtr ServiceProvider;
		ServiceProvider = m_doc->m_body.Browser();
		if(ServiceProvider)
		{
			IOleWindowPtr Window = NULL;
			if(SUCCEEDED(ServiceProvider->QueryService(SID_SShellBrowser, IID_IOleWindow, (void**)&Window)))
			{
				HWND hwndBrowser = NULL;
				if (SUCCEEDED(Window->GetWindow(&hwndBrowser)))
				{
					while(::GetWindow(hwndBrowser, GW_CHILD))
						hwndBrowser = ::GetWindow(hwndBrowser, GW_CHILD);
					::SendMessage(hwndBrowser, WM_CHAR, c, 0);
				}
			}
		}*/
	}

	return 0;
}

LRESULT CMainFrame::OnHelpScriptingApi(WORD, WORD, HWND, BOOL&)
{
	OpenScriptingApiHelp(m_hWnd);
	return 0;
}

LRESULT CMainFrame::OnAppAbout(WORD, WORD, HWND, BOOL&)
{
  CAboutDlg dlg;
  dlg.DoModal();
  return 0;
}

// Navigation
LRESULT CMainFrame::OnSelectCtl(WORD /* unused: wNotifyCode */, WORD wID, HWND /* unused: hWndCtl */, BOOL& bHandled)
{
	switch(wID)
	{
		case ID_SELECT_TREE:
			if(!m_document_tree.IsWindowVisible())
				OnViewTree(0, 0, 0, bHandled);
			m_document_tree.m_tree.m_tree.SetFocus();
			break;
		case ID_SELECT_ID:
			if(!IsBandVisible(ATL_IDW_BAND_FIRST + 3))
				OnViewToolBar(0, ATL_IDW_BAND_FIRST + 3, NULL, bHandled);
			m_contextAttributeBars.FocusLinkField(LinkAttributeField::Id);
			break;
			case ID_SELECT_HREF:
			{
				if(!IsBandVisible(ATL_IDW_BAND_FIRST + 3))
					OnViewToolBar(0,ATL_IDW_BAND_FIRST + 3, NULL, bHandled);
				m_contextAttributeBars.FocusLinkField(LinkAttributeField::Href, true);
				break;
			}
		case ID_SELECT_IMAGE:
			if(!IsBandVisible(ATL_IDW_BAND_FIRST + 3))
				OnViewToolBar(0, ATL_IDW_BAND_FIRST + 3, NULL, bHandled);
			m_contextAttributeBars.FocusLinkField(LinkAttributeField::ImageTitle);
			break;
		case ID_SELECT_TEXT:
			m_view.SetFocus();
			break;
		case ID_SELECT_SECTION:
			if (!IsBandVisible(ATL_IDW_BAND_FIRST + 3))
				OnViewToolBar(0, ATL_IDW_BAND_FIRST + 3, NULL, bHandled);
			m_contextAttributeBars.FocusLinkField(LinkAttributeField::Section);
			break;
		case ID_SELECT_IDT:
			if(!IsBandVisible(ATL_IDW_BAND_FIRST + 4))
				OnViewToolBar(0, ATL_IDW_BAND_FIRST + 4, NULL, bHandled);
			m_contextAttributeBars.FocusTableField(TableAttributeField::TableId);
			break;
		case ID_SELECT_STYLET:
			if(!IsBandVisible(ATL_IDW_BAND_FIRST + 4))
				OnViewToolBar(0, ATL_IDW_BAND_FIRST + 4, NULL, bHandled);
			m_contextAttributeBars.FocusTableField(TableAttributeField::TableStyle);
			break;
		case ID_SELECT_STYLE:
			if(!IsBandVisible(ATL_IDW_BAND_FIRST + 4))
				OnViewToolBar(0, ATL_IDW_BAND_FIRST + 4, NULL, bHandled);
			m_contextAttributeBars.FocusTableField(TableAttributeField::CellStyle);
			break;
		case ID_SELECT_COLSPAN:
			if(!IsBandVisible(ATL_IDW_BAND_FIRST + 4))
				OnViewToolBar(0, ATL_IDW_BAND_FIRST + 4, NULL, bHandled);
			m_contextAttributeBars.FocusTableField(TableAttributeField::Colspan);
			break;
		case ID_SELECT_ROWSPAN:
			if(!IsBandVisible(ATL_IDW_BAND_FIRST + 4))
				OnViewToolBar(0, ATL_IDW_BAND_FIRST + 4, NULL, bHandled);
			m_contextAttributeBars.FocusTableField(TableAttributeField::Rowspan);
			break;
		case ID_SELECT_ALIGNTR:
			if(!IsBandVisible(ATL_IDW_BAND_FIRST + 4))
			OnViewToolBar(0, ATL_IDW_BAND_FIRST + 4, NULL, bHandled);
			m_contextAttributeBars.FocusTableField(TableAttributeField::RowAlign);
			break;
		case ID_SELECT_ALIGN:
			if(!IsBandVisible(ATL_IDW_BAND_FIRST + 4))
				OnViewToolBar(0, ATL_IDW_BAND_FIRST + 4, NULL, bHandled);
			m_contextAttributeBars.FocusTableField(TableAttributeField::Align);
			break;
		case ID_SELECT_VALIGN:
			if(!IsBandVisible(ATL_IDW_BAND_FIRST + 4))
				OnViewToolBar(0, ATL_IDW_BAND_FIRST + 4, NULL, bHandled);
			m_contextAttributeBars.FocusTableField(TableAttributeField::VAlign);
			break;
	}

	return 0;
}

LRESULT CMainFrame::OnNextItem(WORD /* unused: wNotifyCode */, WORD /* unused: wID */, HWND /* unused: hWndCtl */, BOOL& /* unused: bHandled */)
{
  ShowView(NextEditorView());
  return 1;
}

// editor notifications
LRESULT CMainFrame::OnCbEdChange(WORD /* unused: code */, WORD wID, HWND /* unused: hWndCtl */, BOOL& /* unused: bHandled */)
{
  if (m_ignore_cb_changes)
    return 0;

  const bool tableAttributeChange = wID == IDC_COLSPAN || wID == IDC_ROWSPAN || wID == IDC_ALIGNTR || wID == IDC_ALIGN || wID == IDC_VALIGN;
  const bool attributeUndoStarted = (tableAttributeChange || wID == IDC_HREF) && m_doc;
  if (attributeUndoStarted) {
    if (wID == IDC_HREF) m_doc->m_body.BeginUndoUnit(L"change link attribute");
    else m_doc->m_body.BeginUndoUnit(L"change table attribute");
  }

  try {
	RebuildSelectionContext();
	const LinkAttributeState linkState = m_contextAttributeBars.GetLinkState();
	const TableAttributeState tableState = m_contextAttributeBars.GetTableState();
    if (wID==IDC_HREF) {
      MSHTML::IHTMLElementPtr an(m_selection_context.anchor);
      _variant_t    href;
      if (an)
		href=an->getAttribute(L"href",2);
      if ((bool)an && V_VT(&href)==VT_BSTR) {
		CString	    newhref(linkState.href);

		// changed by SeNS: href's fix - by default internal hrefs begins from '#'
		// otherwise set http protocol (if no other protocols specified)
		if (!newhref.IsEmpty() && (newhref[0] != L'#'))
		{
			if (newhref.Find (L"://") < 0)
				newhref = L"http://" + newhref;
		}

		if ( (U::scmp(an->tagName,L"DIV")==0) || (U::scmp(an->tagName,L"SPAN")==0)) // must be an image
		{
			U::ChangeAttribute(an, L"href", newhref);
			MSHTML::IHTMLElementPtr img = MSHTML::IHTMLDOMNodePtr(an)->firstChild;
			m_doc->m_body.ImgSetURL(img, newhref);
			IHTMLControlRangePtr r(((MSHTML::IHTMLElement2Ptr)(m_doc->m_body.Document()->body))->createControlRange());
			r->add((IHTMLControlElementPtr)img->parentElement);
			r->select();
		}
		else
		{
			U::ChangeAttribute(an, L"href", newhref);
			MSHTML::IHTMLTxtRangePtr r = m_doc->m_body.Document()->selection->createRange();
			r->moveToElementText(an);
			r->select();
		}
      } else {
		m_contextAttributeBars.ClearLinkState();
		m_contextAttributeBars.SetLinkAvailability(LinkAttributeAvailability{ false, false, false, false });
      }
    }
    if (wID==IDC_ID) {
      MSHTML::IHTMLElementPtr		sc(m_selection_context.structuralContainer);
      if (sc)
		sc->id=(const wchar_t *)linkState.id;
      else
		m_contextAttributeBars.SetLinkAvailability(LinkAttributeAvailability{ false, false, false, false });
    }
	if (wID==IDC_SECTION) {
		MSHTML::IHTMLElementPtr		scs(m_selection_context.section);
		if (scs)
			scs->id=(const wchar_t *)linkState.section;
		else
			m_contextAttributeBars.SetLinkAvailability(LinkAttributeAvailability{ false, false, false, false });
	}

	if (wID==IDC_IMAGE_TITLE) {
		MSHTML::IHTMLElementPtr		scs(m_selection_context.image);
		if (scs)
		{
			U::ChangeAttribute(scs, L"title", (const wchar_t *)linkState.imageTitle);

			IHTMLControlRangePtr r(((MSHTML::IHTMLElement2Ptr)(m_doc->m_body.Document()->body))->createControlRange());
			r->add((IHTMLControlElementPtr)scs);
			r->select();
		}
		else
			m_contextAttributeBars.SetLinkAvailability(LinkAttributeAvailability{ false, false, false, false });
	}

	if (wID==IDC_IDT) {
		MSHTML::IHTMLElementPtr		sc(m_selection_context.table);
		if (sc)
			sc->id=(const wchar_t *)tableState.tableId;
		else
			m_contextAttributeBars.SetTableAvailability(TableAttributeAvailability{ false, false, false, false, false, false, false, false, false });
	}
	if (wID==IDC_ID) {
		MSHTML::IHTMLElementPtr		sc(m_selection_context.tableCell);
		if (sc)
			sc->id=(const wchar_t *)tableState.id;
		else
			m_contextAttributeBars.SetTableAvailability(TableAttributeAvailability{ false, false, false, false, false, false, false, false, false });
	}
	if (wID==IDC_STYLET) {
		_bstr_t style("");
		MSHTML::IHTMLElementPtr		sc(m_doc->m_body.SelectionsStyleTB(style));
		if (sc){
			CString	    newsSyleT(tableState.tableStyle);
			sc->setAttribute(L"fbstyle",_variant_t((const wchar_t *)newsSyleT),0);
		}
		else
			m_contextAttributeBars.SetTableAvailability(TableAttributeAvailability{ false, false, false, false, false, false, false, false, false });
	}
	if (wID==IDC_STYLE) {
		_bstr_t style("");
		MSHTML::IHTMLElementPtr		sc(m_doc->m_body.SelectionsStyleB(style));
		if (sc){
			CString	    newsSyle(tableState.style);
			sc->setAttribute(L"fbstyle",_variant_t((const wchar_t *)newsSyle),0);
		}
		else
			m_contextAttributeBars.SetTableAvailability(TableAttributeAvailability{ false, false, false, false, false, false, false, false, false });
	}
	if (wID==IDC_COLSPAN) {
		_bstr_t colspan("");
		MSHTML::IHTMLElementPtr		sc(m_doc->m_body.SelectionsColspanB(colspan));
		if (sc){
			CString	    newsColspan(tableState.colspan);
			FbeTable::SetSpan(sc, L"fbcolspan", L"colspan", _wtol(newsColspan));
		}
		else
			m_contextAttributeBars.SetTableAvailability(TableAttributeAvailability{ false, false, false, false, false, false, false, false, false });
	}
	if (wID==IDC_ROWSPAN) {
		_bstr_t rowspan("");
		MSHTML::IHTMLElementPtr		sc(m_doc->m_body.SelectionsRowspanB(rowspan));
		if (sc){
			CString	    newsRowspan(tableState.rowspan);
			FbeTable::SetSpan(sc, L"fbrowspan", L"rowspan", _wtol(newsRowspan));
		}
		else
			m_contextAttributeBars.SetTableAvailability(TableAttributeAvailability{ false, false, false, false, false, false, false, false, false });
	}
	if (wID==IDC_ALIGNTR) {
		_bstr_t alignTR("");
		MSHTML::IHTMLElementPtr		sc(m_doc->m_body.SelectionsAlignTRB(alignTR));
		if (sc){
			CString	    newsAlignTR(tableState.rowAlign);
			if (newsAlignTR.IsEmpty()) { sc->removeAttribute(L"fbalign", 0); sc->removeAttribute(L"align", 0); } else { const _variant_t value((const wchar_t *)newsAlignTR); sc->setAttribute(L"fbalign", value, 0); sc->setAttribute(L"align", value, 0); }
		}
		else
			m_contextAttributeBars.SetTableAvailability(TableAttributeAvailability{ false, false, false, false, false, false, false, false, false });
	}
	if (wID==IDC_ALIGN) {
		_bstr_t align("");
		MSHTML::IHTMLElementPtr		sc(m_doc->m_body.SelectionsAlignB(align));
		if (sc){
			CString	    newsAlign(tableState.align);
			if (newsAlign.IsEmpty()) { sc->removeAttribute(L"fbalign", 0); sc->removeAttribute(L"align", 0); } else { const _variant_t value((const wchar_t *)newsAlign); sc->setAttribute(L"fbalign", value, 0); sc->setAttribute(L"align", value, 0); }
		}
		else
			m_contextAttributeBars.SetTableAvailability(TableAttributeAvailability{ false, false, false, false, false, false, false, false, false });
	}
	if (wID==IDC_VALIGN) {
		_bstr_t valign("");
		MSHTML::IHTMLElementPtr		sc(m_doc->m_body.SelectionsVAlignB(valign));
		if (sc){
			CString	    newsVAlign(tableState.valign);
			if (newsVAlign.IsEmpty()) { sc->removeAttribute(L"fbvalign", 0); sc->removeAttribute(L"valign", 0); } else { const _variant_t value((const wchar_t *)newsVAlign); sc->setAttribute(L"fbvalign", value, 0); sc->setAttribute(L"valign", value, 0); }
		}
		else
			m_contextAttributeBars.SetTableAvailability(TableAttributeAvailability{ false, false, false, false, false, false, false, false, false });
	}
  }
  catch (_com_error&) { }
  if (attributeUndoStarted)
    m_doc->m_body.EndUndoUnit();
	// Attribute edits mutate DOM.  Do not let a following command reuse any
	// element captured before the mutation.
	InvalidateSelectionContext();
	InvalidateUi(UiDirtySelection | UiDirtyDocument | UiDirtyToolbar | UiDirtyStatus);

  return 0;
}

// tree view notifications
LRESULT CMainFrame::OnTreeReturn(WORD, WORD, HWND, BOOL&)
{
  GoToSelectedTreeItem();
  return 0;
}

LRESULT CMainFrame::OnTreeUpdate(WORD, WORD, HWND, BOOL&)
{
    FBE_TRACE_ZONE("Tree.Refresh");
  GetDocumentStructure();
  return 0;
}

LRESULT CMainFrame::OnTreeRestore(WORD, WORD, HWND, BOOL& /* unused: b */)
{
  m_document_tree.GetDocumentStructure(m_doc->m_body.Document());
  return 0;
}

LRESULT CMainFrame::OnTreeMoveElement(WORD, WORD, HWND, BOOL&)
{
	m_doc->m_body.BeginUndoUnit(L"structure editing");
	CTreeItem from = m_document_tree.m_tree.m_tree.GetMoveElementFrom();
	CTreeItem to = m_document_tree.m_tree.m_tree.GetMoveElementTo();

	MSHTML::IHTMLElementPtr elemFrom = (MSHTML::IHTMLElement *)from.GetData();
	MSHTML::IHTMLElementPtr elemTo;

	MSHTML::IHTMLDOMNodePtr nodeFrom =(MSHTML::IHTMLDOMNodePtr)elemFrom;
	MSHTML::IHTMLDOMNodePtr nodeTo;
	MSHTML::IHTMLDOMNodePtr nodeInsertBefore;

	switch(m_document_tree.m_tree.m_tree.m_insert_type)
	{
	case CTreeView::child:
		{
			elemTo = (MSHTML::IHTMLElement *)to.GetData();
			nodeTo =(MSHTML::IHTMLDOMNodePtr)elemTo;
			nodeInsertBefore = nodeTo->firstChild;
			break;
		}

	case CTreeView::sibling:
		{
			elemTo = (MSHTML::IHTMLElement *)to.GetData();
			nodeTo =(MSHTML::IHTMLDOMNodePtr)elemTo;
			nodeInsertBefore = nodeTo->nextSibling;
			nodeTo = nodeTo->parentNode;
			break;
		}

	case CTreeView::none:
		{
			m_doc->m_body.EndUndoUnit();
			return 0;
		}
	}

	if(!IsNodeSection(nodeFrom) || !IsNodeSection(nodeTo))
	{
		m_doc->m_body.EndUndoUnit();
		return 0;
	}

	if(!IsEmptySection(nodeTo))
	{
		MSHTML::IHTMLDOMNodePtr new_section = CreateNestedSection(nodeTo);
		if(!bool(new_section))
		{
			m_doc->m_body.EndUndoUnit();
			return 0;
		}

		nodeInsertBefore = new_section->nextSibling;
	}
	m_doc->MoveNode(nodeFrom, nodeTo, nodeInsertBefore);
	m_document_tree.UpdateDocumentStructure(m_doc->m_body.Document(), nodeTo);
	m_doc->m_body.EndUndoUnit();
	return 0;
}

LRESULT CMainFrame::OnTreeMoveElementOne(WORD, WORD, HWND, BOOL&)
{
	m_doc->m_body.BeginUndoUnit(L"structure editing");
	CTreeItem item = m_document_tree.m_tree.m_tree.GetFirstSelectedItem();
	MSHTML::IHTMLElementPtr elem = 0;
	MSHTML::IHTMLDOMNodePtr ret_node = 0;

	do
	{
		if(item.IsNull())
			break;


		if(!item.GetData() || !(bool)(elem = (IHTMLElement*) item.GetData()))
			continue;

		MSHTML::IHTMLDOMNodePtr node = (MSHTML::IHTMLDOMNodePtr)elem;
		if(!(bool)node)
			continue;

		ret_node = MoveRightElementWithoutChildren(node);
	}while(item = m_document_tree.m_tree.m_tree.GetNextSelectedItem(item));

	GetDocumentStructure();
	if((bool)ret_node)
	{
		MSHTML::IHTMLElementPtr movedElement(ret_node);
		m_document_tree.m_tree.m_tree.SelectElement(movedElement);
		GoTo(movedElement);
	}

	m_doc->m_body.EndUndoUnit();
	return 0;
}

LRESULT CMainFrame::OnTreeMoveLeftElement(WORD, WORD, HWND, BOOL&)
{
	m_doc->m_body.BeginUndoUnit(L"structure editing");
	CTreeItem item = m_document_tree.m_tree.m_tree.GetLastSelectedItem();
	MSHTML::IHTMLElementPtr elem = 0;
	MSHTML::IHTMLDOMNodePtr ret_node;

	do
	{
		if(item.IsNull())
			break;

		if(!item.GetData() || !(bool)(elem = (IHTMLElement*) item.GetData()))
			continue;

		MSHTML::IHTMLDOMNodePtr node = (MSHTML::IHTMLDOMNodePtr)elem;
		if(!(bool)node)
			continue;

		ret_node = MoveLeftElement(node);
	}while(item = m_document_tree.m_tree.m_tree.GetPrevSelectedItem(item));

	GetDocumentStructure();
	if((bool)ret_node)
	{
		MSHTML::IHTMLElementPtr movedElement(ret_node);
		m_document_tree.m_tree.m_tree.SelectElement(movedElement);
		GoTo(movedElement);
	}

	m_doc->m_body.EndUndoUnit();
	return 0;
}

LRESULT CMainFrame::OnTreeMoveElementSmart(WORD, WORD, HWND, BOOL&)
{
	// ???? ??????? ?????? ???? ???????, ?? ??????? ??? ??????
	// ???? ?????????, ?? ????????? ?????? ??? ??? ???
	// ???? ??????, ?? ?????? ????? ????
	// ----------
	// ----------
	//   ----------    ?????? ?????????? ???????
	//   ----------
	// ----------
	//   ----------    ?????? ?????????? ???????
	//   ----------

	// ??? ????????? ?????? ?? ?? ??? ? ??? ??????

	m_doc->m_body.BeginUndoUnit(L"structure editing");
	CTreeItem item = m_document_tree.m_tree.m_tree.GetFirstSelectedItem();

	MSHTML::IHTMLDOMNodePtr node = RecoursiveMoveRightElement(item);
	GetDocumentStructure();
	if((bool)node)
	{
		MSHTML::IHTMLElementPtr elem(node);
		m_document_tree.m_tree.m_tree.SelectElement(elem);
		GoTo(elem);
	}

	m_doc->m_body.EndUndoUnit();

	return 0;
}

MSHTML::IHTMLDOMNodePtr CMainFrame::RecoursiveMoveRightElement(CTreeItem item)
{
	MSHTML::IHTMLDOMNodePtr ret;
	if(item.IsNull() || !item.GetData())
		return false;

	CTreeItem next_selected_sibling = m_document_tree.m_tree.m_tree.GetNextSelectedSibling(item);
	bool smart_selection = (!next_selected_sibling.IsNull()) && (item.GetNextSibling() != next_selected_sibling);

	if(smart_selection)
	{
		CTreeItem next_sibling = item.GetNextSibling();
		CTreeItem cur_selected = next_selected_sibling;
		while(!item.IsNull())
		{
			if(!item.GetData())
				return 0;
			MSHTML::IHTMLElementPtr elem = (MSHTML::IHTMLElement*)item.GetData();
			if(!(bool)elem)
				return 0;

			MSHTML::IHTMLDOMNodePtr node =  MSHTML::IHTMLDOMNodePtr(elem);

			if(!(bool)node)
				return 0;

			MoveRightElement(node);
			if(next_sibling.IsNull())
				break;

			item = next_sibling;
			next_sibling = next_sibling.GetNextSibling();

			if(!next_selected_sibling.IsNull() && next_sibling == next_selected_sibling)
			{
				item = next_selected_sibling;
				next_sibling = next_selected_sibling.GetNextSibling();
				cur_selected = next_selected_sibling;
				next_selected_sibling = m_document_tree.m_tree.m_tree.GetNextSelectedSibling(next_selected_sibling);
				continue;
			}
		}
		RecoursiveMoveRightElement(m_document_tree.m_tree.m_tree.GetNextSelectedItem(cur_selected));
	}
	else
	{
		while(!item.IsNull())
		{
			MSHTML::IHTMLElementPtr elem = (MSHTML::IHTMLElement*)item.GetData();
			if(!(bool)elem)
				return 0;

			MSHTML::IHTMLDOMNodePtr node =  MSHTML::IHTMLDOMNodePtr(elem);
			if(!(bool)node)
				return 0;

			ret = MoveRightElement(node);

			item = m_document_tree.m_tree.m_tree.GetNextSelectedItem(item);
		}
	}
	return ret;
}


LRESULT CMainFrame::OnTreeViewElement(WORD, WORD, HWND, BOOL&)
{
	GoToSelectedTreeItem();
	return 0;
}

LRESULT CMainFrame::OnTreeViewElementSource(WORD, WORD, HWND, BOOL&)
{
	CTreeItem item = m_document_tree.GetSelectedItem();
	if(!item.IsNull() && item.GetData())
	{
		MSHTML::IHTMLBodyElementPtr body = (MSHTML::IHTMLBodyElementPtr)m_doc->m_body.Document()->body;
		MSHTML::IHTMLTxtRangePtr rng = body->createTextRange();
		MSHTML::IHTMLElement* elem = (MSHTML::IHTMLElement*)item.GetData();
		rng->moveToElementText(elem);
		rng->select();
		ShowView(SOURCE);
	}

	return 0;
}

LRESULT CMainFrame::OnTreeDeleteElement(WORD, WORD, HWND, BOOL&)
{
	wchar_t cpt[MAX_LOAD_STRING + 1];
	FbeLoadString(_Module.GetResourceInstance(), IDS_DOCUMENT_TREE_CAPTION, cpt, MAX_LOAD_STRING);
	const CString message = FbeLoadRuntimeStringByKey(L"fbe.document_tree.delete.confirm", L"Delete selected node?");

	if (MessageBox(message, cpt, MB_YESNO | MB_ICONINFORMATION) == IDYES)
	{
		if (!m_doc || !m_document_session.HasDocument()) return 0;
		CTreeItem item = m_document_tree.m_tree.m_tree.GetLastSelectedItem();
		if (item.IsNull()) return 0;
		try {
			FbeDom::MarkupUndoUnitScope undo(m_doc->m_body.MarkupServices(), L"structure editing");
			CheckError(FbeUndo::Inject(L"tree-delete-after-begin"));
			while (!item.IsNull()) {
				const MSHTML::IHTMLElementPtr elem(reinterpret_cast<MSHTML::IHTMLElement*>(item.GetData()));
				if (!elem) break;
				const MSHTML::IHTMLDOMNodePtr node(elem);
				if (!node) CheckError(E_NOINTERFACE);
				node->removeNode(VARIANT_TRUE);
				CheckError(FbeUndo::Inject(L"tree-delete-after-remove"));
				item = m_document_tree.m_tree.m_tree.GetPrevSelectedItem(item);
			}
			undo.Close();
		} catch (_com_error& error) { U::ReportError(error); }
	}
	return 0;
}


LRESULT CMainFrame::OnTreeMerge(WORD, WORD, HWND, BOOL&)
{
	CTreeItem item = m_document_tree.GetSelectedItem();
	if(item.IsNull())
		return 0;

	MSHTML::IHTMLElement* elem = (MSHTML::IHTMLElement*)item.GetData();
	if(!elem)
		return 0;

	_variant_t arguments[2] = { false, elem };
	bool merged = m_doc->m_body.bCall(L"MergeContainers", 2, arguments);
	// Move cursor to selected element
	if(merged)
		GoTo(elem);

	return 0;
}

LRESULT CMainFrame::OnTreeClick(WORD, WORD, HWND /* unused: hWndCtl */, BOOL&)
{
  GoToSelectedTreeItem();
  return 0;
}

// binary objects
LRESULT CMainFrame::OnEditAddBinary(WORD, WORD, HWND, BOOL&) {
  if (!m_doc || IsSourceActive())
    return 0;

  // Modification by Pilgrim
	const std::vector<ImageImportFileType> imageTypes = ImageImportFileTypes();
	std::vector<COMDLG_FILTERSPEC> filters;
	filters.reserve(imageTypes.size());
	for (const ImageImportFileType& type : imageTypes)
		filters.push_back({ type.displayName.GetString(), type.wildcard.GetString() });
  wchar_t dlgTitle[MAX_LOAD_STRING + 1];
  FbeLoadString(_Module.GetResourceInstance(), IDS_ADD_BINARIES_FILEDLG, dlgTitle, MAX_LOAD_STRING);
	ModernFileDialog::Request request;
	request.allowMultiSelect = true;
	request.fileMustExist = true;
	request.pathMustExist = true;
	request.title = dlgTitle;
	request.filters = filters.data();
	request.filterCount = static_cast<UINT>(filters.size());
	request.filterIndex = 1;
	const ModernFileDialog::Result dialogResult = ModernFileDialog::Show(m_hWnd, request);
	if (dialogResult.outcome == ModernFileDialog::Outcome::Failed)
		StartupTrace::HResult(L"file-dialog", L"FD103", dialogResult.error, L"Add binary dialog");
	if (dialogResult.outcome == ModernFileDialog::Outcome::Accepted) {
	int added = 0, converted = 0;
	CString failures;
	for (const std::wstring& path : dialogResult.paths) {
		CString fileName(path.c_str());
		CString error;
		bool wasConverted = false;
		HRESULT importResult = m_doc->ImportBinary(fileName, error, &wasConverted);
		if (importResult == E_ABORT) {
			const CString question = FbeLoadRuntimeStringByKey(L"fbe.image_import.flatten_question", L"This image has transparency. Convert it to JPEG on a white background?");
			if (U::MessageBox(m_hWnd, question, FbeLoadRuntimeStringByKey(L"fbe.image_import.batch_title", L"Image import"), MB_YESNO | MB_ICONWARNING) == IDYES)
				importResult = m_doc->ImportBinary(fileName, error, &wasConverted, true);
			else
				continue;
		}
		if (SUCCEEDED(importResult)) {
			++added;
			if (wasConverted) ++converted;
		} else {
			CString leaf = fileName.Mid(fileName.ReverseFind(L'\\') + 1);
			if (error.IsEmpty()) error = FbeLoadRuntimeStringByKey(L"fbe.image_import.add_failed", L"Could not add file.");
			failures += leaf + L" — " + error + L"\r\n";
		}
	}
	if (!failures.IsEmpty()) {
		CString summary = FbeLoadRuntimeStringByKey(L"fbe.image_import.batch_summary", L"Added: %d\r\nConverted: %d\r\nFailed:\r\n%s");
		CString message; message.Format(summary, added, converted, (LPCWSTR)failures);
		U::MessageBox(m_hWnd, message, FbeLoadRuntimeStringByKey(L"fbe.image_import.batch_title", L"Image import"), MB_OK | MB_ICONWARNING);
	}
  }

  return 0;
}

// incremental search
LRESULT CMainFrame::OnEditIncSearch(WORD, WORD, HWND, BOOL&) {
  if (IsSourceActive())
    return 0;

  if (m_incsearch==0) {
    ShowView();
    m_doc->m_body.StartIncSearch();
    m_is_str.Empty();
    m_is_prev=m_doc->m_body.LastSearchPattern();
    m_incsearch=1;
    m_is_fail=false;
    SetIsText();
  } else if (m_incsearch==1 && m_is_str.IsEmpty() && !m_is_prev.IsEmpty()) {
    m_incsearch=2;
    m_is_str.Empty();
    for (int i=0;i<m_is_prev.GetLength();++i)
      PostMessage(WM_CHAR,m_is_prev[i],0x20000000);
  } else if (!m_is_fail)
    m_doc->m_body.DoIncSearch(m_is_str,true);
  return 0;
}

LRESULT CMainFrame::OnChar(UINT, WPARAM wParam, LPARAM lParam, BOOL&)
{
  if (!m_incsearch)
    return 0;
  // only a few keys are supported
  if (wParam==8) { // backspace
    if (!m_is_str.IsEmpty())
      m_is_str.Delete(m_is_str.GetLength()-1);
    if (!m_doc->m_body.DoIncSearch(m_is_str,false)) {
      m_is_fail=true;
      ::MessageBeep(MB_ICONEXCLAMATION);
    } else
      m_is_fail=false;
  } else if (wParam==13) { // enter
    StopIncSearch(false);
    return 0;
  } else if (wParam>=32 && wParam!=127) { // printable char
    if (m_is_fail) {
      ::MessageBeep(MB_ICONEXCLAMATION);
      if (!(lParam&0x20000000))
	return 0;
    }
    m_is_str+=(TCHAR)wParam;
    if (!m_doc->m_body.DoIncSearch(m_is_str,false)) {
      if (!m_is_fail)
	::MessageBeep(MB_ICONEXCLAMATION);
      m_is_fail=true;
    } else
      m_is_fail=false;
  }
  SetIsText();
  return 0;
}

// Text refines the exact Source boundaries, while the DOM path supplies both
// the body scope and the expected structural position.  Without that position
// the helper refuses an ambiguous transfer instead of selecting another copy.
// DomPath may fail for a valid Source position (for example inside inline
// markup).  The body ordinal is still available from the source XML and is
// sufficient to constrain the fallback search to the matching visual body.
// Resolve the complete serialized range of one top-level FB2 body.  This is
// deliberately independent of DomPath: a native MSHTML text selection can be
// perfectly valid even when DomPath cannot represent one of its inline nodes.
// Находит диапазон в HTML по началу и концу видимого текста. Это покрывает
// Source-выделения, пересекающие абзацы: один вызов findText для всего такого
// диапазона не работает в MSHTML из-за разных представлений перевода строки.
// Границы выделения Source могут попасть в имя тега или его атрибут. В Body
// таких символов нет, поэтому отсекаем разметку и оставляем только видимый
// текст между тегами.
// Журнал не содержит текст книги или выделения: только длину диапазона.

static CString SelectionTraceSummary(const CString& text)
{
	CString result;
	result.Format(L"selection-chars=%d", text.GetLength());
	return result;
}
static void WriteSelectionTrace(const wchar_t* code, const CString& message)
{
	StartupTrace::Event(L"selection", code, message);
}

EditorSourceOperationResult CMainFrame::CommitSourceDocument()
{
	if (m_document_close_active && AutomationSaveFault(L"before-sync"))
		return EditorSourceOperationResult::Failed;
	// A malformed document opened into Source has no DOM to update yet.  Keep
	// this validation before any view-state commit.
	if (m_bad_xml)
	{
		int col, line;
		if (!m_doc->SetXMLAndValidate(m_source, true, line, col))
		{
			U::MessageBox(MB_OK|MB_ICONERROR, IDR_MAINFRAME, IDS_BAD_XML_MSG);
			SourceGoTo(line, col);
			return EditorSourceOperationResult::InvalidSource;
		}
		m_doc->m_filename = m_bad_filename;
		if (m_bad_filename.CompareNoCase(L"Untitled.fb2") == 0)
		{
			m_document_session.NewDocument();
			m_doc->m_namevalid = false;
		}
		else
		{
			m_document_session.OpenNormal(m_doc->m_filename, m_doc->GetDocumentFileType());
			m_doc->m_namevalid = true;
		}
		m_bad_xml = false;
		AttachDocument(m_doc);
	}
	CString sourceEncoding = m_doc->EffectiveSaveEncoding();
	if (sourceEncoding.IsEmpty()) sourceEncoding = L"utf-8";
	m_source_view_session.SetInterfaceLanguage(_Settings.GetInterfaceLanguageName());
	m_source_view_session.SetSourceEncoding(sourceEncoding);
	m_source_view_session.SetMemoryProfilingEnabled(!AU::_ARGS.source_memory_benchmark_path.IsEmpty());
	const EditorSourceOperationResult sessionResult = m_xml_script_backend.CommitSourceProjection(m_source_view_session);
	if (sessionResult != EditorSourceOperationResult::Success)
	{
		const SourceDocumentApplyResult& applyResult = m_source_view_session.LastApplyResult();
		if (sessionResult == EditorSourceOperationResult::InvalidSource && !applyResult.errorMessage.IsEmpty())
		{
			::SendMessage(m_doc->m_frame, AU::WM_SETSTATUSTEXT, 0,
				(LPARAM)(const TCHAR*)applyResult.errorMessage);
			SourceGoTo(applyResult.errorLine, applyResult.errorColumn);
		}
		return sessionResult;
	}
	if (_Settings.ViewDocumentTree() && !m_document_tree.m_tree.m_tree.IsScriptMode()) {
		const long markupVersion = m_doc->m_body.GetVersionNumber();
		const bool treeCurrent = !m_source_view_session.DocumentChanged() && !m_doc_changed &&
			markupVersion >= 0 && markupVersion == m_document_tree_markup_version &&
			m_document_tree_markup_generation == m_document_session.OpenGeneration();
		if (!treeCurrent) {
			if (StartupTrace::Enabled()) {
				CString details;
				details.Format(L"number=%ld; count=%ld; result=%d", markupVersion,
					m_document_tree_markup_version, m_doc_changed ? 1 : 0);
				StartupTrace::Event(L"tree-profile", L"TR110", details);
			}
			RebuildDocumentTree();
			if (StartupTrace::Enabled()) {
				CString details;
				details.Format(L"number=%ld; count=%ld; result=%d", m_doc->m_body.GetVersionNumber(),
					m_document_tree_markup_version, m_doc_changed ? 1 : 0);
				StartupTrace::Event(L"tree-profile", L"TR111", details);
			}
		} else {
			StartupTrace::Event(L"tree-profile", L"TR112", L"current document tree retained");
		}
	}
	return EditorSourceOperationResult::Success;

}

bool CMainFrame::SourceToHTML()
{
	return CommitSourceDocument() == EditorSourceOperationResult::Success;
}

EditorSourceOperationResult CMainFrame::PrepareSourceDocument(EditorView previous)
{
	StartupTrace::Event(L"source-phase", L"SV090", L"visual nesting guard started");
	FB::SourceCanonicalProof sourceProof;
	const bool needsProjection = m_source_view_session.NeedsSourceProjection();
	if (!m_doc->CheckVisualNestingForConversion(false, needsProjection ? &sourceProof : nullptr))
		return EditorSourceOperationResult::Failed;
	StartupTrace::Event(L"source-phase", L"SV091", L"visual nesting guard completed");
	CString sourceEncoding = m_doc->EffectiveSaveEncoding();
	if (sourceEncoding.IsEmpty()) sourceEncoding = L"utf-8";
	m_source_view_session.SetSourceEncoding(sourceEncoding);
	m_source_view_session.SetMemoryProfilingEnabled(!AU::_ARGS.source_memory_benchmark_path.IsEmpty());
	return m_source_view_session.PrepareSourceDocument(previous, &sourceProof);
}


EditorView CMainFrame::NextEditorView()
{
	const EditorView current = m_editor_view_state.Current();
	const bool ctrlTabActive = m_editor_view_state.CtrlTabActive();
	const EditorView target = NextCtrlTabEditorView(current,
		m_editor_view_state.Previous(), m_editor_view_state.LastCtrlTabView(), ctrlTabActive);
	if(!ctrlTabActive)
	{
		m_editor_view_state.SetLastCtrlTabView(current);
		m_editor_view_state.SetCtrlTabActive(true);
	}
	return target;
}

void CMainFrame::PresentEditorViewChangeFailure(const EditorViewChangeResult& result)
{
	if (result.failure == EditorViewChangeFailure::HtmlUnavailable)
	{
		StartupTrace::Warning(L"selection", L"E281",
			L"view switch ignored: HTML document is unavailable");
	}
}

void CMainFrame::ShowView(EditorView vt)
{
    FBE_TRACE_ZONE("Editor.SwitchView");
    if (!m_document_session.HasDocument()) return;
	const EditorView previous = m_editor_view_state.Current();
	if (previous == vt) m_hasDeferredPasteView = false;
	if (previous != vt) {
		const GUID document = m_doc->ClipboardIdentity();
		if (!m_doc->m_body.FlushPendingHtmlPasteForViewChange()) {
			m_hasDeferredPasteView = true;
			m_deferredPasteView = vt;
			m_deferredPasteDocument = document;
			return;
		}
		if (!m_doc || !m_document_session.HasDocument() ||
			!::IsEqualGUID(document, m_doc->ClipboardIdentity())) return;
		m_hasDeferredPasteView = false;
	}
	StartupTrace::ScopedOperation operation(previous == vt ? StartupTrace::Operation::None : StartupTrace::Operation::ViewSwitch);
	if(previous != vt) {
		HideCaretMarker();
		m_doc->m_body.CancelPendingSearchReplacement();
		m_doc->m_body.ClearTableSelection();
		m_doc->m_body.ClearSearchHighlights();
	}
	if (!m_editor_view_state.CtrlTabActive() && previous != vt)
		m_editor_view_state.SetLastCtrlTabView(previous);
	EditorViewPresentationContext presentationContext = {
		m_view, m_splitter, m_source, m_doc, m_editor_selection_state,
		_Settings.ViewDocumentTree(), _Settings.ShowTreeInDescription() };
	EditorViewPresentationHost presentation(presentationContext);
	const auto recordMode = [&]() {
		const EditorView current = m_editor_view_state.Current();
		StartupTrace::SetActiveEditorMode(current == BODY ? StartupTrace::EditorMode::Body : (current == DESC ? StartupTrace::EditorMode::Description : StartupTrace::EditorMode::Source));
	};
	EditorViewChangeResult result;
	try { result = m_editor_view_controller.ChangeView(m_editor_view_state, *this, presentation, vt); }
	catch (...) { recordMode(); throw; }
	recordMode();
	if (!result.Succeeded())
		PresentEditorViewChangeFailure(result);
	else {
		operation.Succeeded();
		StartupTrace::Event(L"source-phase", L"SV190", L"view command UI started");
		ApplyEditorViewCommandUi(result.previous, result.current);
		StartupTrace::Event(L"source-phase", L"SV191", L"view command UI completed");
	}
}

void CMainFrame::ApplyEditorViewCommandUi(EditorView prev, EditorView vt)
{
	m_doc->m_body.SetSourceSearchWindow(vt == SOURCE ? m_source.m_hWnd : nullptr);
	if (vt != BODY)
		for (UINT command : kBodyStructuralCommands) UIEnable(command, FALSE);
	UIEnable(ID_EDIT_ADDBINARY, vt != SOURCE);
	UIEnable(ID_VIEW_FIND_RESULTS, vt != DESC || m_editor_results_splitter.GetSinglePaneMode() == SPLIT_PANE_NONE);
	m_doc->m_body.QueueNbspMarkerRefresh();
	if (prev != vt)
		InvalidateSelectionContext();
	if (vt != BODY && m_Speller) m_Speller->EndDocumentCheck();
	if (prev != vt) {
		m_doc->m_body.CloseFindDialog(m_doc->m_body.m_find_dlg);
		m_doc->m_body.CloseFindDialog(m_sci_find_dlg);
		m_doc->m_body.CloseFindDialog(m_doc->m_body.m_replace_dlg);
		m_doc->m_body.CloseFindDialog(m_sci_replace_dlg);
	}
	const bool treeAvailable = vt == BODY || (vt == DESC && _Settings.ShowTreeInDescription());
	UIEnable(ID_VIEW_TREE, treeAvailable);
	UISetCheck(ID_VIEW_TREE, treeAvailable && _Settings.ViewDocumentTree());
	if (treeAvailable && _Settings.ViewDocumentTree() &&
		m_document_tree_presented_generation == m_document_session.OpenGeneration() &&
		m_document_tree_open_generation != m_document_tree_presented_generation)
		RebuildDocumentTree();
	UISetCheck(ID_VIEW_BODY, vt == BODY); UISetCheck(ID_VIEW_DESC, vt == DESC); UISetCheck(ID_VIEW_SOURCE, vt == SOURCE);
	UIEnable(ID_VIEW_SHOW_TEXT_CARET, vt != SOURCE);
	if (vt == BODY && prev == SOURCE && m_editor_selection_state.BodySource().sourceToBodyTransferred && _Settings.ViewDocumentTree())
		m_document_tree.HighlightItemAtPos(m_doc->m_body.SelectionContainer());
	if (vt == BODY) { m_sel_changed = true; if (m_Speller && _Settings.GetUseSpellChecker()) m_Speller->SetDocumentLanguage(); }
	InvalidateUi(UiDirtyView | UiDirtySelection | UiDirtyToolbar | UiDirtyStatus);
	if (vt == DESC) {
		m_contextAttributeBars.ClearLinkState(); m_contextAttributeBars.ClearTableState();
		m_contextAttributeBars.SetLinkAvailability(LinkAttributeAvailability{ false, false, false, false });
		m_contextAttributeBars.SetTableAvailability(TableAttributeAvailability{ false, false, false, false, false, false, false, false, false });
		SetStatusContext(L"");
	}
	if (vt == SOURCE) { SetStatusContext(L""); RefreshLocalizedToolbarButtonTexts(m_CmdToolbar); RefreshLocalizedToolbarButtonTexts(m_ScriptsToolbar); }
	UpdateStatusBar();
}

static SourceEditorConfig BuildSourceEditorConfig()
{
	SourceEditorConfig config = _Settings.XmlEditorConfig();
	config.undoSelectionHistory = !AU::_ARGS.disable_undo_selection_history;
	return config;
}

LRESULT CMainFrame::OnFileValidate(WORD, WORD, HWND, BOOL&) {
  if (!IsSourceActive() && !m_doc->CheckVisualNestingForConversion()) return 0;
  int col = 0, line = 0;
  bool fv;
  CString validationError;
  ClearSourceValidationAnnotations();
  if (IsSourceActive())
    fv=m_doc->SetXMLAndValidate(m_source,true,line,col,&validationError);// ?? ?????? Source
  else
    fv=m_doc->Validate(line,col);						// ?? ?????? Body
  if (fv) {
    CString binaryWarning;
    if (!ValidateFb2BinarySemantics(m_doc, validationError, binaryWarning)) {
      fv = false;
      line = 1;
      col = 1;
    } else {
      ClearSourceValidationAnnotations();
      SetValidationStatus(FBEStatusBar::ValidationStatus::Valid);
      if (!binaryWarning.IsEmpty()) m_status.SetPaneText(ID_PANE_VALIDATION, binaryWarning);
      return 0;
    }
  }
  if (!fv) {
		SetValidationStatus(FBEStatusBar::ValidationStatus::Invalid);
    ShowView(SOURCE);
    if (!IsSourceActive()) return 0;
    ShowSourceValidationAnnotation(line, col, validationError);
    SourceGoTo(line, col);
  }
  return 0;
}

LRESULT CMainFrame::OnFileQualityCheck(WORD, WORD, HWND, BOOL&)
{
	if (!m_doc || m_doc->GetDocumentFileType() != FictionBookFileType::Fb2) return 0;
	CString snapshot;
	CString snapshotError;
	if (IsSourceActive()) {
		if (!m_xml_script_backend.GetSourceText(snapshot)) snapshot.Empty();
	} else {
		MSXML2::IXMLDOMDocument2Ptr document = m_doc->CreateDOMForAnalysis(&snapshotError);
		if (document) snapshot = static_cast<const wchar_t*>(_bstr_t(document->xml));
	}
	if (snapshot.IsEmpty()) {
		CString message(FbeLoadRuntimeStringByKey(L"fbe.quality.snapshot.failed", L"Unable to read the current document XML."));
		if (!snapshotError.IsEmpty()) { message += L"\n\n"; message += snapshotError; }
		::MessageBoxW(m_hWnd, message, FbeLoadRuntimeStringByKey(L"fbe.quality.caption", L"FB2 quality check"), MB_ICONERROR);
		return 0;
	}
	Fb2Quality::Report report;
	if (!Fb2Quality::AnalyzeWithProgress(m_hWnd, snapshot, report)) return 0;
	if (report.ErrorCount() == 0 && report.WarningCount() == 0) {
		U::MessageBox(m_hWnd, FbeLoadRuntimeStringByKey(L"fbe.quality.no_errors_or_warnings", L"No errors or warnings found."),
			FbeLoadRuntimeStringByKey(L"fbe.quality.caption", L"FB2 quality check"), MB_OK | MB_ICONINFORMATION);
		return 0;
	}
	const int selectedIssue = Fb2Quality::ShowReport(m_hWnd, report);
	if (selectedIssue >= 0 && static_cast<size_t>(selectedIssue) < report.issues.size()) {
		ShowView(SOURCE);
		CString source;
		Fb2Quality::SourceRange range;
		if (m_xml_script_backend.GetSourceText(source) &&
			Fb2Quality::ResolveSourceRange(report.issues[selectedIssue], source, range) &&
			m_source.SendMessage(SCI_GETCODEPAGE) == SC_CP_UTF8) {
			const int start = ::WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, source, range.start, NULL, 0, NULL, NULL);
			const int end = ::WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, source, range.end, NULL, 0, NULL, NULL);
			const int sourceBytes = ::WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, source, source.GetLength(), NULL, 0, NULL, NULL);
			if (start >= 0 && end > start && sourceBytes == m_source.SendMessage(SCI_GETLENGTH)) {
				m_source.SendMessage(SCI_SETSEL, start, end);
				m_source.SendMessage(SCI_SCROLLCARET);
				return 0;
			}
		}
		::MessageBoxW(m_hWnd, FbeLoadRuntimeStringByKey(L"fbe.quality.goto.unavailable", L"Unable to locate this issue reliably in the current XML."),
			FbeLoadRuntimeStringByKey(L"fbe.quality.caption", L"FB2 quality check"), MB_ICONINFORMATION);
	}
	return 0;
}

void  CMainFrame::SciModified(const SCNotification& scn) {
	m_source.HandleModified(scn);
}

void CMainFrame::ClearSourceValidationAnnotations()
{
	m_source.SendMessage(SCI_EOLANNOTATIONCLEARALL);
}

void CMainFrame::ShowSourceValidationAnnotation(int line, int column, const CString& message)
{
	if (line <= 0)
		return;

	CString annotation = message;
	annotation.Replace(L'\r', L' ');
	annotation.Replace(L'\n', L' ');
	if (annotation.IsEmpty())
		annotation.Format(L"XML validation error (line %d, column %d)", line, column);

	CW2A annotationUtf8(annotation, CP_UTF8);
	const int sourceLine = line - 1;
	m_source.SendMessage(SCI_EOLANNOTATIONSETTEXT, sourceLine, reinterpret_cast<LPARAM>(static_cast<LPCSTR>(annotationUtf8)));
	m_source.SendMessage(SCI_EOLANNOTATIONSETSTYLE, sourceLine, STYLE_LINENUMBER);
	m_source.SendMessage(SCI_EOLANNOTATIONSETVISIBLE, EOLANNOTATION_STANDARD);
}

bool CMainFrame::SciUpdateUI(bool gotoTag)
{
    FBE_TRACE_ZONE("Editor.UpdateSourceUI");
	UpdateStatusBar();
	const SourceEditorConfig config = BuildSourceEditorConfig();
	if (gotoTag) UIEnable(ID_GOTO_MATCHTAG, m_source.GotoMatchingTag());
	else {
		m_source.UpdateTagHighlight({ config.tagHighlight, config.tagHighlightFullTag ? XmlTagHighlightMode::FullTag : XmlTagHighlightMode::NameOnly, config.tagHighlightAttributes, config.tagHighlightErrors });
		UIEnable(ID_GOTO_MATCHTAG, m_source.HasMatchingTag());
	}
	return true;
}

void CMainFrame::SciGotoWrongTag()
{
	CWaitCursor hourglass;
	m_source.GotoWrongTag();

}

void CMainFrame::ShowFb2Autocomplete(int character)
{
	if (character != '<' && character != '/' && character != ' ' && character != ':' && character != '#')
		return;

	class ScintillaTextReader : public Fb2SourceTextReader
	{
	public:
		explicit ScintillaTextReader(HWND source) : m_source(source) {}
		std::size_t Length() const { return static_cast<std::size_t>(::SendMessage(m_source, SCI_GETLENGTH, 0, 0)); }
		void Read(std::size_t position, std::size_t length, std::string& text) const
		{
			text.assign(length + 1, '\0');
			Sci_TextRangeFull range = {};
			range.chrg.cpMin = static_cast<sptr_t>(position);
			range.chrg.cpMax = static_cast<sptr_t>(position + length);
			range.lpstrText = &text[0];
			::SendMessage(m_source, SCI_GETTEXTRANGEFULL, 0, reinterpret_cast<LPARAM>(&range));
			text.resize(strlen(text.c_str()));
		}
	private:
		HWND m_source;
	};

	const sptr_t caret = m_source.SendMessage(SCI_GETCURRENTPOS);
	ScintillaTextReader reader(m_source.m_hWnd);
	Fb2SourceStructuralContextResolver resolver;
	Fb2AutocompleteResult result = m_fb2_autocomplete.Complete(resolver.Resolve(reader, static_cast<std::size_t>(caret), character), character);
	if (result.needsDocumentIds)
	{
		const sptr_t length = m_source.SendMessage(SCI_GETLENGTH);
		std::vector<char> document(static_cast<size_t>(length) + 1);
		m_source.SendMessage(SCI_GETTEXT, length + 1, reinterpret_cast<LPARAM>(&document[0]));
		result.candidates = m_fb2_autocomplete.CompleteIds(&document[0]);
	}
	if (!result.candidates.empty())
		m_source.SendMessage(SCI_AUTOCSHOW, 0, reinterpret_cast<LPARAM>(result.candidates.c_str()));
}

void  CMainFrame::SciMarginClicked(const SCNotification& scn)
{
	m_source.HandleMarginClick(scn);
}


void CMainFrame::GoToSelectedTreeItem()
{
  CTreeItem ii(m_document_tree.GetSelectedItem());
  if (!ii.IsNull() && ii.GetData())
  {
    if(m_editor_view_state.Current() != BODY)
	{
		ShowView();
	}
    GoTo((MSHTML::IHTMLElement*) ii.GetData());
  }
}

void CMainFrame::SciCollapse(int level2Collapse, bool mode)
{
	m_source.SendMessage(SCI_COLOURISE, 0, -1);
	const auto maxLine = m_source.SendMessage(SCI_GETLINECOUNT);

	for (Sci_Position line = 0; line < maxLine; ++line)
	{
		const auto foldLevel = m_source.SendMessage(SCI_GETFOLDLEVEL, line);
		int level = static_cast<int>(foldLevel);
		if (level & SC_FOLDLEVELHEADERFLAG)
		{
			level -= SC_FOLDLEVELBASE;
			if (level2Collapse == (level & SC_FOLDLEVELNUMBERMASK))
				if ((m_source.SendMessage(SCI_GETFOLDEXPANDED, line) != 0) != mode)
					m_source.SendMessage(SCI_TOGGLEFOLD, line);
		}
	}
}

MSHTML::IHTMLDOMNodePtr CMainFrame::MoveRightElementWithoutChildren(MSHTML::IHTMLDOMNodePtr node)
{
	MSHTML::IHTMLDOMNodePtr move_from;
	MSHTML::IHTMLDOMNodePtr move_to;
	MSHTML::IHTMLDOMNodePtr insert_before;
	MSHTML::IHTMLDOMNodePtr ret;
	// ?????? ???? ???????? ?????? ??????????? ?????
	// ????? ???? ????? ????? ?????? ?????? ????????

	if(!(bool)(ret = MoveRightElement(node)))
		return 0;

	MSHTML::IHTMLDOMNodePtr nextSibling = GetNextSiblingSection(node);

	MSHTML::IHTMLDOMNodePtr child = GetFirstChildSection(node);
	if((bool)child)
	{
		MSHTML::IHTMLDOMNodePtr parent = node->parentNode ;
		move_to = parent;
		insert_before = 0;
		MSHTML::IHTMLDOMNodePtr nextChild;
        do
		{
			move_from = child;
			nextChild = GetNextSiblingSection(child);
			m_doc->MoveNode(move_from, move_to, insert_before);
			child = nextChild;
		}while(nextChild);
	}

	return ret;
}

MSHTML::IHTMLDOMNodePtr CMainFrame::MoveRightElement(MSHTML::IHTMLDOMNodePtr node)
{
	MSHTML::IHTMLDOMNodePtr move_from;
	MSHTML::IHTMLDOMNodePtr move_to;
	MSHTML::IHTMLDOMNodePtr insert_before;
	// ?????? ???? ???????? ?????? ??????????? ?????

	if(!(bool)node)
		return 0;

	// ???? ????? ??????? ?????? ??????
	if(!IsNodeSection(node))
		return 0;

	// ???? ?? ????? ??????????? ????, ?? ?? ?????? ??????
	MSHTML::IHTMLDOMNodePtr prev_sibling = GetPrevSiblingSection(node);

	if(!(bool)prev_sibling)
		return 0;

	MSHTML::IHTMLDOMNodePtr child = GetLastChildSection(prev_sibling);

	// ?????? ???? ????????? ???????? ?????? ??????????? ?????
	move_to = prev_sibling;
	insert_before = 0;
	move_from = node;

	if(!IsEmptySection(move_to))
	{
		CreateNestedSection(move_to);
	}

	return m_doc->MoveNode(move_from, move_to, insert_before);
}

MSHTML::IHTMLDOMNodePtr CMainFrame::MoveLeftElement(MSHTML::IHTMLDOMNodePtr node)
{
	MSHTML::IHTMLDOMNodePtr ret;
	// ?????? ????  ????????? ?????? ?????? ????
	// ? ????? ????????? ??????? ?????? ??????

	if(!(bool)node)
		return 0;

	// ???? ????? ??????? ?????? ??????
	if(!IsNodeSection(node))
		return 0;

	// ???? ?? ????? ??????????? ????, ?? ?? ?????? ??????
	MSHTML::IHTMLDOMNodePtr parent = node->parentNode;
	if(!(bool)parent || !IsNodeSection(parent->parentNode))
		return 0;

	MSHTML::IHTMLDOMNodePtr sibling = node->nextSibling;

	while((bool)sibling)
	{
		MSHTML::IHTMLDOMNodePtr next_sibling = sibling->nextSibling;
		m_doc->MoveNode(sibling, node, 0);
		sibling = next_sibling;
	}
	// ?????? ????  ????????? ?????? ?????? ????
	ret = m_doc->MoveNode(node, parent->parentNode, parent->nextSibling);

	return ret;
}

bool CMainFrame::IsNodeSection(MSHTML::IHTMLDOMNodePtr node)
{
	if(!(bool)node)
	{
		return false;
	}

	MSHTML::IHTMLElementPtr elem = MSHTML::IHTMLElementPtr(node);
	if(!(bool)elem)
	{
		return false;
	}

	return (U::scmp(elem->tagName,L"DIV") == 0 && (U::scmp(elem->className,L"section") == 0 || U::scmp(elem->className,L"body")==0));
}

MSHTML::IHTMLDOMNodePtr CMainFrame::GetFirstChildSection(MSHTML::IHTMLDOMNodePtr node)
{
	if(!(bool)node)
		return 0;

	MSHTML::IHTMLDOMNodePtr child = node->firstChild;

	if(!(bool)child)
		return 0;

	if(IsNodeSection(child))
		return child;

	return GetNextSiblingSection(child);
}

MSHTML::IHTMLDOMNodePtr CMainFrame::GetNextSiblingSection(MSHTML::IHTMLDOMNodePtr node)
{
	if(!(bool)node)
		return 0;

	node = node->nextSibling;

	while(1)
	{
		if(!(bool)node)
			return 0;

		if(IsNodeSection(node))
			return node;

		node = node->nextSibling;
	}

	return 0;
}

MSHTML::IHTMLDOMNodePtr CMainFrame::GetPrevSiblingSection(MSHTML::IHTMLDOMNodePtr node)
{
	if(!(bool)node)
		return 0;

	node = node->previousSibling;

	while(1)
	{
		if(!(bool)node)
			return 0;

		if(IsNodeSection(node))
			return node;

		node = node->previousSibling;
	}

	return 0;
}

MSHTML::IHTMLDOMNodePtr CMainFrame::GetLastChildSection(MSHTML::IHTMLDOMNodePtr node)
{
	if(!(bool)node)
		return 0;

	MSHTML::IHTMLDOMNodePtr child = node->lastChild;

	if(!(bool)child)
		return 0;

	if(IsNodeSection(child))
		return child;

	return GetPrevSiblingSection(child);
}

LRESULT CMainFrame::OnSciCollapse(WORD /* unused: cose */, WORD wID, HWND, BOOL&)
{
	if(m_editor_view_state.Current() == SOURCE)
		SciCollapse(wID - ID_SCI_COLLAPSE_BASE, false);

	if(m_document_tree.IsWindowVisible())
		m_document_tree.m_tree.m_tree.Collapse(0, wID - ID_SCI_COLLAPSE_BASE, false);

	return 0;
}

LRESULT CMainFrame::OnSciExpand(WORD /* unused: cose */, WORD wID, HWND, BOOL&)
{
	if(m_editor_view_state.Current() == SOURCE)
		SciCollapse(wID - ID_SCI_EXPAND_BASE, true);

	if(m_document_tree.IsWindowVisible())
		m_document_tree.m_tree.m_tree.Collapse(0, wID - ID_SCI_EXPAND_BASE, true);

	return 0;
}

//////////////////////////////////////////////////////////////////////
/// @fn CMainFrame::IsEmptySection
///
/// ??????? ????????? ???? ?? ???????? ????? ?????? ???. ??????? ?????????
/// ????? ?????????????????? ????????, ?????????? ?????? ???? ??????, ????????
/// ?? ????????, ????????? ?????, ????????? ??????? ? ???????? ?????????
///	@param MSHTML::IHTMLDOMNodePtr section [in, out] ??????????? ??????
/// @return bool true - ???? ?????? ??????
/// @date 17.12.07 @author ????? ????
//////////////////////////////////////////////////////////////////////
bool CMainFrame::IsEmptySection(MSHTML::IHTMLDOMNodePtr section)
{
	section = section->firstChild;
	if(!(bool)section)
		return true;
	do
	{
		long node_type = section->nodeType;

		if(node_type == 3)//text node
		{
			variant_t vt = section->nodeValue;
			BSTR node_value = vt.bstrVal;
			if(!IsEmptyText(node_value))
			{
				return false;
			}
		}
		else
		{
			_bstr_t tag_name(section->nodeName);
			MSHTML::IHTMLElementPtr elem = (MSHTML::IHTMLElementPtr)section;
			_bstr_t class_name(elem->className);

			if((0 == U::scmp(tag_name, L"DIV")) &&
				((0 == U::scmp(class_name, L"section"))
				|| (0 == U::scmp(class_name, L"title"))
				|| (0 == U::scmp(class_name, L"epigraph"))
				|| (0 == U::scmp(class_name, L"annotation"))
				|| (0 == U::scmp(class_name, L"image"))
				))
			{
				continue;
			}

			if(!IsEmptyText(elem->outerText))
			{
				return false;
			}
		}
	}while((bool)(section = section->nextSibling));

	return true;
}

bool CMainFrame::IsEmptyText(BSTR text)
{
	wchar_t* ch = text;
	if(!ch)
		return true;

	while(*ch)
	{
		if(*ch != L' ' && *ch != L'\r' && *ch != L'\n' && *ch != L'\t')
			return false;

		++ch;
	}
	return true;
}

MSHTML::IHTMLDOMNodePtr CMainFrame::CreateNestedSection(MSHTML::IHTMLDOMNodePtr node)
{
	MSHTML::IHTMLDOMNodePtr section = node->firstChild;
	MSHTML::IHTMLDOMNodePtr new_node;
	if(!(bool)section)
		return 0;
	do
	{
		_bstr_t tag_name(section->nodeName);
		MSHTML::IHTMLElementPtr elem = (MSHTML::IHTMLElementPtr)section;
		_bstr_t class_name(elem->className);

		if((0 == U::scmp(tag_name, L"DIV")) &&
			((0 == U::scmp(class_name, L"section"))
			|| (0 == U::scmp(class_name, L"title"))
			|| (0 == U::scmp(class_name, L"epigraph"))
			|| (0 == U::scmp(class_name, L"annotation"))
			|| (0 == U::scmp(class_name, L"image"))
			))
		{
			continue;
		}

		MSHTML::IHTMLElementPtr new_elem = m_doc->m_body.Document()->createElement(L"DIV");
		new_elem->className = L"section";
		new_node = MSHTML::IHTMLDOMNodePtr(new_elem);
		MSHTML::IHTMLDOMNodePtr insert_before = section;
		m_doc->MoveNode(new_node, node, insert_before);
		do
		{
			MSHTML::IHTMLDOMNodePtr next_node = section->nextSibling;
			m_doc->MoveNode(section, new_node, 0);
			section = next_node;
		}while((bool)section);
		break;

	}while((bool)(section = section->nextSibling));

	return new_node;
}

void CMainFrame::ClearSelection()
{
	m_editor_selection_state.ClearHtmlRanges();
}

void CMainFrame::SourceGoTo(int line, int col)
{
	if (line <= 0) return;
	const auto sourceLine = (std::min<sptr_t>)(line - 1, m_source.SendMessage(SCI_GETLINECOUNT) - 1);
	const auto start = m_source.SendMessage(SCI_POSITIONFROMLINE, sourceLine);
	const auto end = m_source.SendMessage(SCI_GETLINEENDPOSITION, sourceLine);
	// MSXML reports a one-based UTF-16 column. Scintilla positions are UTF-8 bytes.
	const auto position = m_source.SendMessage(SCI_POSITIONRELATIVECODEUNITS, start, col > 1 ? col - 1 : 0);
	if (!m_source.SendMessage(SCI_GETLINEVISIBLE, sourceLine))
		m_source.SendMessage(SCI_ENSUREVISIBLEENFORCEPOLICY, sourceLine);
	m_source.SetFocus();
	m_source.SendMessage(SCI_SETEMPTYSELECTION, position < 0 ? end : (std::min)(position, end));
	m_source.SendMessage(SCI_SCROLLCARET);
}

bool CMainFrame::CheckFileTimeStamp()
{
	if (m_document_session.Location().storagePath.IsEmpty() || !IsDocumentLocationModified(m_document_session.Location())) return false;
	const int decision = U::MessageBox(MB_YESNO, IDS_FILE_CHANGED_CPT, IDS_FILE_CHANGED_MSG,
		static_cast<LPCWSTR>(m_doc->m_filename));
	if(decision == IDYES) return ReloadFile();
	if(decision == IDNO) m_document_session.AcceptExternalVersion();
	return false;
}

bool CMainFrame::RefreshClipboardState()
{
	const bool previous = m_clipboard_has_bitmap;
	m_clipboard_has_bitmap = BitmapInClipboard();
	return previous != m_clipboard_has_bitmap;
}

void CMainFrame::UpdateClipboardCommands()
{
	if (!m_doc || !m_document_session.HasDocument()) return;
	if (IsSourceActive())
	{
		const bool canPaste = m_source.SendMessage(SCI_CANPASTE) != 0;
		UIEnable(ID_EDIT_PASTE, canPaste);
		UIEnable(ID_EDIT_PASTE_TEXT, canPaste);
		UIEnable(ID_EDIT_PASTE2, canPaste);
	}
	else if (m_editor_view_state.Current() == BODY)
	{
		UIEnable(ID_EDIT_PASTE, m_source.SendMessage(SCI_CANPASTE) || m_clipboard_has_bitmap);
		UIEnable(ID_EDIT_PASTE_TEXT, ::IsClipboardFormatAvailable(CF_UNICODETEXT));
	}
	else if (m_editor_view_state.Current() == DESC)
	{
		OLECMD command = { IDM_PASTE, 0 };
		m_doc->m_body.QueryStatus(&command, 1);
		const bool hasText = ::IsClipboardFormatAvailable(CF_UNICODETEXT) || ::IsClipboardFormatAvailable(CF_TEXT);
		const bool canPaste = hasText && (command.cmdf & OLECMDF_ENABLED) != 0;
		UIEnable(ID_EDIT_PASTE, canPaste);
		UIEnable(ID_EDIT_PASTE_TEXT, canPaste);
		UIEnable(ID_EDIT_PASTE2, canPaste);
	}
}

void CMainFrame::RefreshClipboardStateFallbackIfDue()
{
	if (m_clipboard_listener_registered)
		return;
	const DWORD now = ::GetTickCount();
	if (m_clipboard_fallback_check_started && static_cast<DWORD>(now - m_last_clipboard_fallback_check) < 1000)
		return;
	m_clipboard_fallback_check_started = true;
	m_last_clipboard_fallback_check = now;
	if (StartupTrace::Enabled()) ++g_idleProfile.clipboardChecks;
	if (RefreshClipboardState())
	{
		UpdateClipboardCommands();
		InvalidateUi(UiDirtyClipboard | UiDirtyToolbar);
	}
}

bool CMainFrame::CheckFileTimeStampIfDue()
{
	// Fingerprinting can touch a network or removable drive.  It is not UI
	// state and therefore must not be paid for once per idle iteration.
	const DWORD now = ::GetTickCount();
	if (m_external_file_check_started && static_cast<DWORD>(now - m_last_external_file_check) < 1000)
		return false;
	m_external_file_check_started = true;
	m_last_external_file_check = now;
	if (StartupTrace::Enabled()) ++g_idleProfile.fileChecks;
	return CheckFileTimeStamp();
}

bool CMainFrame::ReloadFile()
{
	if (m_document_session.Location().IsArchive())
		return LoadFile(m_document_session.Location().storagePath, &m_document_session.Location()) == OK;

	EnableWindow(FALSE);
	m_status.SetPaneText(ID_DEFAULT_PANE, FbeLoadRuntimeString(IDS_STATUS_LOADING));
	DocumentLifecycleController lifecycle(*this, m_doc, m_document_session, m_view);
	const DocumentLifecycleResult lifecycleResult = lifecycle.ReloadNormal(m_doc->m_filename);
	EnableWindow(TRUE);
	if (!lifecycleResult.Succeeded()) return false;
	AttachDocument(m_doc);
	return true;
}


void CMainFrame::GoTo(int selected_pos)
{
	MSHTML::IHTMLElementCollectionPtr children(m_doc->m_body.Document()->body->children);
	long			      c_len=children->length;

	MSHTML::IHTMLElementPtr fbw_body;

	for (long i=0;i<c_len;++i)
	{
		MSHTML::IHTMLElementPtr div(children->item(i));
		if (!(bool)div)
			continue;

		if (U::scmp(div->tagName,L"DIV")==0 && U::scmp(div->id,L"fbw_body")==0)
		{
			fbw_body = div;
			break;
		}
	}
	MSHTML::IHTMLTxtRangePtr rng(MSHTML::IHTMLBodyElementPtr(m_doc->m_body.Document()->body)->createTextRange());
	rng->moveToElementText(fbw_body);
	rng->collapse(VARIANT_TRUE);
	rng->move(L"character", selected_pos);
	rng->select();
}

bool CMainFrame::HasNbspDisplayHistory()
{
	if (!m_document_session.HasDocument()) return false;
	if (!m_doc) return true;
	try {
		IServiceProviderPtr services(m_doc->m_body.Document());
		CComPtr<IOleUndoManager> manager;
		if (!services || FAILED(services->QueryService(SID_SOleUndoManager, IID_IOleUndoManager, reinterpret_cast<void**>(&manager))) || !manager) return true;
		DWORD parentState = 0;
		const HRESULT parentResult = manager->GetOpenParentState(&parentState);
		if (parentResult != S_FALSE) return true;
		for (bool redo : {false, true}) {
			CComPtr<IEnumOleUndoUnits> entries;
			const HRESULT enumerate = redo ? manager->EnumRedoable(&entries) : manager->EnumUndoable(&entries);
			if (FAILED(enumerate) || !entries) return true;
			CComPtr<IOleUndoUnit> unit;
			const HRESULT next = entries->Next(1, &unit, NULL);
			if (next != S_FALSE) return true;
		}
		return false;
	} catch (const _com_error&) { return true; }
}

bool CMainFrame::ShowSettingsDialog(HWND parent)
{
	SettingsOpenTrace directTrace(L"direct", !SettingsOpenTrace::Current());
	auto* trace = SettingsOpenTrace::Current();
	const int oldMainIconSize = _Settings.GetMainToolbarIconSize();
	const int oldScriptIconSize = _Settings.GetScriptIconSize();
	const int oldIconScale = _Settings.GetInterfaceIconScale();
	const bool nbspDisplayLocked = [&] {
		SettingsOpenTrace::Stage stage(L"settings.nbsp_undo_query");
		return HasNbspDisplayHistory();
	}();
	if(trace) SettingsOpenTrace::Count(L"settings.nbsp_undo_present", nbspDisplayLocked ? 1 : 0);
	CSettingsDlg dlg = [&] {
		SettingsOpenTrace::Stage stage(L"settings.construct_dialog");
		return CSettingsDlg(m_doc ? m_doc->m_body.m_file_path : CString(), nbspDisplayLocked);
	}();
	if(trace) trace->BeginModal();
	const INT_PTR result = dlg.DoModal(parent);
	if(trace) trace->Close(result == IDOK ? L"ok" : (result == IDCANCEL ? L"cancel" : L"error"));
	if(result != IDOK) return false;
	const UINT dpi = UiMetrics::DpiForWindow(m_hWnd);
	if(oldIconScale != _Settings.GetInterfaceIconScale()) {
		const bool mainApplied = RebuildCommandToolbarImages(dpi);
		if(!mainApplied || !ApplyScriptIconSize()) {
			_Settings.SetInterfaceIconScale(oldIconScale);
			_Settings.SetMainToolbarIconSize(oldMainIconSize);
			_Settings.SetScriptIconSize(oldScriptIconSize);
			const bool mainRestored = mainApplied ? RebuildCommandToolbarImages(dpi) :
				::GetPropW(m_CmdToolbar, L"FBE.Toolbar.ImageRestoreFailed") == NULL;
			bool scriptRestored = ApplyScriptIconSize() &&
				::GetPropW(m_ScriptsToolbar, L"FBE.Toolbar.ImageRestoreFailed") == NULL;
			for(const auto& runtime : m_scriptToolbars.Items())
				if(::IsWindow(runtime.window) && ::GetPropW(runtime.window, L"FBE.Toolbar.ImageRestoreFailed")) scriptRestored = false;
			_Settings.Save();
			const CString message = mainRestored && scriptRestored
				? FbeLoadRuntimeStringByKey(L"fbe.settings.interface_icon_scale.failed", L"Could not change the interface icon scale. The previous scale was restored.")
				: FbeLoadRuntimeStringByKey(L"fbe.settings.main_toolbar_icon_size.restore_failed", L"Could not restore the previous toolbar appearance. Restart FBE to reload the saved size.");
			MessageBox(message, FbeLoadRuntimeStringByKey(L"fbe.settings.validation.caption", L"Settings"), MB_OK | MB_ICONERROR);
		}
		m_document_tree.m_tree.UpdateDpiMetrics(dpi);
		const HINSTANCE module = ATL::_AtlBaseModule.GetModuleInstance();
		RebuildOwnedNativeMenuBitmaps(module, dpi);
		UpdateFb2FileMenuIcons(m_MenuBar, module, dpi);
		RegisterCommandBarNativeMenuBitmaps(m_MenuBar, dpi, m_plugins);
		RefreshScriptMenuBitmaps(dpi);
		if(m_rebar.IsWindow()) { m_rebar.SendMessage(WM_SIZE); UpdateLayout(); }
		return true;
	}
	if(oldMainIconSize != _Settings.GetMainToolbarIconSize() && !RebuildCommandToolbarImages(dpi)) {
		_Settings.SetMainToolbarIconSize(oldMainIconSize);
		_Settings.Save();
		const bool restoreFailed = ::GetPropW(m_CmdToolbar, L"FBE.Toolbar.ImageRestoreFailed") != NULL;
		const CString message = restoreFailed
			? FbeLoadRuntimeStringByKey(L"fbe.settings.main_toolbar_icon_size.restore_failed", L"Could not restore the previous toolbar appearance. Restart FBE to reload the saved size.")
			: FbeLoadRuntimeStringByKey(L"fbe.settings.main_toolbar_icon_size.failed", L"Could not change the main toolbar icon size. The previous size was restored.");
		MessageBox(message,
			FbeLoadRuntimeStringByKey(L"fbe.settings.validation.caption", L"Settings"), MB_OK | MB_ICONERROR);
	}
	if(m_rebar.IsWindow()) { m_rebar.SendMessage(WM_SIZE); UpdateLayout(); }
	if(!ApplyScriptIconSize()) {
		_Settings.SetScriptIconSize(oldScriptIconSize);
		_Settings.Save();
		bool restoreFailed = ::GetPropW(m_ScriptsToolbar, L"FBE.Toolbar.ImageRestoreFailed") != NULL;
		for(const auto& runtime : m_scriptToolbars.Items())
			if(::IsWindow(runtime.window) && ::GetPropW(runtime.window, L"FBE.Toolbar.ImageRestoreFailed")) restoreFailed = true;
		const CString message = restoreFailed
			? FbeLoadRuntimeStringByKey(L"fbe.settings.main_toolbar_icon_size.restore_failed", L"Could not restore the previous toolbar appearance. Restart FBE to reload the saved size.")
			: FbeLoadRuntimeStringByKey(L"fbe.settings.script_icon_size.failed", L"Could not change the script icon size. The previous size was restored.");
		MessageBox(message, FbeLoadRuntimeStringByKey(L"fbe.settings.validation.caption", L"Settings"), MB_OK | MB_ICONERROR);
	}
	return true;
}

LRESULT CMainFrame::OnApplyXmlSourceTheme(UINT, WPARAM, LPARAM, BOOL&)
{
	ApplyXmlSourceEditorChanges(false);
	return 0;
}
void CMainFrame::ApplyXmlSourceEditorChanges(bool saveSettings)
{
	const EditorView activeView = m_editor_view_state.Current();
	const SourceEditorConfig config = BuildSourceEditorConfig();
	m_source.ApplyConfiguration(config);
	m_source.UpdateTagHighlight({ config.tagHighlight, config.tagHighlightFullTag ? XmlTagHighlightMode::FullTag : XmlTagHighlightMode::NameOnly, config.tagHighlightAttributes, config.tagHighlightErrors });
	UIEnable(ID_GOTO_MATCHTAG, m_source.HasMatchingTag());
	// Перекраска XML-редактора не должна менять активный режим документа.
	if((activeView == BODY || activeView == DESC) && m_doc && m_document_session.HasDocument())
		m_view.ActivateWnd(m_doc->m_body);
    if (!m_document_session.HasDocument()) {
        if (m_Speller) m_Speller->DetachDocument();
        PresentClosedDocument();
    }
	if(saveSettings)
		_Settings.Save();
}
void CMainFrame::ApplyConfChanges(bool applyDocumentStyles, bool saveSettings)
{
	ApplyScriptIconSize();
	const EditorView activeView = m_editor_view_state.Current();
	if (m_document_session.HasDocument() && activeView == DESC) {
		const bool showTree = _Settings.ShowTreeInDescription() && _Settings.ViewDocumentTree();
		m_splitter.SetSinglePaneMode(showTree ? SPLIT_PANE_NONE : SPLIT_PANE_RIGHT);
		UIEnable(ID_VIEW_TREE, _Settings.ShowTreeInDescription());
		UISetCheck(ID_VIEW_TREE, showTree);
		if (showTree && m_document_tree_open_generation != m_document_session.OpenGeneration())
			RebuildDocumentTree();
	}
	CWaitCursor hourglass;

	wchar_t restartMsg[MAX_LOAD_STRING + 1];
	FbeLoadString(_Module.GetResourceInstance(), IDS_SETTINGS_NEED_RESTART, restartMsg, MAX_LOAD_STRING);

	if (applyDocumentStyles && m_doc && m_document_session.HasDocument())
		m_doc->ApplyConfChanges();
	const SourceEditorConfig config = BuildSourceEditorConfig();
	m_source.ApplyConfiguration(config);
	m_source.UpdateTagHighlight({ config.tagHighlight, config.tagHighlightFullTag ? XmlTagHighlightMode::FullTag : XmlTagHighlightMode::NameOnly, config.tagHighlightAttributes, config.tagHighlightErrors });
	UIEnable(ID_GOTO_MATCHTAG, m_source.HasMatchingTag());

	// added by SeNS
	if (_Settings.GetUseSpellChecker() && m_document_session.HasDocument())
	{
		if (!m_Speller)
		{
			m_Speller = new CSpeller(U::GetProgDir()+L"Dict\\");
			m_Speller->SetEnabled(false);
		}
		if (m_doc && !m_Speller->Enabled())
		{
			m_Speller->SetFrame(m_hWnd);
			m_Speller->AttachDocument(m_doc->m_body.Document());
			m_Speller->SetEnabled(true);
		}
	}
	// don't use spellchecker
	else if (m_Speller && m_document_session.HasDocument()) m_Speller->SetEnabled(false);

	if (m_doc && m_document_session.HasDocument() && m_Speller && m_Speller->Enabled())
	{
		const CString custDictName = U::GetUserDataFile(_Settings.GetCustomDict(), m_doc->m_body.m_file_path);

		m_Speller->SetCustomDictionary(custDictName, _Settings.GetCustomDictCodepage());
		m_Speller->SetCheckRussianYoUsage(_Settings.GetCheckRussianYoUsage());
		m_Speller->SetHighlightMisspells(_Settings.GetHighlightMisspells());
	}

	// History can appear after Settings was opened (for example through a
	// reentrant document operation). Never rewrite text nodes in that case.
	if (m_doc && m_document_session.HasDocument() && _Settings.GetOldNBSPChar() != _Settings.GetNBSPChar() && HasNbspDisplayHistory())
	{
		const CString previousMarker = _Settings.GetOldNBSPChar();
		_Settings.SetNBSPChar(previousMarker);
		_Settings.AcknowledgeNBSPChange();
		_Settings.Save();
		MessageBox(FbeLoadRuntimeStringByKey(L"fbe.settings.editor.nbsp_history_changed", L"The NBSP display was not changed because the book has Undo or Redo history. Save and reopen the book before changing it; this clears the history."),
			FbeLoadRuntimeStringByKey(L"fbe.settings.validation.caption", L"Settings"), MB_OK | MB_ICONWARNING);
	}

	_Settings.AcknowledgeNBSPChange();
	if (m_doc && m_document_session.HasDocument()) {
		m_doc->m_body.InvalidateSoftHyphenGeometry();
		m_doc->m_body.QueueNbspMarkerRefresh();
	}
	if(saveSettings) { _Settings.SaveHotkeyGroups(); _Settings.Save(); _Settings.SaveWords(); }
	RebuildRuntimeHotkeys();
	if (!m_document_session.HasDocument()) {
		if (m_Speller) m_Speller->DetachDocument();
		PresentClosedDocument();
	}
	// Rebuilding source-editor styles must not replace the active visual editor.
	if((activeView == BODY || activeView == DESC) && m_doc && m_document_session.HasDocument())
		m_view.ActivateWnd(m_doc->m_body);



	if(_Settings.NeedRestart() && MessageBox(restartMsg, L"", MB_YESNO | MB_ICONINFORMATION) == IDYES)
	{
		return RestartProgram();
	}
}

void CMainFrame::ApplyEditorBackgroundChanges(bool saveSettings)
{
	// A background-only change is visual-editor CSS.  Avoid rebuilding
	// Scintilla styles, spell-check state and NBSP display for this path.
	if(m_doc && m_document_session.HasDocument())
		m_doc->ApplyConfChanges();
	if(saveSettings) _Settings.Save();
	if (!m_document_session.HasDocument()) PresentClosedDocument();
}

void CMainFrame::RestartProgram()
{
	const HWND frame = m_hWnd;
	const CString filename = U::GetModulePath(_Module.GetModuleInstance());
	CString arguments;
	if(m_doc && m_document_session.HasDocument())
		arguments.Format(L"\"%s\"", static_cast<LPCWSTR>(m_doc->GetOpenFileName()));
	BOOL handled = FALSE;
	OnClose(0, 0, 0, handled);
	if(!::IsWindow(frame))
		ShellExecute(0, L"open", filename, arguments, 0, SW_SHOW);
}

void CMainFrame::ReleaseScriptResources()
{
	// InitializeExtensionUi may be requested more than once.  Return the physical scripts
	// toolbar and its customization catalog to the resource baseline before the
	// next scan, otherwise every scan appends another copy of icon scripts.
	if(::IsWindow(m_ScriptsToolbar))
	{
		CImageList images = m_ScriptsToolbar.GetImageList();
		while(images && images.GetImageCount() > m_scriptsToolbarBaseImageCount)
			images.Remove(images.GetImageCount() - 1);
		const int defaultsIndex = m_aDefaultButtons.FindKey(m_ScriptsToolbar.m_hWnd);
		const int catalogIndex = m_aButtons.FindKey(m_ScriptsToolbar.m_hWnd);
		if(defaultsIndex >= 0 && catalogIndex >= 0)
		{
			TBBUTTONS defaults = m_aDefaultButtons.GetValueAt(defaultsIndex);
			while(m_ScriptsToolbar.GetButtonCount() > 0) m_ScriptsToolbar.DeleteButton(0);
			if(defaults.GetSize() > 0) m_ScriptsToolbar.AddButtons(defaults.GetSize(), defaults.GetData());
			m_aButtons.SetAt(m_ScriptsToolbar.m_hWnd, defaults);
			m_ScriptsToolbar.AutoSize();
		}
	}
	m_scripts.Menu().Clear();
	for(int index = m_BtnText.GetSize() - 1; index >= 0; --index)
	{
		const int command = m_BtnText.GetKeyAt(index);
		if(command >= ID_SCRIPT_BASE + 1 && command <= ID_SCRIPT_BASE + SCRIPT_COMMAND_COUNT)
			m_BtnText.RemoveAt(index);
	}

	for(size_t groupIndex = 0; groupIndex < _Settings.m_hotkey_groups.size(); ++groupIndex)
	{
		CHotkeysGroup& group = _Settings.m_hotkey_groups[groupIndex];
		if(group.m_reg_name != L"Scripts") continue;
		group.m_hotkeys.erase(std::remove_if(group.m_hotkeys.begin(), group.m_hotkeys.end(),
			[](const CHotkey& hotkey) { return hotkey.m_reg_name != L"LastScript"; }), group.m_hotkeys.end());
	}
}

void CMainFrame::InitScriptHotkey(ScriptDescriptor& script)
{
	if(script.commandId < 1 || script.commandId > SCRIPT_COMMAND_COUNT)
		return;
	const int commandId = ID_SCRIPT_BASE + script.commandId;
	std::vector<CHotkeysGroup>& hotkey_groups = _Settings.m_hotkey_groups;
	for(unsigned int i = 0; i < hotkey_groups.size(); ++i)
	{
		if(hotkey_groups.at(i).m_reg_name == L"Scripts")
		{
			// Script UID remains stable across a rename and has no machine path.
			const CString identity = L"script:" + script.uid;
			CHotkey ScriptsHotkey(identity,
				script.name,
				NULL,
				static_cast<WORD>(commandId),
				NULL,
				script.relativePath);
			ScriptsHotkey.m_displayPath = script.name;
			CString parent = script.parentId;
			while(!parent.IsEmpty()) {
				bool found = false;
				for(const auto& folder : m_scripts.Menu().Items())
					if(folder.isFolder && folder.id == parent) {
						ScriptsHotkey.m_displayPath = folder.name + L"/" + ScriptsHotkey.m_displayPath;
						parent = folder.parentId; found = true; break;
					}
				if(!found) break;
			}
			hotkey_groups.at(i).m_hotkeys.push_back(ScriptsHotkey);
		}
	}
}

void CMainFrame::RegisterPluginHotkey(CString guid, UINT cmd, CString name)
{
	if(cmd > 0xffffu)
		return;
	std::vector<CHotkeysGroup>& hotkey_groups = _Settings.m_hotkey_groups;
	for(unsigned int i = 0; i < hotkey_groups.size(); ++i)
	{
		if(hotkey_groups.at(i).m_reg_name == L"Plugins")
		{
			CHotkey PluginsHotkey(guid,
				name,
				NULL,
				static_cast<WORD>(cmd),
				NULL);
			hotkey_groups.at(i).m_hotkeys.push_back(PluginsHotkey);
		}
	}
}

void CMainFrame::RemoveLastUndo()
{
	// remove last undo operation
	IServiceProviderPtr serviceProvider = IServiceProviderPtr(m_doc->m_body.Document());
	CComPtr<IOleUndoManager> undoManager;
	CComPtr<IOleUndoUnit> undoUnit[10];
	CComPtr<IEnumOleUndoUnits> undoUnits;
	if (SUCCEEDED(serviceProvider->QueryService(SID_SOleUndoManager, IID_IOleUndoManager, (void **) &undoManager)))
	{
		undoManager->EnumUndoable(&undoUnits);
		if (undoUnits)
		{
			ULONG numUndos = 0;
			undoUnits->Next(10, &undoUnit[0], &numUndos);
			// delete whole stack
			undoManager->DiscardFrom(NULL);
			// restore all except previous
			if (numUndos)
				for (ULONG i=0; i<numUndos-1; i++)
					undoManager->Add(undoUnit[i]);
		}
	}
}

// added by SeNS: try to load incorrect XML directly to Scintilla
bool CMainFrame::LoadToScintilla(CString filename)
{
	bool result = false;
	bool isUTF8 = true;
	CString enc(L"utf-8");
	const bool wasClosed = !m_document_session.HasDocument();
	if (!wasClosed) ShowView(SOURCE);

	std::string src;
	std::ifstream load;
	load.open(filename);
	if (load.is_open())
	try
	{
		if (wasClosed) {
			m_document_session.NewDocument();
			FB::Doc::m_active_doc = m_doc;
			AttachDocument(m_doc);
			ShowView(SOURCE);
		}
		std::string line;
		bool firstLine = true;
		do
		{
			std::getline(load, line);
			if (load.bad() || (load.fail() && !load.eof())) return false;
			if (load.fail() && load.eof()) break;
			const size_t declarationStart = line.compare(0, 3, "\xEF\xBB\xBF") == 0 ? 3 : 0;
			if (firstLine && line.compare(declarationStart, 5, "<?xml") == 0 &&
				line.size() > declarationStart + 5 && isspace(static_cast<unsigned char>(line[declarationStart + 5])))
			{
				const size_t declarationEnd = line.find("?>", declarationStart + 5);
				if (declarationEnd != std::string::npos)
				{
					const std::string declaration = line.substr(declarationStart, declarationEnd + 2 - declarationStart);
					const CString wideDeclaration(CA2W(declaration.c_str(), 1251));
					const CString declared = SourceDocumentTransfer::ExtractXmlDeclarationEncoding(wideDeclaration);
					if (!declared.IsEmpty()) enc = declared;
					enc.MakeLower();
					isUTF8 = enc == L"utf-8" || enc == L"utf8";
					line.erase(0, declarationEnd + 2);
					if (line.empty()) { firstLine = false; continue; }
				}
			}
			firstLine = false;
			src += line;
			src += "\r\n";
		}
		while (!load.eof());
		load.close();

		// Finish conversions before clearing the existing buffer: allocation or
		// conversion failure must leave its contents and undo history intact.
		if (!isUTF8)
		{
			CA2W wide(src.c_str(), 1251);
			CW2A converted(wide, CP_UTF8);
			src.assign(static_cast<LPCSTR>(converted));
		}
		CheckError(FbeUndo::Inject(L"source-before-replace"));
		m_bad_filename = filename;
		m_doc->m_encoding = enc;
		m_source.SendMessage(SCI_CLEARALL);
		m_source.SendMessage(SCI_APPENDTEXT, static_cast<WPARAM>(src.size()), reinterpret_cast<LPARAM>(src.data()));
		m_source.SendMessage(SCI_EMPTYUNDOBUFFER);
		m_source.SendMessage(SCI_SETSAVEPOINT);

		m_bad_xml = true;

		result = true;
		SciGotoWrongTag();
	}
	catch(...) {};
	return result;
}

namespace {
class StatusBarScintillaTextReader : public Fb2SourceTextReader
{
public:
	explicit StatusBarScintillaTextReader(HWND source) : m_source(source) {}
	std::size_t Length() const { return static_cast<std::size_t>(::SendMessage(m_source, SCI_GETLENGTH, 0, 0)); }
	void Read(std::size_t position, std::size_t length, std::string& text) const
	{
		text.assign(length + 1, '\0');
		Sci_TextRangeFull range = {};
		range.chrg.cpMin = static_cast<sptr_t>(position);
		range.chrg.cpMax = static_cast<sptr_t>(position + length);
		range.lpstrText = &text[0];
		::SendMessage(m_source, SCI_GETTEXTRANGEFULL, 0, reinterpret_cast<LPARAM>(&range));
		text.resize(strlen(text.c_str()));
	}
private:
	HWND m_source;
};

CString CharacterInspectorText(unsigned int codePoint)
{
	CString text;
	text.Format(L"U+%04X  &#%u;", codePoint, codePoint);
	return text;
}

CString SourceBreadcrumb(HWND source, int caret)
{
	StatusBarScintillaTextReader reader(source);
	Fb2SourceStructuralContextResolver resolver;
	const Fb2SourceStructuralContext context = resolver.Resolve(reader, static_cast<std::size_t>(caret), 0);
	CString result;
	if(context.breadcrumbTruncated) result = L"…";
	for(std::vector<std::string>::const_iterator item = context.breadcrumb.begin(); item != context.breadcrumb.end(); ++item) {
		CA2W name(item->c_str(), CP_UTF8);
		result += L"/";
		result += static_cast<LPCWSTR>(name);
	}
	return result;
}

int SourceSelectionWordCount(HWND source, int start, int end)
{
	if(start >= end) return 0;
	std::vector<char> text(static_cast<std::size_t>(end - start) + 1, '\0');
	Sci_TextRangeFull range = {};
	range.chrg.cpMin = start; range.chrg.cpMax = end; range.lpstrText = &text[0];
	::SendMessage(source, SCI_GETTEXTRANGEFULL, 0, reinterpret_cast<LPARAM>(&range));
	const sptr_t length = static_cast<sptr_t>(strlen(text.data()));
	return FBEStatusBar::CountUtf8Words(std::string(text.data(), static_cast<std::size_t>(length)));
}
}

bool CMainFrame::CurrentOverwriteMode() const
{
	return m_editor_view_state.Current() == SOURCE ? m_last_sci_ovr :
		m_editor_view_state.Current() == BODY ? m_last_ie_ovr : false;
}

void CMainFrame::RefreshStatusMainPane()
{
	if (!m_status.IsWindow()) return;
    if (!m_document_session.HasDocument()) { m_status.SetPaneText(ID_DEFAULT_PANE, L""); return; }
	const bool profileStatus = StartupTrace::Enabled();
	const ULONGLONG started = profileStatus ? ::GetTickCount64() : 0;
	m_status.SetPaneText(ID_DEFAULT_PANE,
		m_status_state.EffectiveMainText(m_incsearch != 0, m_is_fail, m_is_str,FbeScripts::Status::Active(m_hWnd)));
	if (profileStatus) { ++g_idleProfile.statusUpdates; g_idleProfile.statusMilliseconds += ::GetTickCount64() - started; }
}

LRESULT CMainFrame::OnThemeChanged(UINT, WPARAM, LPARAM, BOOL&)
{
	const HANDLE imagePalette = CommandToolbarPalette();
	if(m_MenuBar.IsWindow())
	{
		const UINT dpi = UiMetrics::DpiForWindow(m_hWnd);
		const HINSTANCE module = ATL::_AtlBaseModule.GetModuleInstance();
		UpdateStandardSvgMenuIcons(m_MenuBar);
		UpdateFb2FileMenuIcons(m_MenuBar, module, dpi);
		RegisterCommandBarNativeMenuBitmaps(m_MenuBar, dpi, m_plugins, true);
	}
	if(m_CmdToolbar.IsWindow() && (ThemeManager::IsHighContrast() ||
		::GetPropW(m_CmdToolbar,L"FBE.Toolbar.DarkImages")!=imagePalette))
		RebuildCommandToolbarImages(UiMetrics::DpiForWindow(m_CmdToolbar));
	m_contextAttributeBars.ApplyTheme();
	ApplyMainRebarTheme(m_rebar);
	ApplyMainMenuRebarBandTheme(m_rebar, m_MenuBar);
	ApplyContextAttributeRebarBandTheme(m_rebar, m_contextAttributeBars);
	if(m_status.IsWindow())
	{
		ThemeManager::ApplyToWindow(m_status);
		::InvalidateRect(m_status, NULL, TRUE);
	}
	if(m_document_tree.IsWindow())
		ThemeManager::ApplyToWindow(m_document_tree);
	// Theme-only updates must not write to the editable BODY style or mark the
	// document modified; explicit editor settings remain unchanged.
	if(m_doc) {
		m_doc->ApplyThemeAppearance();
		m_doc->m_body.RefreshSearchHighlights();
		m_doc->m_body.RefreshSourceSearchPoint();
	}
	if(_Settings.GetXmlSrcColorPalette() == XML_SRC_COLOR_PALETTE_SYSTEM)
		ApplyXmlSourceEditorChanges(false);
	if(m_document_tree.IsWindow() && m_document_tree.m_tree.m_tree.IsWindow())
		m_document_tree.m_tree.m_tree.SetBkColor(ThemeManager::WindowColor());
	RedrawWindow(NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_FRAME);
	if (m_doc && !m_document_session.HasDocument()) PresentClosedDocument();
	return 0;
}

void CMainFrame::SetValidationStatus(FBEStatusBar::ValidationStatus status)
{
	if (m_status_state.Validation() == status) return;
	m_status_state.SetValidation(status);
	if (m_status.IsWindow()) m_status.SetPaneText(ID_PANE_VALIDATION, m_document_session.HasDocument() ? GetStatusValidationText() : L"");
	UpdateStatusBarLayout();
}

void CMainFrame::ResetValidationStatus()
{
	SetValidationStatus(FBEStatusBar::ValidationStatus::Unknown);
}

void CMainFrame::ResetStatusForDocument()
{
	m_status_state.ResetForDocument();
	RefreshStatusMainPane();
	UpdateStatusBar();
}

void CMainFrame::SetStatusContext(const CString& text)
{
	m_status_state.SetContext(text);
	RefreshStatusMainPane();
}

void CMainFrame::SetTransientStatus(const CString& text)
{
	m_status_state.SetTransient(text, ::GetTickCount());
	RefreshStatusMainPane();
}

CString CMainFrame::GetStatusValidationText() const
{
	const bool fbd = m_doc && m_doc->GetDocumentFileType() == FictionBookFileType::Fbd;
	const wchar_t* type = fbd ? L"FBD" : L"FB2";
	const FBEStatusBar::ValidationStatus validation = m_status_state.Validation();
	const wchar_t* state = validation == FBEStatusBar::ValidationStatus::Valid ? L"OK" :
		validation == FBEStatusBar::ValidationStatus::Invalid ? L"!" : L"?";
	CString text;
	text.Format(L"%s: %s", type, state);
	return text;
}

UINT CMainFrame::StatusPaneAt(POINT point) const
{
	const UINT panes[] = { ID_PANE_POSITION, ID_PANE_SELECTION, ID_PANE_CHAR, ID_PANE_ENCODING, ID_PANE_VALIDATION, ID_PANE_INS };
	for(size_t i = 0; i < sizeof(panes) / sizeof(panes[0]); ++i) {
		CRect rect;
		if(m_status.GetPaneRect(panes[i], &rect) && rect.PtInRect(point)) return panes[i];
	}
	return 0;
}

void CMainFrame::ToggleStatusPaneVisibility(UINT command)
{
	if(command < ID_STATUS_PANE_POSITION || command > ID_STATUS_PANE_INSERT_MODE) return;
	const FBEStatusBar::Pane pane = static_cast<FBEStatusBar::Pane>(command - ID_STATUS_PANE_POSITION);
	DWORD panes = FBEStatusBar::TogglePaneVisibility(_Settings.StatusBarPanes(), pane);
	_Settings.SetStatusBarPanes(panes, true);
	UpdateStatusBarLayout();
}

LRESULT CMainFrame::OnStatusPaneVisibility(WORD, WORD command, HWND, BOOL&)
{
	ToggleStatusPaneVisibility(command);
	return 0;
}

LRESULT CMainFrame::OnStatusBarClick(int, LPNMHDR hdr, BOOL& bHandled)
{
	if (!m_document_session.HasDocument()) return 0;
	if(hdr->hwndFrom != m_status) { bHandled = FALSE; return 0; }
	const UINT pane = StatusPaneAt(reinterpret_cast<LPNMMOUSE>(hdr)->pt);
	if(FBEStatusBar::ClickAction(pane == ID_PANE_VALIDATION ? FBEStatusBar::Validation : FBEStatusBar::Position) == FBEStatusBar::Validate)
		OnFileValidate(0, ID_FILE_VALIDATE, NULL, bHandled);
	return 0;
}

LRESULT CMainFrame::OnStatusBarDoubleClick(int, LPNMHDR hdr, BOOL& bHandled)
{
	if (!m_document_session.HasDocument()) return 0;
	if(hdr->hwndFrom != m_status) { bHandled = FALSE; return 0; }
	const UINT pane = StatusPaneAt(reinterpret_cast<LPNMMOUSE>(hdr)->pt);
	const FBEStatusBar::Action action = FBEStatusBar::DoubleClickAction(
		pane == ID_PANE_INS ? FBEStatusBar::InsertMode : pane == ID_PANE_CHAR ? FBEStatusBar::Character : FBEStatusBar::Position,
		m_editor_view_state.Current() == SOURCE, m_editor_view_state.Current() == BODY && m_doc != NULL);
	if(action == FBEStatusBar::ToggleSourceOverwrite) {
			m_source.SendMessage(SCI_SETOVERTYPE, !CurrentOverwriteMode());
			m_last_sci_ovr = m_source.SendMessage(SCI_GETOVERTYPE) != 0;
		UpdateStatusBar();
	} else if(action == FBEStatusBar::ToggleBodyOverwrite) {
		m_doc->m_body.ExecCommand(IDM_OVERWRITE);
		UpdateStatusBar();
	} else if(action == FBEStatusBar::CopyUnicodeReference) {
		CString text; m_status.GetPaneText(ID_PANE_CHAR, text);
		const std::wstring reference = FBEStatusBar::DecimalXmlReference(static_cast<LPCWSTR>(text));
		if(!reference.empty() && ::OpenClipboard(m_hWnd)) {
			const SIZE_T bytes = static_cast<SIZE_T>(reference.length() + 1) * sizeof(wchar_t);
			HGLOBAL memory = ::GlobalAlloc(GMEM_MOVEABLE, bytes);
			if(memory) {
				bool published = false;
				if(void* destination = ::GlobalLock(memory)) {
					memcpy(destination, reference.c_str(), bytes);
					::GlobalUnlock(memory);
					published = ::EmptyClipboard() && ::SetClipboardData(CF_UNICODETEXT, memory);
				}
				if(!published) ::GlobalFree(memory);
			}
			::CloseClipboard();
		}
	}
	return 0;
}

LRESULT CMainFrame::OnStatusBarRightClick(int, LPNMHDR hdr, BOOL& bHandled)
{
	if(hdr->hwndFrom != m_status) { bHandled = FALSE; return 0; }
	CMenu menu; menu.CreatePopupMenu();
	const UINT commands[] = { ID_STATUS_PANE_POSITION, ID_STATUS_PANE_SELECTION, ID_STATUS_PANE_CHARACTER, ID_STATUS_PANE_ENCODING, ID_STATUS_PANE_VALIDATION, ID_STATUS_PANE_INSERT_MODE };
	const UINT strings[] = { IDS_STATUS_PANE_POSITION, IDS_STATUS_PANE_SELECTION, IDS_STATUS_PANE_CHARACTER, IDS_STATUS_PANE_ENCODING, IDS_STATUS_PANE_VALIDATION, IDS_STATUS_PANE_INSERT_MODE };
	const DWORD panes = _Settings.StatusBarPanes();
	for(size_t i = 0; i < sizeof(commands) / sizeof(commands[0]); ++i) {
		wchar_t label[MAX_LOAD_STRING + 1] = {};
		FbeLoadString(_Module.GetResourceInstance(), strings[i], label, MAX_LOAD_STRING);
		menu.AppendMenu(MF_STRING | (panes & (1 << i) ? MF_CHECKED : MF_UNCHECKED), commands[i], label);
	}
	POINT point = reinterpret_cast<LPNMMOUSE>(hdr)->pt; m_status.ClientToScreen(&point);
	const UINT command = menu.TrackPopupMenu(TPM_RETURNCMD | TPM_RIGHTBUTTON, point.x, point.y, m_hWnd);
	ToggleStatusPaneVisibility(command);
	return 0;
}

void CMainFrame::UpdateStatusBarLayout()
{
	if (!m_status.IsWindow())
		return;
	CClientDC dc(m_status);
	HFONT font = m_status.GetFont();
	HFONT oldFont = font ? dc.SelectFont(font) : NULL;
	const int padding = MulDiv(12, m_current_dpi ? m_current_dpi : 96, 96);
	auto measure = [&](UINT pane) -> int {
		CString text;
		m_status.GetPaneText(pane, text);
		if (text.IsEmpty()) return 0;
		SIZE size = {};
		dc.GetTextExtent(text, text.GetLength(), &size);
		return size.cx + padding;
	};
	int widths[FBEStatusBar::PaneCount] = {
		measure(ID_PANE_POSITION), measure(ID_PANE_SELECTION), measure(ID_PANE_CHAR),
		measure(ID_PANE_ENCODING), measure(ID_PANE_VALIDATION), measure(ID_PANE_INS)
	};
	CRect rc;
	m_status.GetClientRect(&rc);
	const int defaultMinimum = MulDiv(120, m_current_dpi ? m_current_dpi : 96, 96);
	FBEStatusBar::ApplyPaneVisibility(_Settings.StatusBarPanes(), rc.Width() - defaultMinimum, widths);
	m_status.SetPaneWidth(ID_PANE_POSITION, widths[FBEStatusBar::Position]);
	m_status.SetPaneWidth(ID_PANE_SELECTION, widths[FBEStatusBar::Selection]);
	m_status.SetPaneWidth(ID_PANE_CHAR, widths[FBEStatusBar::Character]);
	m_status.SetPaneWidth(ID_PANE_ENCODING, widths[FBEStatusBar::Encoding]);
	m_status.SetPaneWidth(ID_PANE_VALIDATION, widths[FBEStatusBar::Validation]);
	m_status.SetPaneWidth(ID_PANE_INS, widths[FBEStatusBar::InsertMode]);
	if (oldFont) dc.SelectFont(oldFont);
}

void CMainFrame::UpdateStatusBar()
{
	if (!m_status.IsWindow())
		return;
    if (!m_document_session.HasDocument()) {
        const UINT panes[] = {ID_DEFAULT_PANE, ID_PANE_POSITION, ID_PANE_SELECTION, ID_PANE_CHAR,
            ID_PANE_ENCODING, ID_PANE_VALIDATION, ID_PANE_INS};
        for (const auto pane : panes) m_status.SetPaneText(pane, L"");
        UpdateStatusBarLayout();
        return;
    }
	const bool profileStatus = StartupTrace::Enabled();
	const ULONGLONG started = profileStatus ? ::GetTickCount64() : 0;
	CString position, selection, character, encoding;
	if (m_doc && !m_doc->m_encoding.IsEmpty())
		encoding = m_doc->m_encoding;
	if (m_editor_view_state.Current() == SOURCE)
	{
		// Translated status formats take int arguments.
		const auto documentLength = m_source.SendMessage(SCI_GETLENGTH);
		if (documentLength < 0 || documentLength >= INT_MAX) return;
		const int caret = static_cast<int>(m_source.SendMessage(SCI_GETCURRENTPOS));
		const int line = static_cast<int>(m_source.SendMessage(SCI_LINEFROMPOSITION, caret));
		const int lineStart = static_cast<int>(m_source.SendMessage(SCI_POSITIONFROMLINE, line));
		const int column = static_cast<int>(m_source.SendMessage(SCI_COUNTCHARACTERS, lineStart, caret));
		wchar_t positionFormat[MAX_LOAD_STRING + 1] = {};
		FbeLoadString(_Module.GetResourceInstance(), IDS_STATUS_POSITION, positionFormat, MAX_LOAD_STRING);
		position.Format(positionFormat, line + 1, static_cast<int>(m_source.SendMessage(SCI_GETLINECOUNT)), column + 1);
		SetStatusContext(SourceBreadcrumb(m_source.m_hWnd, caret));
		const int selectionStart = static_cast<int>(m_source.SendMessage(SCI_GETSELECTIONSTART));
		const int selectionEnd = static_cast<int>(m_source.SendMessage(SCI_GETSELECTIONEND));
		if (selectionStart != selectionEnd)
		{
			wchar_t selectionFormat[MAX_LOAD_STRING + 1] = {};
			FbeLoadString(_Module.GetResourceInstance(), IDS_STATUS_SELECTION, selectionFormat, MAX_LOAD_STRING);
			const int selectedChars = static_cast<int>(m_source.SendMessage(SCI_COUNTCHARACTERS, selectionStart, selectionEnd));
			const int startLine = static_cast<int>(m_source.SendMessage(SCI_LINEFROMPOSITION, selectionStart));
			const int endLine = static_cast<int>(m_source.SendMessage(SCI_LINEFROMPOSITION, selectionEnd));
			const bool endAtLineStart = selectionEnd == m_source.SendMessage(SCI_POSITIONFROMLINE, endLine);
			const int selectedLines = FBEStatusBar::SelectionLineCount(startLine, endLine, endAtLineStart);
			selection.Format(selectionFormat, selectedChars, SourceSelectionWordCount(m_source.m_hWnd, selectionStart, selectionEnd), selectedLines);
		}
		int inspectedPosition = selectionStart != selectionEnd ? selectionStart :
			(caret > 0 ? static_cast<int>(m_source.SendMessage(SCI_POSITIONBEFORE, caret)) : -1);
		if (inspectedPosition >= 0 && inspectedPosition < m_source.SendMessage(SCI_GETLENGTH))
		{
			char bytes[5] = {};
			for (int i = 0; i < 4; ++i) bytes[i] = static_cast<char>(m_source.SendMessage(SCI_GETCHARAT, inspectedPosition + i));
			const int byteCount = UTF8_CHAR_LEN(bytes[0]);
			if (byteCount > 0 && byteCount <= 4)
			{
				CA2W wide(bytes, CP_UTF8);
				unsigned int codePoint = 0;
				if (FBEStatusBar::FirstCodePoint(wide, ::lstrlenW(wide), codePoint)) character = CharacterInspectorText(codePoint);
			}
		}
	}
	else if (m_editor_view_state.Current() == BODY && m_doc && m_doc->m_body.Document())
	{
		try
		{
			MSHTML::IHTMLTxtRangePtr range(m_doc->m_body.Document()->selection->createRange());
			if (!range) throw _com_error(E_NOINTERFACE);
			MSHTML::IHTMLTxtRangePtr copy(range->duplicate());
			if (!copy) throw _com_error(E_NOINTERFACE);
			CString text;
			text.SetString(copy->text);
			if (!text.IsEmpty())
			{
				wchar_t selectionFormat[MAX_LOAD_STRING + 1] = {};
				FbeLoadString(_Module.GetResourceInstance(), IDS_STATUS_SELECTION, selectionFormat, MAX_LOAD_STRING);
				int words = 0, lines = 1; bool inWord = false;
				for (int i = 0; i < text.GetLength(); ++i) {
					const wchar_t c = text[i];
					const bool word = iswalnum(c) || c == L'_';
					if (word && !inWord) ++words;
					inWord = word;
					if (c == L'\n') ++lines;
				}
				selection.Format(selectionFormat, text.GetLength(), words, lines);
			}
			if (text.IsEmpty())
			{
				if (copy->moveStart(L"character", -1) < 0)
					text.SetString(copy->text);
			}
			unsigned int codePoint = 0;
			if (FBEStatusBar::FirstCodePoint(text, text.GetLength(), codePoint)) character = CharacterInspectorText(codePoint);
		}
		catch (const _com_error&) { character.Empty(); }
	}
	m_status.SetPaneText(ID_PANE_POSITION, position);
	m_status.SetPaneText(ID_PANE_SELECTION, selection);
	m_status.SetPaneText(ID_PANE_CHAR, character);
	m_status.SetPaneText(ID_PANE_ENCODING, encoding);
	m_status.SetPaneText(ID_PANE_VALIDATION, m_doc ? GetStatusValidationText() : L"");
	m_status.SetPaneText(ID_PANE_INS, CurrentOverwriteMode() ? strOVR : strINS);
	UpdateStatusBarLayout();
	if (profileStatus) { ++g_idleProfile.statusUpdates; g_idleProfile.statusMilliseconds += ::GetTickCount64() - started; }
}

void CMainFrame::DisplayCharCode()
{
	UpdateStatusBar();
}
