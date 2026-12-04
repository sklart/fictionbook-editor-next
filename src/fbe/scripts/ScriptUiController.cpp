#include "stdafx.h"
#include "ScriptUiController.h"
#include "ScriptCatalog.h"
#include "ScriptRegistry.h"
#include "ScriptExecutionContext.h"
#include "../toolbars/PortableToolbarLayout.h"
#include "..\resource.h"
#include "../StartupTrace.h"

namespace FbeScripts
{
namespace
{
void ResolveVisualPathParts(const ScriptDescriptor& descriptor, CString& directory, CString& baseName)
{
	CString path = descriptor.path;
	while(!path.IsEmpty() && (path[path.GetLength() - 1] == L'\\' || path[path.GetLength() - 1] == L'/')) path.Delete(path.GetLength() - 1);
	const int slash = path.ReverseFind(L'\\');
	directory = slash >= 0 ? path.Left(slash + 1) : CString();
	baseName = slash >= 0 ? path.Mid(slash + 1) : path;
	if(!descriptor.isFolder && baseName.GetLength() >= 3) baseName.Delete(baseName.GetLength() - 3, 3);
}
}

UiController::UiController(UINT folderCommandBase, UINT folderCommandCount)
	: m_menu(folderCommandBase, folderCommandCount), m_registryLoaded(false), m_initializeCount(0), m_discoveryCount(0) {}

void UiController::DescribeAssignment(PortableToolbarItem& item) const
{
	const ScriptIdentity* identity = m_registry.FindByUid(item.scriptUid);
	if(identity == NULL) return;
	item.relativePath = identity->relativePath;
	if(!identity->name.IsEmpty()) item.scriptName = identity->name;
}

void UiController::SetLastScript(const ScriptDescriptor& script)
{
	m_lastUid = script.uid;
}

CString UiController::FindScriptUid(const CString& path, const CString& scriptsRoot)
{
	const CString absolute = AbsoluteScriptPath(path);
	for (const auto& script : m_menu.Items())
		if (!script.isFolder && AbsoluteScriptPath(script.path).CompareNoCase(absolute) == 0) return script.uid;
	CString root = AbsoluteScriptPath(scriptsRoot); root.TrimRight(L"\\"); root += L"\\";
	if (absolute.Left(root.GetLength()).CompareNoCase(root) != 0) return CString();
	CString relative = absolute.Mid(root.GetLength()); relative.Replace(L'\\', L'/'); relative.MakeLower();
	if (!m_registryLoaded) { if (!m_registry.Load()) return CString(); m_registryLoaded = true; }
	const ScriptIdentity* identity = m_registry.FindByPath(relative);
	return identity ? identity->uid : CString();
}

const ScriptDescriptor* UiController::LastScript() const
{
	for(int index = 0; index < m_menu.Count(); ++index)
	{
		const ScriptDescriptor& script = m_menu.Item(index);
		if(!script.isFolder && script.uid == m_lastUid)
			return &script;
	}
	return NULL;
}

bool UiController::Initialize(const CString& folder, const CString& persistedCommandIds, CString& updatedCommandIds,
	HMENU scriptsMenu, const CString& noScriptsText, int menuBitmapSize,
	const std::function<bool(const CString&)>& isRunnable,
	const std::function<void(const ScriptDescriptor&, const VisualResource&, UINT)>& addVisual,
	const std::function<void(ScriptDescriptor&)>& registerHotkey)
{
	if(scriptsMenu == NULL) return false;
	++m_initializeCount;
	// Keep the UID across discovery; LastScript() resolves it against the new catalog.
	m_menu.Clear();
	if(!m_registryLoaded)
	{
		if(!m_registry.Load()) return false;
		m_registryLoaded = true;
	}
	Catalog catalog; ++m_discoveryCount; if(!catalog.Discover(folder, L"*.js", &m_registry)) return false;
	StartupTrace::Event(L"plugin", L"P110", L"script catalog discovered");
	const std::vector<ScriptDescriptor>& candidates = catalog.Items();
	const bool trace = StartupTrace::Enabled();
	VisualResources visuals;
	ULONGLONG validationMs = 0, visualsMs = 0;
	size_t accepted = 0;
	for(size_t index = 0; index < candidates.size(); ++index)
	{
		const ScriptDescriptor& candidate = candidates[index];
		const ULONGLONG started = trace ? ::GetTickCount64() : 0;
		const bool runnable = candidate.isFolder || isRunnable(candidate.path);
		const ULONGLONG validated = trace ? ::GetTickCount64() : 0;
		validationMs += validated - started;
		if(!runnable) continue;
		CString directory, picture;
		ResolveVisualPathParts(candidate, directory, picture);
		VisualResource visual = visuals.Load(directory, picture, candidate.isFolder, menuBitmapSize);
		m_menu.Add(candidate, std::move(visual));
		if(trace) visualsMs += ::GetTickCount64() - validated;
		++accepted;
	}
	if(trace) {
		CString timing;
		timing.Format(L"script-candidates=%Iu; script-accepted=%Iu; script-validation-ms=%I64u; script-visuals-ms=%I64u",
			candidates.size(), accepted, validationMs, visualsMs);
		StartupTrace::Event(L"plugin", L"P113", timing);
	}
	const bool changed = m_menu.AssignCommandIds(ScriptCommandCount, persistedCommandIds, updatedCommandIds);
	while(::GetMenuItemCount(scriptsMenu) > 0) {
		// RemoveMenu detaches a popup without freeing its descendants.
		const HMENU previousPopup = ::GetSubMenu(scriptsMenu, 0);
		if(!::RemoveMenu(scriptsMenu, 0, MF_BYPOSITION)) break;
		if(previousPopup) ::DestroyMenu(previousPopup);
	}
	if(m_menu.Count())
	{
		m_menu.Build(scriptsMenu, [](ScriptDescriptor&) {}, addVisual);
		for(int index = 0; index < m_menu.Count(); ++index) if(!m_menu.Item(index).isFolder) registerHotkey(m_menu.Item(index));
	}
	else ::AppendMenu(scriptsMenu, MF_STRING | MF_DISABLED | MF_GRAYED, IDCANCEL, noScriptsText);
	return changed;
}
}
