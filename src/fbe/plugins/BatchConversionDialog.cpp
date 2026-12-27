#include "stdafx.h"
#include "BatchConversionDialog.h"
#include "FormatSettingsGear.generated.h"

#include "../resource.h"
#include "../RuntimeLocalization.h"
#include "../ThemeManager.h"
#include "../UiMetrics.h"
#include "../settings/EditorBackgrounds.h"
#include "../../common/BuildArchitecture.h"
#include "../../common/ModernFileDialog.h"
#include "../../common/PluginSettingsStore.h"
#include "../../common/conversion/ConversionReport.h"
#include "../../common/conversion/ConversionWorker.h"

#include <algorithm>
#include <atomic>
#include <mutex>
#include <thread>

namespace FbeConversion {
namespace {

namespace fs = std::filesystem;
constexpr wchar_t BatchPreferencesRegistry[] = L"Software\\FBETeam\\FictionBook Editor Next\\BatchConversion";

CString Text(LPCWSTR key, LPCWSTR fallback)
{
    const CString full = CString(L"fbe.batch_conversion.") + key;
    return FbeLoadRuntimeStringByKey(full, fallback);
}

CString ResultText(Outcome status)
{
    switch (status) {
    case Outcome::Success: return Text(L"success", L"Completed");
    case Outcome::Warning: return Text(L"warning", L"Warning");
    case Outcome::Error: return Text(L"error", L"Error");
    case Outcome::Skipped: return Text(L"skipped", L"Skipped");
    case Outcome::Cancelled: return Text(L"cancelled", L"Cancelled");
    default: return Text(L"pending", L"Not started");
    }
}

fs::path TempReportPath()
{
    wchar_t folder[MAX_PATH]{}, tag[40]{};
    GUID id{};
    const auto length = ::GetTempPathW(_countof(folder), folder);
    if (!length || length >= _countof(folder) || FAILED(::CoCreateGuid(&id))
        || !::StringFromGUID2(id, tag, _countof(tag))) return {};
    return fs::path(folder) / (std::wstring(L"FBE conversion ") + tag + L".html");
}

struct TestDriver {
    fs::path outputFolder;
    std::function<bool(HWND)> capture;
    size_t expected;
    bool passed = false;
    bool settingsOpened = false;
    std::function<void(HWND)> inspectDetails;
    bool savePreferences = true;
    CSize savedSize{0, 0};
};

class ConversionDetailsDialog final : public CDialogImpl<ConversionDetailsDialog> {
public:
    enum { IDD = IDD_CONVERSION_DETAILS };
    ConversionDetailsDialog(CString title, std::wstring message, std::function<void(HWND)> inspect)
        : m_title(std::move(title)), m_message(std::move(message)), m_inspect(std::move(inspect)) {}

    BEGIN_MSG_MAP(ConversionDetailsDialog)
        MESSAGE_HANDLER(WM_INITDIALOG, Init)
        COMMAND_ID_HANDLER(IDOK, Close)
        COMMAND_ID_HANDLER(IDCANCEL, Close)
    END_MSG_MAP()

private:
    CString m_title;
    std::wstring m_message;
    std::function<void(HWND)> m_inspect;

    LRESULT Init(UINT, WPARAM, LPARAM, BOOL&)
    {
        SetWindowText(m_title);
        CString text(m_message.c_str());
        text.Replace(L"\r\n", L"\n");
        text.Replace(L"\n", L"\r\n");
        SetDlgItemText(IDC_CONVERT_DETAILS_TEXT, text);
        SetDlgItemText(IDOK, Text(L"close", L"Close"));
        ThemeManager::ApplyToWindow(m_hWnd);
        CenterWindow(GetParent());
        GetDlgItem(IDOK).SetFocus();
        if (m_inspect) m_inspect(m_hWnd);
        return FALSE;
    }

    LRESULT Close(WORD, WORD, HWND, BOOL&)
    {
        EndDialog(IDOK);
        return 0;
    }
};

class BatchDialog final : public CDialogImpl<BatchDialog>, public CDialogResize<BatchDialog> {
public:
    enum { IDD = IDD_BATCH_CONVERSION };
    BatchDialog(Direction direction, const std::vector<Format>& formats, std::vector<fs::path> inputs,
        const fs::path& worker, const FindFormatSettings& findSettings, TestDriver* test = nullptr)
        : m_direction(direction), m_formats(formats), m_inputs(std::move(inputs)), m_workerPath(worker),
          m_findSettings(findSettings), m_formatSettings(formats.size()), m_test(test) {}

    BEGIN_MSG_MAP(BatchDialog)
        MESSAGE_HANDLER(WM_INITDIALOG, Init)
        MESSAGE_HANDLER(WM_DROPFILES, Drop)
        MESSAGE_HANDLER(WM_TIMER, Poll)
        MESSAGE_HANDLER(WM_SIZE, Resize)
        MESSAGE_HANDLER(WM_CLOSE, CloseWindow)
        COMMAND_HANDLER(IDC_CONVERT_PLACEMENT, CBN_SELCHANGE, ControlChanged)
        NOTIFY_HANDLER(IDC_CONVERT_BOOKS, LVN_ITEMCHANGED, BookSelectionChanged)
        NOTIFY_HANDLER(IDC_CONVERT_BOOKS, NM_DBLCLK, BookDoubleClicked)
        NOTIFY_HANDLER(IDC_CONVERT_FORMATS, LVN_ITEMCHANGED, FormatChanged)
        NOTIFY_HANDLER(IDC_CONVERT_FORMATS, NM_CLICK, FormatClicked)
        NOTIFY_HANDLER(IDC_CONVERT_FORMATS, NM_RETURN, FormatEnter)
        NOTIFY_HANDLER(IDC_CONVERT_FORMATS, NM_CUSTOMDRAW, DrawFormats)
        NOTIFY_HANDLER(IDC_CONVERT_FORMATS, LVN_GETINFOTIP, FormatTip)
        COMMAND_ID_HANDLER(IDC_CONVERT_ADD_FILES, SelectFiles)
        COMMAND_ID_HANDLER(IDC_CONVERT_ADD_FOLDER, SelectFolder)
        COMMAND_ID_HANDLER(IDC_CONVERT_REMOVE, Remove)
        COMMAND_ID_HANDLER(IDC_CONVERT_CLEAR, Clear)
        COMMAND_ID_HANDLER(IDC_CONVERT_DETAILS, OpenDetails)
        COMMAND_ID_HANDLER(IDC_CONVERT_BROWSE, Destination)
        COMMAND_ID_HANDLER(IDC_CONVERT_START, Start)
        COMMAND_ID_HANDLER(IDC_CONVERT_REVEAL, Reveal)
        COMMAND_ID_HANDLER(IDC_CONVERT_OPEN, OpenReport)
        COMMAND_ID_HANDLER(IDC_CONVERT_SAVE, SaveReport)
        COMMAND_ID_HANDLER(IDCANCEL, Close)
        CHAIN_MSG_MAP(CDialogResize<BatchDialog>)
    END_MSG_MAP()

    BEGIN_DLGRESIZE_MAP(BatchDialog)
        DLGRESIZE_CONTROL(IDC_CONVERT_BOOKS, DLSZ_SIZE_X | DLSZ_SIZE_Y)
        DLGRESIZE_CONTROL(IDC_CONVERT_FORMATS_LABEL, DLSZ_MOVE_Y)
        DLGRESIZE_CONTROL(IDC_CONVERT_FORMATS, DLSZ_MOVE_Y)
        DLGRESIZE_CONTROL(IDC_CONVERT_RECURSIVE, DLSZ_MOVE_Y)
        DLGRESIZE_CONTROL(IDC_CONVERT_PLACEMENT_LABEL, DLSZ_MOVE_Y)
        DLGRESIZE_CONTROL(IDC_CONVERT_PLACEMENT, DLSZ_MOVE_Y | DLSZ_SIZE_X)
        DLGRESIZE_CONTROL(IDC_CONVERT_DESTINATION, DLSZ_MOVE_Y | DLSZ_SIZE_X)
        DLGRESIZE_CONTROL(IDC_CONVERT_BROWSE, DLSZ_MOVE_X | DLSZ_MOVE_Y)
        DLGRESIZE_CONTROL(IDC_CONVERT_CONFLICT_LABEL, DLSZ_MOVE_Y)
        DLGRESIZE_CONTROL(IDC_CONVERT_CONFLICT, DLSZ_MOVE_Y | DLSZ_SIZE_X)
        DLGRESIZE_CONTROL(IDC_CONVERT_CURRENT, DLSZ_MOVE_Y | DLSZ_SIZE_X)
        DLGRESIZE_CONTROL(IDC_CONVERT_PROGRESS, DLSZ_MOVE_Y | DLSZ_SIZE_X)
        DLGRESIZE_CONTROL(IDC_CONVERT_STATUS, DLSZ_MOVE_Y | DLSZ_SIZE_X)
        DLGRESIZE_CONTROL(IDC_CONVERT_REVEAL, DLSZ_MOVE_Y)
        DLGRESIZE_CONTROL(IDC_CONVERT_OPEN, DLSZ_MOVE_Y)
        DLGRESIZE_CONTROL(IDC_CONVERT_SAVE, DLSZ_MOVE_Y)
        DLGRESIZE_CONTROL(IDC_CONVERT_START, DLSZ_MOVE_X | DLSZ_MOVE_Y)
        DLGRESIZE_CONTROL(IDCANCEL, DLSZ_MOVE_X | DLSZ_MOVE_Y)
    END_DLGRESIZE_MAP()

private:
    Direction m_direction;
    std::vector<Format> m_formats;
    std::vector<fs::path> m_inputs;
    fs::path m_workerPath, m_directory, m_reportFile, m_resultFolder;
    CListViewCtrl m_list;
    CListViewCtrl m_formatList;
    CComboBox m_placement, m_conflict;
    std::thread m_worker;
    std::atomic<bool> m_cancel{false};
    std::atomic<bool> m_done{false};
    std::mutex m_progressMutex;
    std::vector<Result> m_progress;
    std::wstring m_current;
    size_t m_total = 0, m_visibleResults = 0;
    RunReport m_report;
    bool m_finished = false;
    bool m_hasReport = false;
    bool m_failed = false;
    bool m_layoutReady = false;
    FindFormatSettings m_findSettings;
    std::vector<ShowFormatSettings> m_formatSettings;
    TestDriver* m_test;

    void Enable(int id, bool enabled) { GetDlgItem(id).EnableWindow(enabled ? TRUE : FALSE); }

    bool HasDetails(int row) const
    {
        if (!m_finished || row < 0) return false;
        const auto index = static_cast<size_t>(row);
        if (index >= m_report.results.size())
            return index - m_report.results.size() < m_report.diagnostics.size();
        const auto& result = m_report.results[index];
        return result.execution.outcome == Outcome::Warning || result.execution.outcome == Outcome::Error
            || !result.job.diagnostics.empty();
    }

    void ShowDetails(int row)
    {
        if (!HasDetails(row)) return;
        const auto index = static_cast<size_t>(row);
        const auto inspect = m_test ? m_test->inspectDetails : std::function<void(HWND)>();
        if (index < m_report.results.size()) {
            const auto& result = m_report.results[index];
            const auto path = result.job.source.native();
            const auto message = LocalizedDiagnostics(result.job.diagnostics, result.execution.message);
            ConversionDetailsDialog(ResultText(result.execution.outcome),
                message.empty() ? path : path + L"\n\n" + message, inspect).DoModal(m_hWnd);
        } else {
            const auto& diagnostic = m_report.diagnostics[index - m_report.results.size()];
            ConversionDetailsDialog(ResultText(Outcome::Error),
                LocalizedDiagnostics({diagnostic}), inspect).DoModal(m_hWnd);
        }
    }

    LRESULT BookSelectionChanged(int, LPNMHDR notification, BOOL&)
    {
        const auto& change = *reinterpret_cast<const NMLISTVIEW*>(notification);
        if ((change.uChanged & LVIF_STATE) && ((change.uOldState ^ change.uNewState) & LVIS_SELECTED))
            Enable(IDC_CONVERT_DETAILS, HasDetails(m_list.GetNextItem(-1, LVNI_SELECTED)));
        return 0;
    }

    LRESULT BookDoubleClicked(int, LPNMHDR notification, BOOL&)
    {
        // NM_DBLCLK guarantees the item index only for the icon and first-column label.
        LVHITTESTINFO hit{};
        hit.pt = reinterpret_cast<const NMITEMACTIVATE*>(notification)->ptAction;
        ShowDetails(ListView_SubItemHitTest(m_list, &hit));
        return 0;
    }

    LRESULT OpenDetails(WORD, WORD, HWND, BOOL&)
    {
        ShowDetails(m_list.GetNextItem(-1, LVNI_SELECTED));
        return 0;
    }

    FbePluginSettings::Store Preferences() const
    {
        const bool exporting = m_direction == Direction::Export;
        const std::wstring key = std::wstring(BatchPreferencesRegistry) + (exporting ? L"\\Export" : L"\\Import");
        return FbePluginSettings::Store(exporting ? L"batch-export" : L"batch-import", key.c_str());
    }

    void RestorePreferences()
    {
        auto preferences = Preferences();
        using FbePluginSettings::ReadDword;
        const auto placement = ReadDword(preferences, L"Placement", 0);
        const auto conflict = ReadDword(preferences, L"Conflict", 0);
        m_placement.SetCurSel(placement <= static_cast<DWORD>(Placement::PreserveTree) ? static_cast<int>(placement) : 0);
        m_conflict.SetCurSel(conflict <= static_cast<DWORD>(Conflict::Replace) ? static_cast<int>(conflict) : 0);
        CheckDlgButton(IDC_CONVERT_RECURSIVE, ReadDword(preferences, L"Recursive", 1) ? BST_CHECKED : BST_UNCHECKED);
        const auto folder = FbePluginSettings::PortableFilePath(
            FbePluginSettings::ReadString(preferences, L"OutputDirectory"), false);
        m_directory = folder.GetString();
        SetDlgItemText(IDC_CONVERT_DESTINATION, folder);
        for (int item = 0; item < m_formatList.GetItemCount(); ++item) {
            const auto key = L"Format." + m_formats[m_formatList.GetItemData(item)].id;
            const bool checkedByDefault = m_direction == Direction::Import || item == 0;
            m_formatList.SetCheckState(item, ReadDword(preferences, key.c_str(), checkedByDefault) != 0);
        }
        RECT current{};
        GetWindowRect(&current);
        MONITORINFO monitor{sizeof(monitor)};
        if (!::GetMonitorInfoW(::MonitorFromWindow(GetParent(), MONITOR_DEFAULTTONEAREST), &monitor)) return;
        const int dpi = static_cast<int>(UiMetrics::DpiForWindow(m_hWnd));
        const auto dimension = [&](const wchar_t* key, int minimum, int available) {
            const auto stored = (std::min)(ReadDword(preferences, key, 0), 32767UL);
            return std::clamp(::MulDiv(static_cast<int>(stored), dpi, 96), minimum, (std::max)(minimum, available));
        };
        SetWindowPos(nullptr, 0, 0,
            dimension(L"Width", current.right - current.left, monitor.rcWork.right - monitor.rcWork.left),
            dimension(L"Height", current.bottom - current.top, monitor.rcWork.bottom - monitor.rcWork.top),
            SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    }

    HRESULT SavePreferences()
    {
        auto preferences = Preferences();
        RECT window{};
        GetWindowRect(&window);
        const int dpi = static_cast<int>(UiMetrics::DpiForWindow(m_hWnd));
        preferences.SetDWORDValue(L"Width", static_cast<DWORD>(::MulDiv(window.right - window.left, 96, dpi)));
        preferences.SetDWORDValue(L"Height", static_cast<DWORD>(::MulDiv(window.bottom - window.top, 96, dpi)));
        preferences.SetDWORDValue(L"Placement", static_cast<DWORD>(m_placement.GetCurSel()));
        preferences.SetDWORDValue(L"Conflict", static_cast<DWORD>(m_conflict.GetCurSel()));
        preferences.SetDWORDValue(L"Recursive", IsDlgButtonChecked(IDC_CONVERT_RECURSIVE) == BST_CHECKED);
        preferences.SetStringValue(L"OutputDirectory", FbePluginSettings::PortableFilePath(m_directory.c_str(), true));
        for (int item = 0; item < m_formatList.GetItemCount(); ++item) {
            const auto key = L"Format." + m_formats[m_formatList.GetItemData(item)].id;
            preferences.SetDWORDValue(key.c_str(), m_formatList.GetCheckState(item) ? 1 : 0);
        }
        return preferences.Commit();
    }

    bool TestPreferences()
    {
        const bool exporting = m_direction == Direction::Export;
        const auto placement = static_cast<int>(exporting ? Placement::PreserveTree : Placement::Directory);
        const auto conflict = static_cast<int>(exporting ? Conflict::Rename : Conflict::Replace);
        const auto* selectedFormat = exporting ? L"html" : L"fb3";
        CRect window;
        GetWindowRect(&window);
        if (m_test->savePreferences) {
            if (!m_inputs.empty() || !m_directory.empty() || m_placement.GetCurSel() != 0
                || m_conflict.GetCurSel() != 0 || IsDlgButtonChecked(IDC_CONVERT_RECURSIVE) != BST_CHECKED) {
                EndDialog(IDCANCEL);
                return false;
            }
            const int increase = exporting ? 36 : 52;
            SetWindowPos(nullptr, 0, 0, window.Width() + increase, window.Height() + increase,
                SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
            GetWindowRect(&window);
            m_test->savedSize = window.Size();
            m_placement.SetCurSel(placement);
            m_conflict.SetCurSel(conflict);
            CheckDlgButton(IDC_CONVERT_RECURSIVE, BST_UNCHECKED);
            m_directory = m_test->outputFolder;
            for (int item = 0; item < m_formatList.GetItemCount(); ++item)
                m_formatList.SetCheckState(item, m_formats[m_formatList.GetItemData(item)].id == selectedFormat);
            PostMessage(WM_COMMAND, IDCANCEL);
            return false;
        }
        if (std::abs(window.Width() - m_test->savedSize.cx) > 1
            || std::abs(window.Height() - m_test->savedSize.cy) > 1) return false;
        for (int item = 0; item < m_formatList.GetItemCount(); ++item) {
            if ((m_formatList.GetCheckState(item) != FALSE) != (m_formats[m_formatList.GetItemData(item)].id == selectedFormat))
                return false;
        }
        return m_placement.GetCurSel() == placement && m_conflict.GetCurSel() == conflict
            && IsDlgButtonChecked(IDC_CONVERT_RECURSIVE) == BST_UNCHECKED && m_directory == m_test->outputFolder;
    }

    void FitColumns()
    {
        RECT area{};
        m_list.GetClientRect(&area);
        const int width = area.right - area.left;
        const int formatShare = m_direction == Direction::Export ? 24 : 14;
        m_list.SetColumnWidth(0, width * 27 / 100);
        m_list.SetColumnWidth(1, width * formatShare / 100);
        m_list.SetColumnWidth(2, width * 17 / 100);
        m_list.SetColumnWidth(3, width * (54 - formatShare) / 100);
        m_formatList.GetClientRect(&area);
        m_formatList.SetColumnWidth(0, area.right - area.left);
    }

    LRESULT Resize(UINT message, WPARAM wParam, LPARAM lParam, BOOL& handled)
    {
        if (m_layoutReady) {
            CDialogResize<BatchDialog>::OnSize(message, wParam, lParam, handled);
            FitColumns();
        }
        return 0;
    }

    bool HasCheckedFormat() const
    {
        for (int item = 0; item < m_formatList.GetItemCount(); ++item)
            if (m_formatList.GetCheckState(item)) return true;
        return false;
    }

    void UpdateControls()
    {
        const bool idle = !m_worker.joinable();
        for (const int id : {IDC_CONVERT_ADD_FILES, IDC_CONVERT_ADD_FOLDER, IDC_CONVERT_REMOVE,
            IDC_CONVERT_CLEAR, IDC_CONVERT_FORMATS, IDC_CONVERT_RECURSIVE, IDC_CONVERT_PLACEMENT,
            IDC_CONVERT_CONFLICT}) Enable(id, idle);
        const bool needsFolder = m_placement.GetCurSel() != 0;
        Enable(IDC_CONVERT_BROWSE, idle && needsFolder);
        Enable(IDC_CONVERT_DESTINATION, idle && needsFolder);
        Enable(IDC_CONVERT_START, idle && !m_inputs.empty() && (!needsFolder || !m_directory.empty())
            && HasCheckedFormat());
        Enable(IDC_CONVERT_SAVE, idle && m_finished);
        Enable(IDC_CONVERT_OPEN, idle && !m_reportFile.empty());
        Enable(IDC_CONVERT_REVEAL, idle && !m_resultFolder.empty());
        Enable(IDC_CONVERT_DETAILS, HasDetails(m_list.GetNextItem(-1, LVNI_SELECTED)));
        SetDlgItemText(IDCANCEL, idle ? Text(L"close", L"Close") : Text(L"cancel", L"Cancel"));
        ::DragAcceptFiles(m_hWnd, idle ? TRUE : FALSE);
    }

    LRESULT Init(UINT, WPARAM, LPARAM, BOOL&)
    {
        CString title = m_direction == Direction::Import
            ? Text(L"import", L"Batch import") : Text(L"export", L"Batch export");
        title.AppendFormat(L" (%s)", FbeBuild::Architecture);
        SetWindowText(title);
        SetDlgItemText(IDC_CONVERT_ADD_FILES, Text(L"add_files", L"Add files..."));
        SetDlgItemText(IDC_CONVERT_ADD_FOLDER, Text(L"add_folder", L"Add folder..."));
        SetDlgItemText(IDC_CONVERT_REMOVE, Text(L"remove", L"Remove"));
        SetDlgItemText(IDC_CONVERT_CLEAR, Text(L"clear", L"Clear"));
        SetDlgItemText(IDC_CONVERT_DETAILS, Text(L"details", L"Details..."));
        SetDlgItemText(IDC_CONVERT_FORMATS_LABEL, Text(L"formats", L"Formats"));
        SetDlgItemText(IDC_CONVERT_RECURSIVE, Text(L"recursive", L"Include subfolders"));
        SetDlgItemText(IDC_CONVERT_PLACEMENT_LABEL, Text(L"results", L"Results"));
        SetDlgItemText(IDC_CONVERT_CONFLICT_LABEL, Text(L"existing", L"Existing files"));
        SetDlgItemText(IDC_CONVERT_BROWSE, Text(L"browse", L"Browse..."));
        SetDlgItemText(IDC_CONVERT_START, Text(L"start", L"Start"));
        SetDlgItemText(IDC_CONVERT_REVEAL, Text(L"open_output", L"Open output"));
        SetDlgItemText(IDC_CONVERT_OPEN, Text(L"open_report", L"Open report"));
        SetDlgItemText(IDC_CONVERT_SAVE, Text(L"save_report", L"Save report..."));
        m_list.Attach(GetDlgItem(IDC_CONVERT_BOOKS));
        m_list.SetExtendedListViewStyle(LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
        RECT area{};
        m_list.InsertColumn(0, Text(L"file", L"File"), LVCFMT_LEFT, 0);
        m_list.InsertColumn(1, Text(L"formats", L"Formats"), LVCFMT_LEFT, 0);
        m_list.InsertColumn(2, Text(L"status", L"Status"), LVCFMT_LEFT, 0);
        m_list.InsertColumn(3, Text(L"path", L"Path"), LVCFMT_LEFT, 0);
        m_formatList.Attach(GetDlgItem(IDC_CONVERT_FORMATS));
        m_formatList.SetExtendedListViewStyle(LVS_EX_CHECKBOXES | LVS_EX_FULLROWSELECT
            | LVS_EX_INFOTIP | LVS_EX_DOUBLEBUFFER);
        m_formatList.GetClientRect(&area);
        m_formatList.InsertColumn(0, L"", LVCFMT_LEFT, area.right - area.left);
        for (size_t i = 0; i < m_formats.size(); ++i) {
            const auto& format = m_formats[i];
            if (m_direction == Direction::Import ? !format.canImport : !format.canExport) continue;
            CString label(format.id.c_str());
            label.MakeUpper();
            const int item = m_formatList.AddItem(m_formatList.GetItemCount(), 0, label);
            if (item >= 0) {
                m_formatList.SetItemData(item, static_cast<DWORD_PTR>(i));
                m_formatList.SetCheckState(item, m_direction == Direction::Import || item == 0);
                if (m_findSettings) m_formatSettings[i] = m_findSettings(format);
            }
        }
        if (m_formatList.GetItemCount() > 0)
            m_formatList.SetItemState(0, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
        m_placement.Attach(GetDlgItem(IDC_CONVERT_PLACEMENT));
        m_placement.AddString(Text(L"beside", L"Next to source"));
        m_placement.AddString(Text(L"folder", L"Single folder"));
        m_placement.AddString(Text(L"tree", L"Folder with source structure"));
        m_placement.SetCurSel(0);
        m_conflict.Attach(GetDlgItem(IDC_CONVERT_CONFLICT));
        m_conflict.AddString(Text(L"skip", L"Skip"));
        m_conflict.AddString(Text(L"rename", L"Rename"));
        m_conflict.AddString(Text(L"replace", L"Replace"));
        m_conflict.SetCurSel(0);
        CheckDlgButton(IDC_CONVERT_RECURSIVE, BST_CHECKED);
        ThemeManager::ApplyToWindow(m_hWnd);
        DlgResize_Init(false, true);
        m_layoutReady = true;
        RestorePreferences();
        FitColumns();
        CenterWindow(GetParent());
        if (m_test) {
            if (!TestPreferences()) {
                if (!m_test->savePreferences) EndDialog(IDCANCEL);
                return TRUE;
            }
            m_directory = m_test->outputFolder;
            m_placement.SetCurSel(static_cast<int>(Placement::Directory));
            for (int item = 0; item < m_formatList.GetItemCount(); ++item)
                m_formatList.SetCheckState(item, TRUE);
            SetDlgItemText(IDC_CONVERT_DESTINATION, m_directory.c_str());
            PostMessage(WM_COMMAND, IDC_CONVERT_START);
        }
        RefreshInputs();
        return TRUE;
    }

    void RefreshInputs()
    {
        m_finished = false;
        m_list.DeleteAllItems();
        PlanRequest detect;
        detect.direction = m_direction;
        for (const auto& path : m_inputs) {
            const int row = m_list.GetItemCount();
            if (m_list.AddItem(row, 0, path.filename().c_str()) < 0) break;
            const auto attributes = ::GetFileAttributesW(path.c_str());
            if (attributes != INVALID_FILE_ATTRIBUTES && !(attributes & FILE_ATTRIBUTE_DIRECTORY)) {
                CString label(InputFormat(m_formats, detect, path).c_str());
                label.MakeUpper();
                m_list.AddItem(row, 1, label);
                m_list.SetItemData(row, !label.IsEmpty());
            }
            m_list.AddItem(row, 3, path.c_str());
        }
        RefreshExportFormats();
        CString count;
        count.Format(Text(L"selected", L"Selected paths: %u"), static_cast<unsigned>(m_inputs.size()));
        SetDlgItemText(IDC_CONVERT_CURRENT, L"");
        SetDlgItemText(IDC_CONVERT_STATUS, count);
        UpdateControls();
    }

    void RefreshExportFormats()
    {
        if (m_direction != Direction::Export) return;
        CString targets;
        for (int item = 0; item < m_formatList.GetItemCount(); ++item) {
            if (!m_formatList.GetCheckState(item)) continue;
            CString format(m_formats[m_formatList.GetItemData(item)].id.c_str());
            format.MakeUpper();
            if (!targets.IsEmpty()) targets += L", ";
            targets += format;
        }
        CString preview(L"FB2");
        if (!targets.IsEmpty()) preview += L" → " + targets;
        for (int row = 0; row < m_list.GetItemCount(); ++row) {
            if (m_list.GetItemData(row)) m_list.SetItemText(row, 1, preview);
        }
    }

    void AddPath(const fs::path& path)
    {
        if (path.empty()) return;
        if (std::none_of(m_inputs.begin(), m_inputs.end(), [&](const fs::path& existing) {
            return ::CompareStringOrdinal(existing.c_str(), -1, path.c_str(), -1, TRUE) == CSTR_EQUAL;
        })) m_inputs.push_back(path);
    }

    LRESULT Drop(UINT, WPARAM value, LPARAM, BOOL&)
    {
        const auto drop = reinterpret_cast<HDROP>(value);
        const struct DropScope {
            HDROP handle;
            ~DropScope() { ::DragFinish(handle); }
        } scope{drop};
        try {
            if (!m_worker.joinable()) {
                const auto count = ::DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
                for (UINT i = 0; i < count; ++i) {
                    std::wstring name(::DragQueryFileW(drop, i, nullptr, 0) + 1, L'\0');
                    name.resize(::DragQueryFileW(drop, i, name.data(), static_cast<UINT>(name.size())));
                    AddPath(name);
                }
                RefreshInputs();
            }
        } catch (const std::bad_alloc&) {
            return 0;
        }
        return 0;
    }

    LRESULT ControlChanged(WORD, WORD, HWND, BOOL&) { UpdateControls(); return 0; }

    LRESULT FormatChanged(int, LPNMHDR notification, BOOL&)
    {
        const auto* change = reinterpret_cast<const NMLISTVIEW*>(notification);
        if (m_placement.IsWindow() && (change->uChanged & LVIF_STATE)
            && ((change->uOldState ^ change->uNewState) & LVIS_STATEIMAGEMASK)) {
            if (!m_finished && !m_worker.joinable()) RefreshExportFormats();
            UpdateControls();
        }
        return 0;
    }

    LRESULT SelectFiles(WORD, WORD, HWND, BOOL&)
    {
        std::wstring pattern;
        if (m_direction == Direction::Export) pattern = L"*.fb2";
        else for (const auto& format : m_formats) if (format.canImport) {
            if (!pattern.empty()) pattern += L';';
            pattern += L'*' + format.extension;
        }
        const CString books = Text(L"books", L"Books");
        const COMDLG_FILTERSPEC filters[] = {{books.GetString(), pattern.c_str()}};
        ModernFileDialog::Request request;
        request.filters = filters;
        request.filterCount = _countof(filters);
        request.fileMustExist = request.pathMustExist = request.allowMultiSelect = true;
        const auto result = ModernFileDialog::Show(m_hWnd, request);
        for (const auto& path : result.paths) AddPath(path);
        RefreshInputs();
        return 0;
    }

    fs::path PickFolder()
    {
        ModernFileDialog::Request request;
        request.pickFolders = request.pathMustExist = true;
        const auto result = ModernFileDialog::Show(m_hWnd, request);
        return result.paths.empty() ? fs::path() : fs::path(result.paths.front());
    }

    LRESULT SelectFolder(WORD, WORD, HWND, BOOL&) { AddPath(PickFolder()); RefreshInputs(); return 0; }
    LRESULT Destination(WORD, WORD, HWND, BOOL&)
    {
        auto folder = PickFolder();
        if (!folder.empty()) {
            m_directory = std::move(folder);
            SetDlgItemText(IDC_CONVERT_DESTINATION, m_directory.c_str());
            UpdateControls();
        }
        return 0;
    }

    void OpenFormatSettings(int item)
    {
        if (item < 0 || m_worker.joinable()) return;
        const auto index = m_formatList.GetItemData(item);
        const auto& show = m_formatSettings[index];
        if (!show) return;
        const auto result = show(m_hWnd);
        if (m_test) {
            m_test->settingsOpened = result == HRESULT_FROM_WIN32(ERROR_CANCELLED);
            return;
        }
        if (FAILED(result) && result != HRESULT_FROM_WIN32(ERROR_CANCELLED)) {
            ThemeManager::MessageBox(m_hWnd, Text(L"settings_failed", L"Could not open the conversion settings."),
                Text(L"title", L"Batch conversion"), MB_OK | MB_ICONERROR);
        }
    }

    LRESULT FormatClicked(int, LPNMHDR notification, BOOL&)
    {
        const auto* click = reinterpret_cast<const NMITEMACTIVATE*>(notification);
        RECT gear{};
        if (GearBounds(click->iItem, gear) && ::PtInRect(&gear, click->ptAction))
            OpenFormatSettings(click->iItem);
        return 0;
    }

    bool GearBounds(int item, RECT& rectangle) const
    {
        if (item < 0 || !m_formatSettings[m_formatList.GetItemData(item)]
            || !m_formatList.GetItemRect(item, &rectangle, LVIR_BOUNDS)) return false;
        const auto dpi = UiMetrics::DpiForWindow(m_formatList);
        const int rightPadding = UiMetrics::ScaleForDpi(8, dpi);
        const int buttonWidth = UiMetrics::ScaleForDpi(25, dpi);
        rectangle.right -= rightPadding;
        rectangle.left = rectangle.right - buttonWidth;
        return true;
    }

    LRESULT DrawFormats(int, LPNMHDR notification, BOOL&)
    {
        const auto& draw = *reinterpret_cast<const NMLVCUSTOMDRAW*>(notification);
        if (draw.nmcd.dwDrawStage == CDDS_PREPAINT) return CDRF_NOTIFYITEMDRAW;
        if (draw.nmcd.dwDrawStage == CDDS_ITEMPREPAINT) return CDRF_NOTIFYPOSTPAINT;
        if (draw.nmcd.dwDrawStage != CDDS_ITEMPOSTPAINT) return CDRF_DODEFAULT;

        RECT gear{};
        if (!GearBounds(static_cast<int>(draw.nmcd.dwItemSpec), gear)) return CDRF_DODEFAULT;
        const auto mask = FbeFormatGear::Select(UiMetrics::DpiForWindow(m_formatList));
        const int size = mask.size;
        const int x = (gear.left + gear.right - size) / 2;
        const int y = (gear.top + gear.bottom - size) / 2;
        auto tint = m_worker.joinable() ? ThemeManager::DisabledTextColor() : ThemeManager::TextColor();
        if (!m_worker.joinable() && (draw.nmcd.uItemState & CDIS_SELECTED) && ThemeManager::IsHighContrast())
            tint = ::GetSysColor(COLOR_HIGHLIGHTTEXT);
        // A hover update can repaint only part of the list's back buffer.
        // Read a freshly painted pixel that the glyph itself will cover.
        COLORREF background = CLR_INVALID;
        for (int i = 0; i < size * size && background == CLR_INVALID; ++i) {
            if (mask.alpha[i] != 255) continue;
            const int sampleX = x + i % size;
            const int sampleY = y + i / size;
            if (::PtVisible(draw.nmcd.hdc, sampleX, sampleY))
                background = ::GetPixel(draw.nmcd.hdc, sampleX, sampleY);
        }
        if (background != CLR_INVALID && EditorBackgrounds::HasLowTextContrast(tint, background)) {
            constexpr auto black = RGB(0, 0, 0);
            tint = EditorBackgrounds::HasLowTextContrast(black, background) ? RGB(255, 255, 255) : black;
        }
        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(info.bmiHeader);
        info.bmiHeader.biWidth = size;
        info.bmiHeader.biHeight = -size;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        void* bits = nullptr;
        CBitmap bitmap(::CreateDIBSection(draw.nmcd.hdc, &info, DIB_RGB_COLORS, &bits, nullptr, 0));
        CDC source(::CreateCompatibleDC(draw.nmcd.hdc));
        if (!bits || source.IsNull()) return CDRF_DODEFAULT;
        auto* pixels = static_cast<DWORD*>(bits);
        for (int i = 0; i < size * size; ++i) {
            const auto alpha = static_cast<DWORD>(mask.alpha[i]);
            pixels[i] = (alpha << 24) | ((GetRValue(tint) * alpha / 255) << 16)
                | ((GetGValue(tint) * alpha / 255) << 8) | (GetBValue(tint) * alpha / 255);
        }
        const auto previous = source.SelectBitmap(bitmap);
        const BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
        ::AlphaBlend(draw.nmcd.hdc, x, y, size, size, source, 0, 0, size, size, blend);
        source.SelectBitmap(previous);
        return CDRF_DODEFAULT;
    }

    LRESULT FormatEnter(int, LPNMHDR, BOOL&)
    {
        OpenFormatSettings(m_formatList.GetSelectedIndex());
        return 0;
    }

    LRESULT FormatTip(int, LPNMHDR notification, BOOL&)
    {
        auto* tip = reinterpret_cast<NMLVGETINFOTIP*>(notification);
        if (tip->iItem >= 0 && m_formatSettings[m_formatList.GetItemData(tip->iItem)]) {
            CString name(m_formats[m_formatList.GetItemData(tip->iItem)].id.c_str());
            name.MakeUpper();
            const CString text = name + L" — " + Text(L"format_settings", L"Format settings...");
            ::lstrcpynW(tip->pszText, text, tip->cchTextMax);
        }
        return 0;
    }

    LRESULT Remove(WORD, WORD, HWND, BOOL&)
    {
        if (m_finished) { m_finished = false; RefreshInputs(); return 0; }
        for (int i = m_list.GetItemCount() - 1; i >= 0; --i) {
            if (m_list.GetItemState(i, LVIS_SELECTED) & LVIS_SELECTED) m_inputs.erase(m_inputs.begin() + i);
        }
        RefreshInputs();
        return 0;
    }

    LRESULT Clear(WORD, WORD, HWND, BOOL&)
    {
        m_inputs.clear();
        m_finished = false;
        RefreshInputs();
        return 0;
    }

    bool CheckTestFormatPreview()
    {
        CString preview;
        m_list.GetItemText(0, 1, preview);
        if (m_direction == Direction::Import) {
            CString folder;
            m_list.GetItemText(1, 1, folder);
            return preview == L"EPUB" && folder.IsEmpty();
        }
        if (preview.Find(L"FB2 → ") != 0) return false;
        for (int item = 0; item < m_formatList.GetItemCount(); ++item)
            m_formatList.SetCheckState(item, FALSE);
        m_list.GetItemText(0, 1, preview);
        const bool passed = preview == L"FB2";
        for (int item = 0; item < m_formatList.GetItemCount(); ++item)
            m_formatList.SetCheckState(item, TRUE);
        return passed;
    }

    LRESULT Start(WORD, WORD, HWND, BOOL&)
    {
        if (m_worker.joinable() || m_inputs.empty()) return 0;
        if (m_test && !CheckTestFormatPreview()) {
            EndDialog(IDCANCEL);
            return 0;
        }
        if (m_test && m_direction == Direction::Import) {
            int epub = -1;
            int fb3WithoutSettings = -1;
            for (int item = 0; item < m_formatList.GetItemCount(); ++item) {
                const auto index = m_formatList.GetItemData(item);
                if (m_formats[index].id == L"epub" && m_formatSettings[index]) epub = item;
                if (m_formats[index].id == L"fb3" && !m_formatSettings[index]) fb3WithoutSettings = item;
                m_formatList.SetCheckState(item, FALSE);
            }
            const bool startDisabled = !GetDlgItem(IDC_CONVERT_START).IsWindowEnabled();
            RECT gear{};
            if (epub < 0 || fb3WithoutSettings < 0 || !startDisabled || !GearBounds(epub, gear)) {
                EndDialog(IDCANCEL);
                return 0;
            }
            m_formatList.SetItemState(fb3WithoutSettings, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
            NMITEMACTIVATE click{};
            click.hdr = {m_formatList.m_hWnd, IDC_CONVERT_FORMATS, NM_CLICK};
            click.iItem = epub;
            click.iSubItem = 0;
            click.ptAction = {(gear.left + gear.right) / 2, (gear.top + gear.bottom) / 2};
            SendMessage(WM_NOTIFY, IDC_CONVERT_FORMATS, reinterpret_cast<LPARAM>(&click));
            if (!m_test->settingsOpened || HasCheckedFormat()) {
                EndDialog(IDCANCEL);
                return 0;
            }
            for (int item = 0; item < m_formatList.GetItemCount(); ++item)
                m_formatList.SetCheckState(item, TRUE);
        }
        if (::GetFileAttributesW(m_workerPath.c_str()) == INVALID_FILE_ATTRIBUTES) {
            ThemeManager::MessageBox(m_hWnd, Text(L"missing_worker", L"FBEConvertCLI.exe could not be found."),
                Text(L"title", L"Batch conversion"), MB_OK | MB_ICONERROR);
            return 0;
        }
        PlanRequest request;
        request.direction = m_direction;
        request.inputs = m_inputs;
        request.placement = static_cast<Placement>(m_placement.GetCurSel());
        request.outputDirectory = request.placement != Placement::NextToSource ? m_directory : fs::path();
        request.conflict = static_cast<Conflict>(m_conflict.GetCurSel());
        request.recursive = IsDlgButtonChecked(IDC_CONVERT_RECURSIVE) == BST_CHECKED;
        for (int i = 0; i < m_formatList.GetItemCount(); ++i) {
            if (m_formatList.GetCheckState(i)) request.formats.push_back(m_formats[m_formatList.GetItemData(i)].id);
        }
        if (request.formats.empty()) return 0;
        m_cancel.store(false);
        m_done.store(false);
        m_failed = false;
        m_finished = false;
        m_hasReport = false;
        m_reportFile = TempReportPath();
        m_resultFolder = request.outputDirectory;
        m_visibleResults = 0;
        m_progress.clear();
        m_current.clear();
        m_total = 0;
        m_list.DeleteAllItems();
        SetDlgItemText(IDC_CONVERT_STATUS, Text(L"planning", L"Preparing the conversion jobs..."));
        try {
            m_worker = std::thread([this, request = std::move(request)] {
                try {
                    auto cancelled = [this] { return m_cancel.load(); };
                    auto plan = BuildPlan(m_formats, request, cancelled);
                    { const std::lock_guard lock(m_progressMutex); m_total = plan.jobs.size(); }
                    const auto replace = request.conflict == Conflict::Replace;
                    m_report = RunPlan(std::move(plan), {
                        [this, replace, &cancelled](const Job& job) {
                            return RunIsolatedConversion(m_workerPath, job, replace, cancelled);
                        }, cancelled,
                        [this](const RunReport& report, const Job* current) {
                            const std::lock_guard lock(m_progressMutex);
                            m_current = current ? current->source.native() : L"";
                            m_progress.insert(m_progress.end(), report.results.begin()
                                + static_cast<std::ptrdiff_t>(m_progress.size()),
                                report.results.end());
                        }
                    }, false);
                    m_hasReport = !m_reportFile.empty() && SUCCEEDED(WriteReport(m_report, ReportFormat::Html, m_reportFile));
                } catch (...) {
                    m_failed = true;
                }
                m_done.store(true);
            });
        } catch (const std::system_error&) {
            m_reportFile.clear();
            RefreshInputs();
            return 0;
        }
        SetTimer(1, 150);
        UpdateControls();
        return 0;
    }

    bool CheckTestErrorDetails()
    {
        for (size_t index = 0; index < m_report.results.size(); ++index) {
            const auto& result = m_report.results[index];
            if (result.job.source.filename() != L"damaged.epub" || result.execution.outcome != Outcome::Error)
                continue;
            const int row = static_cast<int>(index);
            RECT statusCell{};
            if (!m_list.EnsureVisible(row, FALSE) || !m_list.GetSubItemRect(row, 2, LVIR_BOUNDS, &statusCell))
                return false;
            m_list.SetItemState(-1, 0, LVIS_SELECTED);
            int inspected = 0;
            const auto inspectDetails = [&inspected](HWND dialog) {
                CString message;
                CWindow(dialog).GetDlgItemText(IDC_CONVERT_DETAILS_TEXT, message);
                if (message.Find(L"damaged.epub") >= 0
                    && message.Find(L"Оглавление ZIP-архива EPUB повреждено или неполно.") >= 0)
                    ++inspected;
                ::PostMessageW(dialog, WM_COMMAND, IDOK, 0);
            };
            struct ResetInspection {
                TestDriver& test;
                ~ResetInspection() noexcept { test.inspectDetails = nullptr; }
            };
            // Exercise the cleanup on unwind before opening either real detail dialog.
            struct InspectionFailure {};
            bool rejected = false;
            try {
                ResetInspection reset{*m_test};
                m_test->inspectDetails = inspectDetails;
                throw InspectionFailure{};
            } catch (const InspectionFailure&) { rejected = !m_test->inspectDetails; }
            if (!rejected) return false;
            ResetInspection reset{*m_test};
            m_test->inspectDetails = inspectDetails;
            NMITEMACTIVATE click{};
            click.hdr = {m_list.m_hWnd, IDC_CONVERT_BOOKS, NM_DBLCLK};
            click.iItem = -1;
            click.iSubItem = 2;
            click.ptAction = {(statusCell.left + statusCell.right) / 2, (statusCell.top + statusCell.bottom) / 2};
            SendMessage(WM_NOTIFY, IDC_CONVERT_BOOKS, reinterpret_cast<LPARAM>(&click));
            const bool openedByDoubleClick = inspected == 1;

            m_list.SetItemState(row, LVIS_SELECTED, LVIS_SELECTED);
            const bool detailsEnabled = GetDlgItem(IDC_CONVERT_DETAILS).IsWindowEnabled();
            if (detailsEnabled) SendMessage(WM_COMMAND, IDC_CONVERT_DETAILS);
            m_test->inspectDetails = {};
            m_list.SetItemState(row, 0, LVIS_SELECTED);
            return openedByDoubleClick && detailsEnabled && inspected == 2;
        }
        return false;
    }

    bool CheckTestHighlightedGear()
    {
        RECT gear{};
        int item = 0;
        if (m_direction == Direction::Export) {
            while (item < m_formatList.GetItemCount()
                && m_formats[m_formatList.GetItemData(item)].id != L"html") ++item;
        }
        while (item < m_formatList.GetItemCount() && !GearBounds(item, gear)) ++item;
        if (item == m_formatList.GetItemCount()) return false;
        m_formatList.SetItemState(item, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
        m_formatList.SetFocus();

        CRect client;
        m_formatList.GetClientRect(&client);
        CClientDC window(m_formatList);
        CDC image(::CreateCompatibleDC(window));
        CBitmap bitmap(::CreateCompatibleBitmap(window, client.Width(), client.Height()));
        if (image.IsNull() || bitmap.IsNull()) return false;
        const auto previous = image.SelectBitmap(bitmap);
        const auto mask = FbeFormatGear::Select(UiMetrics::DpiForWindow(m_formatList));
        const int x = (gear.left + gear.right - mask.size) / 2;
        const int y = (gear.top + gear.bottom - mask.size) / 2;
        bool readable = true;
        for (const int hotItem : {item, -1, item}) {
            m_formatList.SendMessage(LVM_SETHOTITEM, hotItem);
            const BOOL captured = ::PrintWindow(m_formatList, image, PW_CLIENTONLY);
            const auto background = ::GetPixel(image, x - 1, y + mask.size / 2);
            if (!captured || background == CLR_INVALID) { readable = false; break; }
            // Repaint just the glyph, leaving the adjacent back-buffer pixel stale.
            const int saved = image.SaveDC();
            if (!saved) { readable = false; break; }
            ::SetPixelV(image, x - 1, y + mask.size / 2, RGB(0, 0, 0));
            image.IntersectClipRect(x, y, x + mask.size, y + mask.size);
            const BOOL repainted = ::PrintWindow(m_formatList, image, PW_CLIENTONLY);
            image.RestoreDC(saved);
            if (!repainted) { readable = false; break; }
            for (int i = 0; i < mask.size * mask.size; ++i) {
                if (mask.alpha[i] != 255) continue;
                const auto pixel = ::GetPixel(image, x + i % mask.size, y + i / mask.size);
                if (pixel == CLR_INVALID || EditorBackgrounds::HasLowTextContrast(pixel, background)) {
                    readable = false;
                    break;
                }
            }
            if (!readable) break;
        }
        image.SelectBitmap(previous);
        return readable;
    }

    LRESULT Poll(UINT, WPARAM, LPARAM, BOOL&)
    {
        const bool finished = m_done.load();
        std::vector<Result> recent;
        std::wstring active;
        size_t total = 0;
        {
            const std::lock_guard lock(m_progressMutex);
            recent.assign(m_progress.begin() + static_cast<std::ptrdiff_t>(m_visibleResults), m_progress.end());
            m_visibleResults = m_progress.size();
            active = m_current;
            total = m_total;
        }
        for (const auto& result : recent) {
            const int row = m_list.GetItemCount();
            m_list.AddItem(row, 0, result.job.source.filename().c_str());
            m_list.AddItem(row, 1, (result.job.sourceFormat + L" → " + result.job.targetFormat).c_str());
            m_list.AddItem(row, 2, ResultText(result.execution.outcome));
            m_list.AddItem(row, 3, result.job.source.c_str());
        }
        const auto complete = static_cast<unsigned>(m_visibleResults);
        SendDlgItemMessage(IDC_CONVERT_PROGRESS, PBM_SETRANGE32, 0,
            static_cast<LPARAM>(static_cast<unsigned>(total ? total : 1)));
        SendDlgItemMessage(IDC_CONVERT_PROGRESS, PBM_SETPOS, complete, 0);
        SetDlgItemText(IDC_CONVERT_CURRENT, active.c_str());
        if (!finished) {
            CString status;
            status.Format(Text(L"working", L"Processed %u of %u"), complete, static_cast<unsigned>(total));
            SetDlgItemText(IDC_CONVERT_STATUS, status);
            return 0;
        }
        m_worker.join();
        KillTimer(1);
        m_finished = !m_failed;
        if (!m_hasReport) m_reportFile.clear();
        for (const auto& diagnostic : m_report.diagnostics) {
            const int row = m_list.GetItemCount();
            m_list.AddItem(row, 0, diagnostic.path.filename().c_str());
            const auto reason = diagnostic.issue == Issue::UnsupportedFormat
                ? Text(L"unsupported", L"Unsupported format") : Text(L"unavailable", L"Could not use file or folder");
            m_list.AddItem(row, 2, reason);
            m_list.AddItem(row, 3, diagnostic.path.c_str());
        }
        unsigned success = 0, warnings = 0, skipped = 0, errors = static_cast<unsigned>(m_report.diagnostics.size());
        for (const auto& result : m_report.results) {
            switch (result.execution.outcome) {
            case Outcome::Success: ++success; break;
            case Outcome::Warning: ++warnings; break;
            case Outcome::Skipped: ++skipped; break;
            case Outcome::Error: ++errors; break;
            default: break;
            }
            if (m_resultFolder.empty() && (result.execution.outcome == Outcome::Success
                || result.execution.outcome == Outcome::Warning)) m_resultFolder = result.job.destination.parent_path();
        }
        CString status;
        status.Format(Text(L"summary", L"Completed: %u   Warnings: %u   Errors: %u   Skipped: %u"),
            success, warnings, errors, skipped);
        SetDlgItemText(IDC_CONVERT_STATUS, m_failed ? Text(L"failed", L"Could not finish the batch.") : status);
        if (m_report.cancelled) SetDlgItemText(IDC_CONVERT_CURRENT, ResultText(Outcome::Cancelled));
        UpdateControls();
        if (m_test) {
            const unsigned expectedErrors = m_direction == Direction::Import ? 1 : 0;
            m_test->passed = !m_failed && errors == expectedErrors && !skipped && !m_report.cancelled && m_hasReport
                && m_report.results.size() == m_test->expected + expectedErrors && success + warnings == m_test->expected;
            if (m_test->passed && expectedErrors) m_test->passed = CheckTestErrorDetails();
            if (m_test->passed) m_test->passed = CheckTestHighlightedGear();
            if (m_test->capture) m_test->passed = m_test->capture(m_hWnd) && m_test->passed;
            EndDialog(IDOK);
        }
        return 0;
    }

    void OpenPath(const fs::path& path)
    {
        if (!path.empty()) ::ShellExecuteW(m_hWnd, L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    }

    LRESULT Reveal(WORD, WORD, HWND, BOOL&) { OpenPath(m_resultFolder); return 0; }
    LRESULT OpenReport(WORD, WORD, HWND, BOOL&) { OpenPath(m_reportFile); return 0; }

    LRESULT SaveReport(WORD, WORD, HWND, BOOL&)
    {
        const COMDLG_FILTERSPEC filters[] = {{L"HTML", L"*.html"}, {L"CSV", L"*.csv"}, {L"JSON", L"*.json"}};
        ModernFileDialog::Request request;
        request.save = request.pathMustExist = true;
        request.defaultExtension = L"html";
        request.initialFileName = L"FBE conversion report.html";
        request.filters = filters;
        request.filterCount = _countof(filters);
        request.filterIndex = 1;
        const auto result = ModernFileDialog::Show(m_hWnd, request);
        if (result.paths.empty()) return 0;
        const auto format = result.filterIndex == 2 ? ReportFormat::Csv
            : result.filterIndex == 3 ? ReportFormat::Json : ReportFormat::Html;
        if (FAILED(WriteReport(m_report, format, result.paths.front())))
            ThemeManager::MessageBox(m_hWnd, Text(L"report_failed", L"Could not save the report. Choose a new file name."),
                Text(L"title", L"Batch conversion"), MB_OK | MB_ICONERROR);
        return 0;
    }

    LRESULT Close(WORD, WORD, HWND, BOOL&)
    {
        if (m_worker.joinable()) m_cancel.store(true);
        else {
            if (FAILED(SavePreferences()))
                ThemeManager::MessageBox(m_hWnd, Text(L"save-preferences-failed", L"Could not save batch preferences."),
                    Text(L"title", L"Batch conversion"), MB_OK | MB_ICONWARNING);
            EndDialog(IDCANCEL);
        }
        return 0;
    }

    LRESULT CloseWindow(UINT, WPARAM, LPARAM, BOOL& handled)
    {
        return Close(0, IDCANCEL, nullptr, handled);
    }
};

}

void ShowBatchConversion(HWND owner, Direction direction, const std::vector<Format>& formats,
    std::vector<fs::path> inputs, const fs::path& worker, const FindFormatSettings& findSettings)
{
    BatchDialog dialog(direction, formats, std::move(inputs), worker, findSettings);
    dialog.DoModal(owner);
}

bool TestBatchConversion(HWND owner, Direction direction, const std::vector<Format>& formats,
    const fs::path& input, const fs::path& outputFolder, const fs::path& worker,
    const FindFormatSettings& findSettings, const std::function<bool(HWND)>& capture)
{
    const auto expected = direction == Direction::Import ? 2 : 4;
    TestDriver driver{outputFolder, capture, static_cast<size_t>(expected)};
    std::vector<fs::path> inputs{input};
    if (direction == Direction::Import) inputs.insert(inputs.begin(), input / L"fixture.epub");
    BatchDialog preferences(direction, formats, {}, worker, findSettings, &driver);
    if (preferences.DoModal(owner) != IDCANCEL || driver.savedSize.cx == 0) return false;
    driver.savePreferences = false;
    BatchDialog dialog(direction, formats, std::move(inputs), worker, findSettings, &driver);
    dialog.DoModal(owner);
    return driver.passed;
}

}
