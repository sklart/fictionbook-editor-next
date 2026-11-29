#pragma once

#include <windows.h>
#include <string>

namespace Fb2Operations
{
bool TryRunBatchCommandLine(int& exitCode);

// An empty return value means the dialog closed without a request to open a result.
std::wstring ShowDialog(HWND owner, bool split, const std::wstring& snapshotXml,
    const std::wstring& snapshotPath, const std::wstring& schemaPath,
    const std::wstring& settingsDir);

// Internal test entry point used only by the editor's runtime test scenario.
bool TestDialogHelpers();
bool TestBatchDirectoryChanges(const std::wstring& folder, const std::wstring& schemaPath);
bool TestDialogLayout(HWND owner, bool split, std::wstring& failure);
bool TestSourceListDialog(HWND owner, const std::wstring& folder, const std::wstring& invalid);
bool TestBatchDialog(HWND owner, const std::wstring& folder, const std::wstring& schemaPath,
    const std::wstring& firstXml, const std::wstring& secondXml);
bool TestSplitDialog(HWND owner, const std::wstring& sourceXml, const std::wstring& schemaPath, const std::wstring& testSettings);
}
