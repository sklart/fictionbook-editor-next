#pragma once
#include <atlhost.h>
#include "../../resource.h"
#include "SettingsPageLifecycle.h"
#include "SettingsTooltips.h"

class CSettingsCommonPage : public CAxDialogImpl<CSettingsCommonPage>, public ISettingsPage
{
    CComboBox m_language, m_genreCatalog, m_defaultEncoding, m_updateChannel;
    CButton m_keepEncoding, m_restorePosition;
    CSettingsTooltips m_tooltips;
    CString m_metadataSnapshot;
    void FitLocalizedLayout();
    void RefreshMetadataStatus();
    LRESULT OnImportMetadata(WORD, WORD, HWND, BOOL&);
    LRESULT OnResetMetadata(WORD, WORD, HWND, BOOL&);
public:
    enum { IDD = IDD_SETTINGS_COMMON };
    BEGIN_MSG_MAP(CSettingsCommonPage)
        MESSAGE_HANDLER(WM_INITDIALOG, OnInitDialog)
        COMMAND_HANDLER(IDOK, BN_CLICKED, OnClickedOK)
        COMMAND_HANDLER(IDCANCEL, BN_CLICKED, OnClickedCancel)
        COMMAND_HANDLER(IDC_NEW_METADATA_IMPORT, BN_CLICKED, OnImportMetadata)
        COMMAND_HANDLER(IDC_NEW_METADATA_RESET, BN_CLICKED, OnResetMetadata)
        CHAIN_MSG_MAP(CAxDialogImpl<CSettingsCommonPage>)
    END_MSG_MAP()
    LRESULT OnInitDialog(UINT, WPARAM, LPARAM, BOOL&);
    LRESULT OnClickedOK(WORD, WORD, HWND, BOOL&) { return ForwardSettingsDialogCommand(m_hWnd, IDOK); }
    LRESULT OnClickedCancel(WORD, WORD, HWND, BOOL&) { return ForwardSettingsDialogCommand(m_hWnd, IDCANCEL); }
    bool Validate() override { return true; }
    void Commit() override;
    bool CancelChanges() override { return true; }
};
