#pragma once

#include "../ProfileTransfer.h"

class CProfileTransferDialog : public CDialogImpl<CProfileTransferDialog>
{
    const CString m_title;
    const CString m_description;
    FbeProfile::Selection m_available;
    CListViewCtrl m_components;

public:
    enum { IDD = IDD_PROFILE_TRANSFER };
    FbeProfile::Selection selected;

    CProfileTransferDialog(const CString& title, const CString& description, FbeProfile::Selection available)
        : m_title(title), m_description(description), m_available(available) {}

    BEGIN_MSG_MAP(CProfileTransferDialog)
        MESSAGE_HANDLER(WM_INITDIALOG, OnInit)
        COMMAND_ID_HANDLER(IDOK, OnOK)
        COMMAND_ID_HANDLER(IDCANCEL, OnCancel)
    END_MSG_MAP()

    LRESULT OnInit(UINT, WPARAM, LPARAM, BOOL&)
    {
        CenterWindow(GetParent());
        SetWindowText(m_title);
        SetDlgItemText(IDC_PROFILE_DESCRIPTION, m_description);
        SetDlgItemText(IDOK, FbeLoadRuntimeStringByKey(L"fbe.profile.ok", L"Continue"));
        SetDlgItemText(IDCANCEL, FbeLoadRuntimeStringByKey(L"fbe.profile.cancel", L"Cancel"));
        m_components.Attach(GetDlgItem(IDC_PROFILE_COMPONENTS));
        m_components.SetExtendedListViewStyle(LVS_EX_CHECKBOXES | LVS_EX_FULLROWSELECT);
        CRect rectangle;
        m_components.GetClientRect(&rectangle);
        m_components.InsertColumn(0, L"", LVCFMT_LEFT, rectangle.Width() - ::GetSystemMetrics(SM_CXVSCROLL));
        const wchar_t* names[] = {L"general", L"appearance", L"toolbars", L"hotkeys", L"scripts",
            L"script_identity", L"dictionaries", L"search_history", L"recent_documents", L"plugins"};
        const wchar_t* fallback[] = {L"General editor settings", L"Appearance and themes", L"Toolbars and layout",
            L"Hotkeys", L"Scripts, icons and HTML dialogs", L"Script cards and identities", L"User dictionaries",
            L"Search and replace history", L"Recent documents", L"Plugin preferences"};
        static_assert(_countof(names) == _countof(fallback) &&
            _countof(names) == static_cast<size_t>(FbeProfile::Component::Invalid));
        for (size_t i = 0; i < _countof(names); ++i) {
            if (!m_available.test(i)) continue;
            const CString key = CString(L"fbe.profile.component.") + names[i];
            const CString text = FbeLoadRuntimeStringByKey(key, fallback[i]);
            const int item = m_components.InsertItem(m_components.GetItemCount(), text);
            if (item < 0) { EndDialog(IDCANCEL); return FALSE; }
            m_components.SetItemData(item, static_cast<DWORD_PTR>(i));
            m_components.SetCheckState(item, TRUE);
        }
        return TRUE;
    }

    LRESULT OnOK(WORD, WORD, HWND, BOOL&)
    {
        selected.reset();
        for (int i = 0; i < m_components.GetItemCount(); ++i)
            if (m_components.GetCheckState(i)) selected.set(m_components.GetItemData(i));
        if (selected.any()) EndDialog(IDOK);
        else m_components.SetFocus();
        return 0;
    }

    LRESULT OnCancel(WORD, WORD, HWND, BOOL&) { EndDialog(IDCANCEL); return 0; }
};
