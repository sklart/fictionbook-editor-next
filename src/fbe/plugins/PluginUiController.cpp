#include "stdafx.h"
#include "..\resource.h"
#include "PluginUiController.h"
#include "../../common/ModernFileDialog.h"

thread_local PluginNoticeIcons* PluginNoticeIcons::s_active = nullptr;

PluginNoticeIcons::PluginNoticeIcons(HWND owner, const PluginDescriptor* plugin) : m_owner(owner), m_plugin(plugin)
{
	if(!plugin) return;
	m_hook = ::SetWindowsHookExW(WH_CBT, Activate, nullptr, ::GetCurrentThreadId());
	if(m_hook) {
		m_previous = s_active;
		s_active = this;
	}
}

PluginNoticeIcons::~PluginNoticeIcons()
{
	if(m_hook) {
		s_active = m_previous;
		::UnhookWindowsHookEx(m_hook);
	}
}

HICON PluginNoticeIcons::Load(const void* plugin, int size)
{
	return PluginUiController::LoadMenuIcon(*static_cast<const PluginDescriptor*>(plugin), size, size);
}

LRESULT CALLBACK PluginNoticeIcons::Activate(int code, WPARAM wParam, LPARAM lParam)
{
	const LRESULT next = ::CallNextHookEx(nullptr, code, wParam, lParam);
	auto* scope = s_active;
	if(next || !scope || code != HCBT_ACTIVATE) return next;
	const HWND window = reinterpret_cast<HWND>(wParam);
	const HWND owner = ::GetWindow(window, GW_OWNER);
	if(window == scope->m_owner || (owner && ::GetAncestor(window, GA_ROOTOWNER) != scope->m_owner) ||
		window == ModernFileDialog::DialogWindowOnThread()) return next;
	wchar_t className[32] = {};
	::GetClassNameW(window, className, _countof(className));
	if(wcscmp(className, L"#32770") != 0 && wcscmp(className, L"FBEThemedMessageDialog") != 0) return next;
	try {
		auto icons = std::make_unique<FbeWin32::WindowIcons>();
		if(icons->Attach(window, scope->m_plugin, Load))
			scope->m_windows.push_back(std::move(icons));
	} catch(...) {
		// Optional caption artwork must never interrupt the plugin's dialog.
	}
	return next;
}

void PluginUiController::Initialize(HMENU importMenu, HMENU exportMenu,
	const std::function<CString(const PluginDescriptor&)>& menuText,
	const std::function<void(const PluginDescriptor&, UINT, const CString&)>& registerHotkey,
	const std::function<void(const PluginDescriptor&, UINT)>& addMenuIcon)
{
	// Bundled commands belong to the frame, even when script discovery runs
	// again. Preserve the catalogue used by the existing menu command IDs.
	if(m_manager.GetPlugins().empty()) m_manager.DiscoverBundledPlugins();
	InitializeType(importMenu, L"Import", ID_IMPORT_BASE, m_importPlugins, menuText, registerHotkey, addMenuIcon);
	InitializeType(exportMenu, L"Export", ID_EXPORT_BASE, m_exportPlugins, menuText, registerHotkey, addMenuIcon);
}

void PluginUiController::InitializeType(HMENU menu, const TCHAR* type, UINT commandBase, CSimpleArray<CLSID>& list,
	const std::function<CString(const PluginDescriptor&)>& menuText,
	const std::function<void(const PluginDescriptor&, UINT, const CString&)>& registerHotkey,
	const std::function<void(const PluginDescriptor&, UINT)>& addMenuIcon)
{
	if(menu == NULL || list.GetSize() > 0) return;
	const int capacity = static_cast<int>((commandBase == ID_IMPORT_BASE ? ID_PLUGIN_IMPORT_LAST : ID_PLUGIN_EXPORT_LAST) - commandBase + 1);
	const std::vector<PluginDescriptor>& plugins = m_manager.GetPlugins();
	for(size_t index = 0; index < plugins.size() && list.GetSize() < capacity; ++index)
	{
		const PluginDescriptor& plugin = plugins[index]; if(plugin.type != type) continue;
		const UINT command = commandBase + list.GetSize(); const CString caption = menuText(plugin);
		list.Add(plugin.clsid); ::AppendMenu(menu, MF_STRING, command, caption); registerHotkey(plugin, command, caption);
		addMenuIcon(plugin, command);
	}
	if(list.GetSize() > 0) ::RemoveMenu(menu, 0, MF_BYPOSITION);
}

HICON PluginUiController::LoadMenuIcon(const PluginDescriptor& plugin, int width, int height)
{
	CString path(plugin.icon);
	if(path.IsEmpty()) return NULL;

	int index = 0;
	const int comma = path.ReverseFind(L',');
	if(comma > 0)
	{
		if(_stscanf(static_cast<LPCTSTR>(path) + comma, L",%d", &index) != 1) index = 0;
		path.Truncate(comma);
	}
	if(path.CompareNoCase(plugin.module) == 0)
	{
		path = plugin.modulePath;
		if(index < 0 && index >= -65535)
		{
			// A data-file mapping loads artwork without activating the plugin.
			HMODULE module = ::LoadLibraryExW(path, NULL, LOAD_LIBRARY_AS_DATAFILE);
			if(!module) return NULL;
			HICON icon = static_cast<HICON>(::LoadImageW(module, MAKEINTRESOURCEW(-index),
				IMAGE_ICON, width, height, LR_DEFAULTCOLOR));
			::FreeLibrary(module);
			return icon;
		}
	}
	HICON icon = NULL;
	::ExtractIconExW(path, index, NULL, &icon, 1);
	return icon;
}

HICON PluginUiController::LoadMenuIcon(UINT command, int size) const
{
	const PluginDescriptor* plugin = NULL;
	if(command >= ID_IMPORT_BASE && command - ID_IMPORT_BASE < static_cast<UINT>(m_importPlugins.GetSize()))
		plugin = m_manager.FindPlugin(m_importPlugins[command - ID_IMPORT_BASE]);
	else if(command >= ID_EXPORT_BASE && command - ID_EXPORT_BASE < static_cast<UINT>(m_exportPlugins.GetSize()))
		plugin = m_manager.FindPlugin(m_exportPlugins[command - ID_EXPORT_BASE]);
	return plugin ? LoadMenuIcon(*plugin, size, size) : NULL;
}
