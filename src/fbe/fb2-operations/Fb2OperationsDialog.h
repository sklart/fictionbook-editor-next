#pragma once

#include <windows.h>
#include <functional>
#include <string>

namespace Fb2Operations
{
bool TryRunBatchCommandLine(int& exitCode);

// An empty return value means the dialog closed without a request to open a result.
std::wstring ShowDialog(HWND owner, bool split, const std::wstring& snapshotXml,
    const std::wstring& snapshotPath, bool unsavedSnapshot, const std::wstring& snapshotArchiveMember,
    const std::wstring& schemaPath, const std::wstring& settingsDir);

// Internal test entry point used only by the editor's runtime test scenario.
bool TestDialogHelpers();
bool TestBatchDirectoryChanges(const std::wstring& folder, const std::wstring& schemaPath);
using DialogCapture = std::function<bool(HWND, LPCWSTR)>;
bool TestDialogLayout(HWND owner, bool split, std::wstring& failure, const DialogCapture& capture = {},
    const std::wstring& splitXml = {});
bool TestMergeLinkReviewDialog(HWND owner, const std::wstring& broken, const std::wstring& valid,
    const std::wstring& schema, const DialogCapture& capture = {});
bool TestSourceListDialog(HWND owner, const std::wstring& folder, const std::wstring& invalid, const DialogCapture& capture = {});
bool TestFolderDialog(HWND owner, const std::wstring& root, const std::wstring& valid,
    const std::wstring& invalid, const std::wstring& brokenLink, const std::wstring& archive,
    const std::wstring& schema, const DialogCapture& capture = {});
bool TestBatchDialog(HWND owner, const std::wstring& folder, const std::wstring& schemaPath,
    const std::wstring& firstXml, const std::wstring& secondXml);
bool TestSplitDialog(HWND owner, const std::wstring& sourceXml, const std::wstring& schemaPath, const std::wstring& testSettings);
bool TestSplitPatternHistory(HWND owner, const std::wstring& testSettings);
}
