#pragma once

#include <algorithm>
#include <vector>
#include <atlstr.h>
#include <windows.h>
#include "SettingsOpenTrace.h"

namespace EditorFontFamilies
{
inline thread_local std::vector<CString> installedFamilies;

inline void Invalidate()
{
	installedFamilies.clear();
	SettingsOpenTrace::Detail(L"settings.fonts.cache", L"settings_font_cache=invalidated");
}

inline int CALLBACK Collect(const ENUMLOGFONTEXW* font, const NEWTEXTMETRICEXW*, DWORD, LPARAM context)
{
	const CString name(font->elfLogFont.lfFaceName);
	if(name.IsEmpty() || name[0] == L'@') return TRUE;
	auto& names = *reinterpret_cast<std::vector<CString>*>(context);
	if(std::find_if(names.begin(), names.end(), [&](const CString& existing) {
		return existing.CompareNoCase(name) == 0;
	}) == names.end()) names.push_back(name);
	return TRUE;
}

inline void Fill(CComboBox& combo, const CString& selected)
{
	const auto less = [](const CString& left, const CString& right) { return left.CompareNoCase(right) < 0; };
	SettingsOpenTrace::Stage fill(L"settings.fonts.fill");
	SettingsOpenTrace::Detail(L"settings.fonts.cache", installedFamilies.empty() ? L"settings_font_cache=miss" : L"settings_font_cache=hit");
	if(installedFamilies.empty())
	{
		SettingsOpenTrace::Stage enumerate(L"settings.fonts.enumerate");
		const HWND window = combo;
		HDC display = ::GetDC(window);
		if(display != NULL)
		{
			LOGFONTW font = {};
			font.lfCharSet = DEFAULT_CHARSET;
			::EnumFontFamiliesExW(display, &font, reinterpret_cast<FONTENUMPROCW>(&Collect),
				reinterpret_cast<LPARAM>(&installedFamilies), 0);
			::ReleaseDC(window, display);
			std::sort(installedFamilies.begin(), installedFamilies.end(), less);
		}
	}
	SettingsOpenTrace::Count(L"settings.fonts.count", installedFamilies.size());
	auto names = installedFamilies;
	const auto match = std::lower_bound(names.begin(), names.end(), selected, less);
	if(!selected.IsEmpty() && (match == names.end() || match->CompareNoCase(selected) != 0)) names.insert(match, selected);
	combo.ResetContent();
	int selection = CB_ERR;
	for(const CString& name : names)
	{
		const int index = combo.AddString(name);
		if(name.CompareNoCase(selected) == 0) selection = index;
	}
	if(selection != CB_ERR) combo.SetCurSel(selection);
}
}
