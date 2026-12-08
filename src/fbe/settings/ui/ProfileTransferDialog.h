#pragma once

#include "../ProfileTransfer.h"

class CProfileTransferDialog : public CDialogImpl<CProfileTransferDialog>
{
    const CString m_title;
    const CString m_preview;
    const FbeProfile::Selection m_available;
    const bool m_exporting;
    const bool m_canRestore;
    CListViewCtrl m_components;

public:
    enum { IDD = IDD_PROFILE_TRANSFER };
    FbeProfile::Selection selected;

    bool backup = false;
    FbeProfile::RestoreMode restoreMode = FbeProfile::RestoreMode::Import;

    CProfileTransferDialog(const CString& title, const CString& preview, FbeProfile::Selection available,
        bool exporting, bool canRestore)
        : m_title(title), m_preview(preview), m_available(available),
          m_exporting(exporting), m_canRestore(canRestore) {}

    BEGIN_MSG_MAP(CProfileTransferDialog)
        MESSAGE_HANDLER(WM_INITDIALOG, OnInit)
        COMMAND_ID_HANDLER(IDC_PROFILE_PRIMARY_MODE, OnModeChanged)
        COMMAND_ID_HANDLER(IDC_PROFILE_SECONDARY_MODE, OnModeChanged)
        COMMAND_ID_HANDLER(IDOK, OnOK)
        COMMAND_ID_HANDLER(IDCANCEL, OnCancel)
    END_MSG_MAP()

    LRESULT OnInit(UINT, WPARAM, LPARAM, BOOL&)
    {
        SetWindowText(m_title);
        SetDlgItemText(IDC_PROFILE_DESCRIPTION,
            FbeLoadRuntimeStringByKey(L"fbe.profile.choose", L"Choose components."));
        SetDlgItemText(IDC_PROFILE_PREVIEW, m_preview);
        SetDlgItemText(IDC_PROFILE_PRIMARY_MODE, m_exporting ?
            FbeLoadRuntimeStringByKey(L"fbe.profile.for_transfer", L"For transfer") :
            FbeLoadRuntimeStringByKey(L"fbe.profile.merge", L"Merge with the current profile"));
        SetDlgItemText(IDC_PROFILE_SECONDARY_MODE, m_exporting ?
            FbeLoadRuntimeStringByKey(L"fbe.profile.backup", L"Backup") :
            FbeLoadRuntimeStringByKey(L"fbe.profile.restore", L"Restore from backup"));
        SetDlgItemText(IDC_PROFILE_REMOVE_MISSING,
            FbeLoadRuntimeStringByKey(L"fbe.profile.remove_missing", L"Delete files missing from the backup"));
        ::CheckRadioButton(m_hWnd, IDC_PROFILE_PRIMARY_MODE, IDC_PROFILE_SECONDARY_MODE, IDC_PROFILE_PRIMARY_MODE);
        if (!m_exporting && !m_canRestore) GetDlgItem(IDC_PROFILE_SECONDARY_MODE).EnableWindow(FALSE);
        UpdateModeNote();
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
        FitContent();
        CenterWindow(GetParent());
        return TRUE;
    }

    void FitContent()
    {
        const auto bounds = [this](CWindow control) {
            CRect rect;
            control.GetWindowRect(&rect);
            ScreenToClient(&rect);
            return rect;
        };
        CRect item;
        const CRect list = bounds(m_components);
        CRect client;
        m_components.GetClientRect(&client);
        int height = list.Height();
        if (m_components.GetItemRect(0, &item, LVIR_BOUNDS))
            height = (std::min)(height, item.Height() * m_components.GetItemCount() + list.Height() - client.Height() + 2);
        m_components.SetWindowPos(nullptr, 0, 0, list.Width(), height, SWP_NOMOVE | SWP_NOZORDER);

        const bool showRemoval = !m_exporting && m_canRestore;
        const auto removal = GetDlgItem(IDC_PROFILE_REMOVE_MISSING);
        const auto note = GetDlgItem(IDC_PROFILE_MODE_NOTE);
        const auto preview = GetDlgItem(IDC_PROFILE_PREVIEW);
        // Keep the original gaps between visible controls.
        const int removalRow = bounds(note).top - bounds(removal).top;
        int offset = list.Height() - height;
        for (const int id : {IDC_PROFILE_PRIMARY_MODE, IDC_PROFILE_SECONDARY_MODE, IDC_PROFILE_REMOVE_MISSING,
                IDC_PROFILE_MODE_NOTE, IDC_PROFILE_PREVIEW, IDOK, IDCANCEL}) {
            auto control = GetDlgItem(id);
            const auto rect = bounds(control);
            int controlHeight = rect.Height();
            if (id == IDC_PROFILE_REMOVE_MISSING && !showRemoval) {
                control.ShowWindow(SW_HIDE);
                offset += removalRow;
                continue;
            }
            if (id == IDC_PROFILE_PREVIEW) {
                if (m_preview.IsEmpty()) {
                    control.ShowWindow(SW_HIDE);
                    offset += rect.Height();
                    continue;
                }
                CClientDC dc(preview);
                const auto oldFont = dc.SelectFont(preview.GetFont());
                CRect text(0, 0, rect.Width(), 0);
                dc.DrawText(m_preview, m_preview.GetLength(), &text, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
                dc.SelectFont(oldFont);
                controlHeight = text.Height();
            }
            control.SetWindowPos(nullptr, rect.left, rect.top - offset, rect.Width(), controlHeight, SWP_NOZORDER);
            offset += rect.Height() - controlHeight;
        }
        CRect dialog;
        GetWindowRect(&dialog);
        SetWindowPos(nullptr, 0, 0, dialog.Width(), dialog.Height() - offset, SWP_NOMOVE | SWP_NOZORDER);
    }

    LRESULT OnOK(WORD, WORD, HWND, BOOL&)
    {
        selected.reset();
        for (int i = 0; i < m_components.GetItemCount(); ++i)
            if (m_components.GetCheckState(i)) selected.set(m_components.GetItemData(i));
        if (selected.none()) {
            m_components.SetFocus();
            return 0;
        }
        const bool secondary = ::IsDlgButtonChecked(m_hWnd, IDC_PROFILE_SECONDARY_MODE) == BST_CHECKED;
        backup = m_exporting && secondary;
        if (!m_exporting && m_canRestore && secondary)
            restoreMode = ::IsDlgButtonChecked(m_hWnd, IDC_PROFILE_REMOVE_MISSING) == BST_CHECKED ?
                FbeProfile::RestoreMode::Exact : FbeProfile::RestoreMode::Overlay;
        EndDialog(IDOK);
        return 0;
    }

    LRESULT OnModeChanged(WORD, WORD, HWND, BOOL&)
    {
        UpdateModeNote();
        return 0;
    }

    void UpdateModeNote()
    {
        const bool secondary = ::IsDlgButtonChecked(m_hWnd, IDC_PROFILE_SECONDARY_MODE) == BST_CHECKED;
        const bool restoring = !m_exporting && m_canRestore && secondary;
        GetDlgItem(IDC_PROFILE_REMOVE_MISSING).EnableWindow(restoring);
        if (!restoring) ::CheckDlgButton(m_hWnd, IDC_PROFILE_REMOVE_MISSING, BST_UNCHECKED);
        CString note;
        if (m_exporting) {
            note = secondary ? FbeLoadRuntimeStringByKey(L"fbe.profile.backup_note",
                L"Saves profile data and the scripts path. Back up external folders separately.") :
                FbeLoadRuntimeStringByKey(L"fbe.profile.transfer_note",
                    L"Use this archive to move the selected components to another copy of FBE Next.");
        } else {
            note = restoring ? FbeLoadRuntimeStringByKey(L"fbe.profile.restore_note",
                L"Restores saved assignments and the original scripts path if Scripts are selected.") :
                FbeLoadRuntimeStringByKey(L"fbe.profile.merge_note",
                    L"Adds new files and replaces matching files. Other files are kept.");
        }
        SetDlgItemText(IDC_PROFILE_MODE_NOTE, note);
    }

    LRESULT OnCancel(WORD, WORD, HWND, BOOL&) { EndDialog(IDCANCEL); return 0; }
};
