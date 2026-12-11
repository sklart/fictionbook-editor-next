#pragma once

#include "../ProfileTransfer.h"
#include "../../RuntimeLocalization.h"
#include <set>

class CProfileReviewDialog : public CDialogImpl<CProfileReviewDialog>
{
    const CString m_title;
    const CString m_prompt;
    const CString m_details;
    const bool m_confirm;

public:
    enum { IDD = IDD_PROFILE_REVIEW };

    CProfileReviewDialog(const CString& title, const CString& prompt, const CString& details, bool confirm)
        : m_title(title), m_prompt(prompt), m_details(details), m_confirm(confirm) {}

    BEGIN_MSG_MAP(CProfileReviewDialog)
        MESSAGE_HANDLER(WM_INITDIALOG, OnInit)
        COMMAND_ID_HANDLER(IDC_PROFILE_COPY, OnCopy)
        COMMAND_ID_HANDLER(IDOK, OnClose)
        COMMAND_ID_HANDLER(IDCANCEL, OnClose)
    END_MSG_MAP()

    LRESULT OnInit(UINT, WPARAM, LPARAM, BOOL&)
    {
        SetWindowText(m_title);
        SetDlgItemText(IDC_PROFILE_REVIEW_PROMPT, m_prompt);
        SetDlgItemText(IDC_PROFILE_REVIEW_TEXT, m_details);
        SetDlgItemText(IDC_PROFILE_COPY, FbeLoadRuntimeStringByKey(L"fbe.profile.review.copy", L"Copy list"));
        SetDlgItemText(IDOK, FbeLoadRuntimeStringByKey(L"fbe.profile.review.confirm", L"Confirm restoration"));
        SetDlgItemText(IDCANCEL, m_confirm ? FbeLoadRuntimeStringByKey(L"fbe.profile.cancel", L"Cancel") :
            FbeLoadRuntimeStringByKey(L"fbe.profile.review.close", L"Close"));
        GetDlgItem(IDOK).ShowWindow(m_confirm ? SW_SHOW : SW_HIDE);
        CenterWindow(GetParent());
        GetDlgItem(IDCANCEL).SetFocus();
        return FALSE;
    }

    LRESULT OnCopy(WORD, WORD, HWND, BOOL&)
    {
        const CEdit edit(GetDlgItem(IDC_PROFILE_REVIEW_TEXT));
        ::SendMessageW(edit, EM_SETSEL, 0, -1);
        ::SendMessageW(edit, WM_COPY, 0, 0);
        ::SendMessageW(edit, EM_SETSEL, 0, 0);
        return 0;
    }

    LRESULT OnClose(WORD, WORD command, HWND, BOOL&)
    {
        EndDialog(command);
        return 0;
    }
};

inline void ShowProfileRollback(HWND parent, const CString& title, const FbeProfile::RollbackReport& rollback)
{
    const CString prompt = FbeLoadRuntimeStringByKey(L"fbe.profile.rollback_incomplete",
        L"Rollback incomplete. Where available, the recovery copy is listed below its original path.");
    CString details;
    for (const auto& issue : rollback) {
        details += issue.destination.c_str();
        if (!issue.backup.empty()) {
            details += L"\r\n  \x2192 ";
            details += issue.backup.c_str();
        }
        details += L"\r\n\r\n";
    }
    CProfileReviewDialog dialog(title, prompt, details, false);
    dialog.DoModal(parent);
}


class CProfileTransferDialog : public CDialogImpl<CProfileTransferDialog>
{
    static constexpr UINT_PTR PreviewTimer = 1;

    const CString m_title, m_source;
    const FbeProfile::Selection m_available;
    const bool m_exporting, m_canRestore;
    FbeProfile::AssignmentPreview* const m_preview;
    bool m_ready = false, m_waiting = false;
    CString m_primaryNote, m_secondaryNote;
    FbeProfile::AssignmentReport m_report;
    CListViewCtrl m_components;

    static CString Text(LPCWSTR key, LPCWSTR english)
    {
        return FbeLoadRuntimeStringByKey(key, english);
    }

    FbeProfile::Selection CheckedComponents() const
    {
        FbeProfile::Selection checked;
        for (int i = 0; i < m_components.GetItemCount(); ++i)
            if (m_components.GetCheckState(i)) checked.set(m_components.GetItemData(i));
        return checked;
    }

    bool Secondary() const
    {
        return ::IsDlgButtonChecked(m_hWnd, IDC_PROFILE_SECONDARY_MODE) == BST_CHECKED;
    }

    FbeProfile::RestoreMode Mode() const
    {
        if (m_exporting || !m_canRestore || !Secondary()) return FbeProfile::RestoreMode::Import;
        return ::IsDlgButtonChecked(m_hWnd, IDC_PROFILE_REMOVE_MISSING) == BST_CHECKED ?
            FbeProfile::RestoreMode::Exact : FbeProfile::RestoreMode::Overlay;
    }

    void SetNotes()
    {
        if (m_exporting) {
            SetDlgItemText(IDC_PROFILE_PRIMARY_MODE, Text(L"fbe.profile.for_transfer", L"Transfer to another copy of FBE"));
            SetDlgItemText(IDC_PROFILE_SECONDARY_MODE, Text(L"fbe.profile.backup", L"Back up the current profile"));
            m_primaryNote = Text(L"fbe.profile.transfer_note",
                L"Use this when upgrading FBE Next or moving to another computer. The archive includes the selected settings, scripts and support files, including those from external folders. Imported scripts and support files go into the new editor’s data folder.");
            m_secondaryNote = Text(L"fbe.profile.backup_note",
                L"Use this to recover after an update or configuration change. Saves selected profile data and the original scripts path. Restore can remove later additions from managed profile folders. Back up external folders separately.");
            return;
        }
        SetDlgItemText(IDC_PROFILE_PRIMARY_MODE, Text(L"fbe.profile.merge", L"Merge with the current profile"));
        SetDlgItemText(IDC_PROFILE_SECONDARY_MODE, Text(L"fbe.profile.restore", L"Restore the profile from a backup"));
        SetDlgItemText(IDC_PROFILE_REMOVE_MISSING, Text(L"fbe.profile.remove_missing",
            L"Delete profile files that were absent from the backup"));
        m_primaryNote = Text(L"fbe.profile.merge_note",
            L"Loads the selected settings, replaces matching files and adds new ones. Other files are kept. Imported scripts go into this editor’s data folder.");
        m_secondaryNote = Text(L"fbe.profile.restore_note",
            L"Restores selected components and, when Scripts is selected, the original scripts path.");
        m_secondaryNote += L"\r\n" + Text(L"fbe.profile.remove_note",
            L"The checkbox limits deletion to files in the selected managed profile folders. External user folders are kept.");
        if (!m_canRestore)
            m_primaryNote += L"\r\n" + Text(L"fbe.profile.restore_unavailable",
                L"Restoration requires a ZIP saved as a profile backup. You can merge this archive.");
        SetDlgItemText(IDC_PROFILE_FOOTER, Text(L"fbe.profile.import_footer",
            L"A backup of the current profile is created automatically. Changes take effect after you restart the editor."));
    }

    void UpdateMode()
    {
        const bool restoring = !m_exporting && Mode() != FbeProfile::RestoreMode::Import;
        GetDlgItem(IDC_PROFILE_REMOVE_MISSING).EnableWindow(restoring);
        if (!restoring) ::CheckDlgButton(m_hWnd, IDC_PROFILE_REMOVE_MISSING, BST_UNCHECKED);
        SetDlgItemText(IDC_PROFILE_MODE_NOTE, Secondary() ? m_secondaryNote : m_primaryNote);
    }

    void FillComponents()
    {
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
            const int item = m_components.InsertItem(m_components.GetItemCount(), FbeLoadRuntimeStringByKey(key, fallback[i]));
            if (item < 0) { EndDialog(IDCANCEL); return; }
            m_components.SetItemData(item, static_cast<DWORD_PTR>(i));
            m_components.SetCheckState(item, TRUE);
        }
    }

    int ToPixelsY(int value) const
    {
        CRect units(0, 0, 0, value);
        ::MapDialogRect(m_hWnd, &units);
        return units.bottom;
    }

    int TextHeight(int id, const CString& sample, int width) const
    {
        CClientDC dc(m_hWnd);
        const auto font = dc.SelectFont(GetDlgItem(id).GetFont());
        CRect rect(0, 0, width, 0);
        dc.DrawText(sample, sample.GetLength(), &rect, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX | DT_EDITCONTROL);
        dc.SelectFont(font);
        return rect.Height();
    }

    CString Caption(int id) const
    {
        CString value;
        GetDlgItemText(id, value);
        return value;
    }

    void Layout()
    {
        CRect client;
        GetClientRect(&client);
        CRect units(0, 0, 8, 8);
        MapDialogRect(&units);
        const int margin = units.right;
        const int width = client.Width() - 2 * margin;
        const auto height = [&](int id) { return TextHeight(id, Caption(id), width); };
        const auto place = [&](int id, int x, int y, int w, int h) {
            GetDlgItem(id).SetWindowPos(nullptr, x, y, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
        };

        const int descriptionHeight = height(IDC_PROFILE_DESCRIPTION);
        const int buttonHeight = ToPixelsY(15);
        const int modeHeight = ToPixelsY(13);
        const int removeHeight = m_canRestore ? (std::max)(modeHeight, TextHeight(IDC_PROFILE_REMOVE_MISSING,
            Caption(IDC_PROFILE_REMOVE_MISSING), width - 3 * margin) + ToPixelsY(2)) : 0;
        const int noteHeight = (std::max)(TextHeight(IDC_PROFILE_MODE_NOTE, m_primaryNote, width),
            (m_exporting || m_canRestore) ? TextHeight(IDC_PROFILE_MODE_NOTE, m_secondaryNote, width) : 0);
        const int previewHeight = m_exporting ? 0 : (std::clamp)(height(IDC_PROFILE_PREVIEW) + ToPixelsY(8),
            ToPixelsY(44), ToPixelsY(66));
        const int footerHeight = m_exporting ? 0 : height(IDC_PROFILE_FOOTER);

        CRect listWindow, listClient, row;
        m_components.GetWindowRect(&listWindow);
        m_components.GetClientRect(&listClient);
        const int border = listWindow.Height() - listClient.Height();
        const int rowHeight = m_components.GetItemRect(0, &row, LVIR_BOUNDS) ? row.Height() : ToPixelsY(10);
        int listHeight = rowHeight * m_components.GetItemCount() + border + 2;
        CRect window;
        GetWindowRect(&window);
        MONITORINFO screen{sizeof(screen)};
        if (::GetMonitorInfoW(::MonitorFromWindow(m_hWnd, MONITOR_DEFAULTTONEAREST), &screen)) {
            const int available = screen.rcWork.bottom - screen.rcWork.top - (window.Height() - client.Height());
            const int content = units.bottom * 2 + descriptionHeight + 2 * modeHeight + removeHeight +
                noteHeight + previewHeight + footerHeight + buttonHeight + ToPixelsY(26);
            listHeight = (std::max)(rowHeight + border, (std::min)(listHeight, available - content));
        }

        int y = units.bottom;
        place(IDC_PROFILE_DESCRIPTION, margin, y, width, descriptionHeight);
        y += descriptionHeight + ToPixelsY(2);
        place(IDC_PROFILE_COMPONENTS, margin, y, width, listHeight);
        y += listHeight + ToPixelsY(4);
        for (const int modeId : {IDC_PROFILE_PRIMARY_MODE, IDC_PROFILE_SECONDARY_MODE}) {
            place(modeId, margin, y, width, modeHeight);
            y += modeHeight;
        }
        if (m_canRestore) {
            place(IDC_PROFILE_REMOVE_MISSING, margin * 2, y, width - margin, removeHeight);
            y += removeHeight;
        }
        y += ToPixelsY(3);
        place(IDC_PROFILE_MODE_NOTE, margin, y, width, noteHeight);
        y += noteHeight + ToPixelsY(5);
        if (!m_exporting) {
            place(IDC_PROFILE_PREVIEW, margin, y, width, previewHeight);
            y += previewHeight + ToPixelsY(5);
            place(IDC_PROFILE_FOOTER, margin, y, width, footerHeight);
            y += footerHeight + ToPixelsY(5);
        }
        const int buttonWidth = margin * 8;
        place(IDCANCEL, client.Width() - margin - buttonWidth, y, buttonWidth, buttonHeight);
        place(IDOK, client.Width() - 2 * margin - 2 * buttonWidth, y, buttonWidth, buttonHeight);
        if (!m_exporting) place(IDC_PROFILE_DETAILS, margin, y, buttonWidth * 2, buttonHeight);
        y += buttonHeight + units.bottom;
        SetWindowPos(nullptr, 0, 0, window.Width(), y + window.Height() - client.Height(),
            SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    }

    CString Summary() const
    {
        CString result;
        result.Format(Text(L"fbe.profile.diag.path", L"Scripts folder after restart: %s"),
            m_report.scriptsDirectory.GetString());
        CString counts;
        counts.Format(Text(L"fbe.profile.diag.counts",
            L"From archive: %u. In profile or bundled folder: %u. In external folder: %u. Unavailable: %u, including %u currently available."),
            m_report.fromArchive, m_report.inTarget, m_report.inExternal,
            static_cast<unsigned>(m_report.unavailable.size()), m_report.lost);
        CString extra;
        extra.Format(Text(L"fbe.profile.diag.assets",
            L"Default icons: %u. Without a card: %u. Scripts can run in both cases."),
            m_report.fallbackIcons, m_report.missingCards);
        CString conflicts;
        conflicts.Format(Text(L"fbe.profile.diag.conflicts", L"Existing files to replace: %u."), m_report.conflicts);
        return result + L"\r\n" + counts + L"\r\n" + extra + L"\r\n" + conflicts;
    }

    CString Details() const
    {
        const CString yes = Text(L"fbe.profile.diag.yes", L"Yes");
        const CString no = Text(L"fbe.profile.diag.no", L"No");
        const auto join = [](const std::vector<CString>& values) {
            CString result;
            std::set<CString> seen;
            for (const auto& value : values) {
                if (value.IsEmpty() || !seen.insert(value).second) continue;
                if (!result.IsEmpty()) result += L", ";
                result += value;
            }
            return result.IsEmpty() ? CString(L"—") : result;
        };
        CString result;
        for (const auto& item : m_report.unavailable) {
            CString reason;
            switch (item.reason) {
            case FbeProfile::UnavailableReason::Removed:
                reason = Text(L"fbe.profile.diag.removed", L"The exact restore removes this file."); break;
            case FbeProfile::UnavailableReason::InactiveArchive:
                reason = Text(L"fbe.profile.diag.inactive", L"The archive writes this file outside the active scripts folder."); break;
            case FbeProfile::UnavailableReason::Unresolved:
                reason = Text(L"fbe.profile.diag.unresolved", L"The assignment could not be matched to a script."); break;
            case FbeProfile::UnavailableReason::Missing:
                reason = Text(L"fbe.profile.diag.missing", L"The script is missing from the archive and the target folder."); break;
            }
            CString itemText;
            itemText.Format(Text(L"fbe.profile.diag.item",
                L"%s\r\nRelative path: %s\r\n%s\r\nIn archive: %s. In target now: %s.\r\nToolbars: %s. Hotkeys: %s."),
                item.name.GetString(), item.relativePath.IsEmpty() ? L"—" : item.relativePath.GetString(),
                reason.GetString(), (item.inArchive ? yes : no).GetString(), (item.inTarget ? yes : no).GetString(),
                join(item.toolbars).GetString(), join(item.hotkeys).GetString());
            if (!result.IsEmpty()) result += L"\r\n\r\n";
            result += itemText;
        }
        return result;
    }

    void IndicatePending()
    {
        if (m_waiting) return;
        m_waiting = true;
        SetDlgItemText(IDC_PROFILE_PREVIEW, m_source);
        GetDlgItem(IDC_PROFILE_DETAILS).EnableWindow(FALSE);
    }

    void RequestPreview()
    {
        if (!m_preview) return;
        m_preview->Request(CheckedComponents(), Mode());
        IndicatePending();
    }

    LRESULT OnPreviewTimer(UINT, WPARAM timer, LPARAM, BOOL& handled)
    {
        if (timer != PreviewTimer || !m_preview) {
            handled = FALSE;
            return 0;
        }
        HRESULT result = S_OK;
        if (m_preview->Take(result, m_report)) {
            CString text(m_source);
            if (FAILED(result) || CheckedComponents().any()) {
                if (!text.IsEmpty()) text += L"\r\n";
                text += FAILED(result) ? Text(L"fbe.profile.diag.failed",
                    L"The result could not be previewed. Review the selected components.") : Summary();
            }
            SetDlgItemText(IDC_PROFILE_PREVIEW, text);
            GetDlgItem(IDC_PROFILE_DETAILS).EnableWindow(SUCCEEDED(result) && !m_report.unavailable.empty());
            m_waiting = false;
        }
        if (m_preview->Pending()) IndicatePending();
        return 0;
    }

public:
    enum { IDD = IDD_PROFILE_TRANSFER };
    FbeProfile::Selection selected;
    bool backup = false;
    FbeProfile::RestoreMode restoreMode = FbeProfile::RestoreMode::Import;

    CProfileTransferDialog(const CString& title, const CString& source, FbeProfile::Selection available,
        bool exporting, bool canRestore, FbeProfile::AssignmentPreview* preview = nullptr)
        : m_title(title), m_source(source), m_available(available), m_exporting(exporting),
          m_canRestore(canRestore), m_preview(preview) {}

    BEGIN_MSG_MAP(CProfileTransferDialog)
        MESSAGE_HANDLER(WM_INITDIALOG, OnInit)
        MESSAGE_HANDLER(WM_TIMER, OnPreviewTimer)
        NOTIFY_HANDLER(IDC_PROFILE_COMPONENTS, LVN_ITEMCHANGED, OnComponents)
        COMMAND_ID_HANDLER(IDC_PROFILE_PRIMARY_MODE, OnModeChanged)
        COMMAND_ID_HANDLER(IDC_PROFILE_SECONDARY_MODE, OnModeChanged)
        COMMAND_ID_HANDLER(IDC_PROFILE_REMOVE_MISSING, OnModeChanged)
        COMMAND_ID_HANDLER(IDC_PROFILE_DETAILS, OnDetails)
        COMMAND_ID_HANDLER(IDOK, OnOK)
        COMMAND_ID_HANDLER(IDCANCEL, OnCancel)
    END_MSG_MAP()

    LRESULT OnInit(UINT, WPARAM, LPARAM, BOOL&)
    {
        SetWindowText(m_title);
        SetDlgItemText(IDC_PROFILE_DESCRIPTION, Text(L"fbe.profile.choose", L"Choose components."));
        SetDlgItemText(IDOK, Text(L"fbe.profile.ok", L"Continue"));
        SetDlgItemText(IDCANCEL, Text(L"fbe.profile.cancel", L"Cancel"));
        SetDlgItemText(IDC_PROFILE_DETAILS, Text(L"fbe.profile.diag.details", L"Details…"));
        SetNotes();
        ::CheckRadioButton(m_hWnd, IDC_PROFILE_PRIMARY_MODE, IDC_PROFILE_SECONDARY_MODE, IDC_PROFILE_PRIMARY_MODE);
        if (!m_exporting && !m_canRestore) GetDlgItem(IDC_PROFILE_SECONDARY_MODE).EnableWindow(FALSE);
        if (!m_canRestore) GetDlgItem(IDC_PROFILE_REMOVE_MISSING).ShowWindow(SW_HIDE);
        if (m_exporting) {
            for (const int id : {IDC_PROFILE_PREVIEW, IDC_PROFILE_DETAILS, IDC_PROFILE_FOOTER})
                GetDlgItem(id).ShowWindow(SW_HIDE);
        }
        UpdateMode();
        FillComponents();
        if (m_preview) SetDlgItemText(IDC_PROFILE_PREVIEW, m_source + L"\r\n" + Summary());
        Layout();
        CenterWindow(GetParent());
        m_ready = true;
        SetDlgItemText(IDC_PROFILE_PREVIEW, m_source);
        if (m_preview) {
            SetTimer(PreviewTimer, 20);
            RequestPreview();
        }
        return TRUE;
    }

    LRESULT OnOK(WORD, WORD, HWND, BOOL&)
    {
        selected = CheckedComponents();
        if (selected.none()) {
            m_components.SetFocus();
            return 0;
        }
        backup = m_exporting && Secondary();
        restoreMode = Mode();
        EndDialog(IDOK);
        return 0;
    }

    LRESULT OnModeChanged(WORD, WORD, HWND, BOOL&)
    {
        UpdateMode();
        RequestPreview();
        return 0;
    }

    LRESULT OnComponents(int, LPNMHDR notice, BOOL&)
    {
        const auto& change = *reinterpret_cast<const NMLISTVIEW*>(notice);
        if (m_ready && ((change.uNewState ^ change.uOldState) & LVIS_STATEIMAGEMASK))
            RequestPreview();
        return 0;
    }

    LRESULT OnDetails(WORD, WORD, HWND, BOOL&)
    {
        CProfileReviewDialog details(m_title,
            Text(L"fbe.profile.diag.unavailable", L"Assigned scripts that will be unavailable after restart"), Details(), false);
        details.DoModal(m_hWnd);
        return 0;
    }

    LRESULT OnCancel(WORD, WORD, HWND, BOOL&) { EndDialog(IDCANCEL); return 0; }
};
