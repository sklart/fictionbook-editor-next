#include "stdafx.h"
#include "PluginManager.h"
#include "..\\RuntimeLocalization.h"
#include "..\\StartupTrace.h"
#include "..\\apputils.h"
#include "..\\utils\\utils.h"
#include "FBE.h"
#include "..\\..\\common\\RuntimeLocalizationCommon.h"

PluginManager::PluginManager() {}
PluginManager::~PluginManager() {
	for (std::map<CString, HMODULE>::iterator it = m_modules.begin(); it != m_modules.end(); ++it)
		if (it->second != NULL) ::FreeLibrary(it->second);
}
void PluginManager::Trace(const wchar_t* event, const CString& detail) const {
	if (!StartupTrace::Enabled()) return;
	CString message(event); if (!detail.IsEmpty()) { message += L"; "; message += detail; }
	StartupTrace::Event(L"plugin", L"P200", message);
}
void PluginManager::DiscoverBundledPlugins() {
	const CString manifest = U::GetProgDirFile(L"Plugins\\plugins.json");
	m_plugins = FbeConversion::ReadPluginCatalog(manifest.GetString(),
		[this](const wchar_t* event, const CString& detail) { Trace(event, detail); });
}
const PluginDescriptor* PluginManager::FindPlugin(const CLSID& clsid) const {
	for (size_t i = 0; i < m_plugins.size(); ++i) if (::InlineIsEqualGUID(m_plugins[i].clsid, clsid)) return &m_plugins[i];
	return NULL;
}
HRESULT PluginManager::CreateInstance(const CLSID& clsid, IUnknownPtr& instance) {
	const PluginDescriptor* plugin = FindPlugin(clsid);
	if (plugin == NULL) { Trace(L"plugin-skipped", L"unknown-clsid"); return REGDB_E_CLASSNOTREG; }
	HMODULE module = NULL; std::map<CString, HMODULE>::iterator cached = m_modules.find(plugin->modulePath);
	if (cached != m_modules.end()) module = cached->second;
	else {
		module = ::LoadLibraryEx(plugin->modulePath, NULL, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
		if (module == NULL && ::GetLastError() == ERROR_INVALID_PARAMETER) module = ::LoadLibraryEx(plugin->modulePath, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
		if (module == NULL) return HRESULT_FROM_WIN32(::GetLastError());
		m_modules[plugin->modulePath] = module; Trace(L"module-loaded", plugin->module);
	}
	typedef HRESULT (STDAPICALLTYPE* GetClassObject)(REFCLSID, REFIID, LPVOID*);
	GetClassObject getClassObject = reinterpret_cast<GetClassObject>(::GetProcAddress(module, "DllGetClassObject"));
	if (getClassObject == NULL) return E_NOINTERFACE;
	CComPtr<IClassFactory> factory; HRESULT result = getClassObject(clsid, IID_IClassFactory, reinterpret_cast<void**>(&factory));
	if (FAILED(result)) return result;
	Trace(L"class-factory-created", plugin->id);
	IUnknown* raw = NULL; result = factory->CreateInstance(NULL, IID_IUnknown, reinterpret_cast<void**>(&raw));
	if (SUCCEEDED(result)) { instance.Attach(raw); Trace(L"instance-created", plugin->id); }
	return result;
}
HRESULT PluginManager::NegotiateApi(const CLSID& clsid, IUnknown* instance) {
	const PluginDescriptor* plugin = FindPlugin(clsid); if (plugin == NULL || instance == NULL) return E_INVALIDARG;
	CComPtr<IFBEPluginInfo2> info; HRESULT hr = instance->QueryInterface(IID_IFBEPluginInfo2, reinterpret_cast<void**>(&info));
	if (FAILED(hr)) { Trace(hr == E_NOINTERFACE ? L"plugin-interface-missing" : L"plugin-interface-query-failed", plugin->id); return hr; }
	CComBSTR pluginId; ULONG apiVersion = 0; hr = info->GetPluginId(&pluginId); if (SUCCEEDED(hr)) hr = info->GetApiVersion(&apiVersion);
	if (FAILED(hr) || pluginId == NULL || plugin->id.Compare(static_cast<LPCWSTR>(pluginId)) != 0 || apiVersion != 2) { Trace(L"plugin-info-mismatch", plugin->id); return E_ACCESSDENIED; }
	if (plugin->type == L"Export") { CComPtr<IFBEExportPlugin2> api; hr = instance->QueryInterface(IID_IFBEExportPlugin2, reinterpret_cast<void**>(&api)); }
	else { CComPtr<IFBEImportPlugin2> api; hr = instance->QueryInterface(IID_IFBEImportPlugin2, reinterpret_cast<void**>(&api)); }
	if (FAILED(hr)) { Trace(hr == E_NOINTERFACE ? L"plugin-interface-missing" : L"plugin-interface-query-failed", plugin->id); return hr; }
	Trace(L"plugin-api-v2-detected", plugin->id); return S_OK;
}
