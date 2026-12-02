#pragma once

#include "PluginManager.h"
#include "../../common/win32/WindowIcons.h"
#include <functional>
#include <memory>

class PluginNoticeIcons
{
public:
	PluginNoticeIcons(HWND owner, const PluginDescriptor* plugin);
	~PluginNoticeIcons();
	PluginNoticeIcons(const PluginNoticeIcons&) = delete;
	PluginNoticeIcons& operator=(const PluginNoticeIcons&) = delete;

private:
	static thread_local PluginNoticeIcons* s_active;
	static LRESULT CALLBACK Activate(int code, WPARAM wParam, LPARAM lParam);
	static HICON Load(const void* plugin, int size);
	HWND m_owner;
	const PluginDescriptor* m_plugin;
	HHOOK m_hook = nullptr;
	PluginNoticeIcons* m_previous = nullptr;
	std::vector<std::unique_ptr<FbeWin32::WindowIcons>> m_windows;
};

class PluginUiController
{
public:
	PluginManager& Manager() { return m_manager; }
	const PluginManager& Manager() const { return m_manager; }
	CSimpleArray<CLSID>& ImportPlugins() { return m_importPlugins; }
	CSimpleArray<CLSID>& ExportPlugins() { return m_exportPlugins; }
	const CSimpleArray<CLSID>& ImportPlugins() const { return m_importPlugins; }
	const CSimpleArray<CLSID>& ExportPlugins() const { return m_exportPlugins; }
	void SetLastCommand(UINT command) { m_lastCommand = command; }
	UINT LastCommand() const { return m_lastCommand; }
	// The caller owns the returned icon.
	static HICON LoadMenuIcon(const PluginDescriptor& plugin, int width, int height);
	HICON LoadMenuIcon(UINT command, int size) const;
	void Initialize(HMENU importMenu, HMENU exportMenu,
		const std::function<CString(const PluginDescriptor&)>& menuText,
		const std::function<void(const PluginDescriptor&, UINT, const CString&)>& registerHotkey,
		const std::function<void(const PluginDescriptor&, UINT)>& addMenuIcon);

private:
	PluginManager m_manager;
	CSimpleArray<CLSID> m_importPlugins;
	CSimpleArray<CLSID> m_exportPlugins;
	UINT m_lastCommand = 0;
	void InitializeType(HMENU menu, const TCHAR* type, UINT commandBase, CSimpleArray<CLSID>& list,
		const std::function<CString(const PluginDescriptor&)>& menuText,
		const std::function<void(const PluginDescriptor&, UINT, const CString&)>& registerHotkey,
		const std::function<void(const PluginDescriptor&, UINT)>& addMenuIcon);
};
