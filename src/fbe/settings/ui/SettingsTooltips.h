#pragma once

#include <atlctrls.h>
#include <map>
#include "..\\..\\RuntimeLocalization.h"
#include "..\\..\\UiMetrics.h"

class CSettingsTooltips
{
public:
	void Initialize(HWND owner, DWORD style = 0)
	{
		m_owner = owner;
		m_tipDpi = 0;
		RECT tipBounds = {};
		m_tooltips.Create(owner, tipBounds, NULL, WS_POPUP | TTS_ALWAYSTIP | style);
		ATLASSERT(m_tooltips.IsWindow());
		m_tooltips.Activate(TRUE);
		m_tooltips.SetDelayTime(TTDT_INITIAL, 500);
		RefreshDpiMetrics();
		const BOOL tracking = ::SetWindowSubclass(owner, OwnerSubclassProc, 0, reinterpret_cast<DWORD_PTR>(this));
		ATLASSERT(tracking);
		(void)tracking;
	}

	void Add(HWND control, LPCWSTR key, LPCWSTR fallback)
	{
		if(control != NULL)
		{
			CString& text = m_texts[control];
			text = FbeLoadRuntimeStringByKey(key, fallback);
			CToolInfo toolInfo(TTF_SUBCLASS, control, 0, NULL, text.GetBuffer());
			m_tooltips.AddTool(&toolInfo);
		}
	}

	void SetAutoPopDelay(int milliseconds)
	{
		m_tooltips.SetDelayTime(TTDT_AUTOPOP, milliseconds);
	}

	void Activate(bool active)
	{
		if (!active) m_tooltips.Pop();
		m_tooltips.Activate(active ? TRUE : FALSE);
	}

	void UpdateText(HWND control, const CString& text)
	{
		if(control != NULL && m_tooltips.IsWindow())
		{
			m_texts[control] = text;
			m_tooltips.UpdateTipText(m_texts[control].GetString(), control);
		}
	}

	CString RegisteredText(HWND control) const
	{
		if(!control || !m_tooltips.IsWindow()) return CString();
		wchar_t text[1024] = {};
		m_tooltips.GetText(text, control);
		return CString(text);
	}

	CString TextAtOwnerPoint(POINT point) const
	{
		if(!m_owner || !m_tooltips.IsWindow()) return CString();
		TTHITTESTINFOW hit = {}; hit.hwnd = m_owner; hit.pt = point; hit.ti.cbSize = sizeof(hit.ti);
		if(!::SendMessageW(m_tooltips, TTM_HITTESTW, 0, reinterpret_cast<LPARAM>(&hit))) return CString();
		wchar_t text[1024] = {};
		m_tooltips.GetText(text, m_owner, hit.ti.uId);
		return CString(text);
	}

	// Disabled child windows do not reliably receive mouse messages. Register
	// the child's client rectangle on its enabled page instead, so the tooltip
	// control subclasses the page and receives the parent's mouse stream.
	UINT_PTR AddDisabledControlArea(HWND control, LPCWSTR key, LPCWSTR fallback)
	{
		if(control == NULL || m_owner == NULL)
			return 0;
		RECT rect = {};
		::GetWindowRect(control, &rect);
		::MapWindowPoints(NULL, m_owner, reinterpret_cast<LPPOINT>(&rect), 2);
		const UINT_PTR id = m_nextRectangleToolId++;
		CString& text = m_rectangleTexts[id];
		text = FbeLoadRuntimeStringByKey(key, fallback);
		CToolInfo toolInfo(TTF_SUBCLASS, m_owner, id, &rect, text.GetBuffer());
		if(m_tooltips.AddTool(&toolInfo))
		{
			const BOOL tracking = ::SetWindowSubclass(control, DisabledAreaSubclassProc, id, reinterpret_cast<DWORD_PTR>(this));
			ATLASSERT(tracking);
			(void)tracking;
			return id;
		}
		return 0;
	}

	void UpdateDisabledControlText(UINT_PTR id, const CString& text)
	{
		const auto found = m_rectangleTexts.find(id);
		if(found == m_rectangleTexts.end() || !m_tooltips.IsWindow()) return;
		found->second = text;
		m_tooltips.UpdateTipText(found->second.GetString(), m_owner, id);
	}

private:
	static LRESULT CALLBACK OwnerSubclassProc(HWND owner, UINT message, WPARAM wParam, LPARAM lParam,
		UINT_PTR subclassId, DWORD_PTR reference)
	{
		CSettingsTooltips* self = reinterpret_cast<CSettingsTooltips*>(reference);
		// The project's Windows 7 SDK target does not declare this newer child-window message.
		constexpr UINT dpiChangedAfterParent = 0x02E3;
		if(message == WM_WINDOWPOSCHANGED || message == WM_DPICHANGED || message == dpiChangedAfterParent)
			self->RefreshDpiMetrics();
		else if(message == WM_NCDESTROY)
		{
			::RemoveWindowSubclass(owner, OwnerSubclassProc, subclassId);
			self->m_owner = NULL;
		}
		return ::DefSubclassProc(owner, message, wParam, lParam);
	}

	void RefreshDpiMetrics()
	{
		if(!m_tooltips.IsWindow() || !::IsWindow(m_owner)) return;
		const UINT dpi = UiMetrics::DpiForWindow(m_owner);
		if(dpi == m_tipDpi) return;
		m_tipDpi = dpi;
		m_tooltips.SetMaxTipWidth(UiMetrics::ScaleForDpi(400, dpi));
	}

	static LRESULT CALLBACK DisabledAreaSubclassProc(HWND control, UINT message, WPARAM wParam, LPARAM lParam,
		UINT_PTR toolId, DWORD_PTR reference)
	{
		CSettingsTooltips* self = reinterpret_cast<CSettingsTooltips*>(reference);
		if(message == WM_WINDOWPOSCHANGED)
			self->RefreshDisabledControlArea(control, toolId);
		else if(message == WM_NCDESTROY)
		{
			::RemoveWindowSubclass(control, DisabledAreaSubclassProc, toolId);
			if(self->m_tooltips.IsWindow()) self->m_tooltips.DelTool(self->m_owner, toolId);
			self->m_rectangleTexts.erase(toolId);
		}
		return ::DefSubclassProc(control, message, wParam, lParam);
	}

	void RefreshDisabledControlArea(HWND control, UINT_PTR toolId)
	{
		if(!m_tooltips.IsWindow() || !::IsWindow(m_owner)) return;
		RECT rect = {};
		// Hidden controls must not leave an active tooltip rectangle on the page.
		// WS_VISIBLE is checked locally because the page itself may be hidden.
		if((::GetWindowLongPtrW(control, GWL_STYLE) & WS_VISIBLE) != 0) {
			if(!::GetWindowRect(control, &rect)) return;
			::MapWindowPoints(NULL, m_owner, reinterpret_cast<LPPOINT>(&rect), 2);
		}
		m_tooltips.SetToolRect(m_owner, toolId, &rect);
	}

	HWND m_owner = NULL;
	UINT m_tipDpi = 0;
	UINT_PTR m_nextRectangleToolId = 1;
	CToolTipCtrl m_tooltips;
	std::map<HWND, CString> m_texts;
	std::map<UINT_PTR, CString> m_rectangleTexts;
};
