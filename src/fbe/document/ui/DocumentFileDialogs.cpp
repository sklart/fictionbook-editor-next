#include "stdafx.h"
#include "DocumentFileDialogs.h"
#include "..\..\..\common\ModernFileDialog.h"
#include "..\..\StartupTrace.h"
#include "..\..\RuntimeLocalization.h"
#include "..\..\testing\RuntimeTestScenarioMode.h"
#include "..\..\testing\FileCloseSaveDialogProbe.h"
#include <filesystem>

namespace DocumentFileDialogs
{
	OpenResult ShowOpen(HWND owner)
	{
		const CString booksAndArchives = FbeLoadRuntimeStringByKey(L"fbe.file_filter.books_archives", L"Books and archives");
		const CString books = FbeLoadRuntimeStringByKey(L"fbe.file_filter.books", L"FictionBook books");
		const CString archives = FbeLoadRuntimeStringByKey(L"fbe.file_filter.archives", L"Archives");
		const CString allFiles = FbeLoadRuntimeStringByKey(L"fbe.file_filter.all", L"All files");
		const COMDLG_FILTERSPEC filters[] = {{booksAndArchives, L"*.fb2;*.fbd;*.zip;*.rar"}, {books, L"*.fb2;*.fbd"}, {archives, L"*.zip;*.rar"}, {allFiles, L"*.*"}};
		ModernFileDialog::Request request; request.fileMustExist = true; request.pathMustExist = true; request.defaultExtension = L"fb2"; request.filters = filters; request.filterCount = _countof(filters); request.filterIndex = 1;
		FileCloseSaveDialogProbe::Events probe;
		if (RuntimeTests::IsScenario(L"body-theme-runtime") && FileCloseSaveDialogProbe::Current().active) request.events = &probe;
		const ModernFileDialog::Result result = ModernFileDialog::Show(owner, request);
		if (result.outcome == ModernFileDialog::Outcome::Failed) StartupTrace::HResult(L"file-dialog", L"FD101", result.error, L"Open FictionBook dialog");
		OpenResult open; if (result.outcome == ModernFileDialog::Outcome::Accepted) { open.accepted = true; open.path = result.paths.front().c_str(); } return open;
	}

	SaveResult ShowSave(HWND owner, const SaveRequest& input)
	{
		const bool nativeRecoveryProbe = RuntimeTests::IsScenario(L"normal-recovery-verify") && FileCloseSaveDialogProbe::Current().active;
		if (RuntimeTests::IsScenario(L"save-as-mru-runtime") || (RuntimeTests::IsScenario(L"normal-recovery-verify") && !nativeRecoveryProbe))
		{
			SaveResult result; wchar_t testPath[MAX_PATH] = {};
			const DWORD length = ::GetEnvironmentVariable(L"FBE_NEXT_TEST_SAVE_PATH", testPath, _countof(testPath));
			if (length > 0 && length < _countof(testPath)) { result.accepted = true; result.path = CString(testPath); result.encoding = input.selectedEncoding; result.documentType = ResolveFictionBookTargetType(result.path, input.currentFileName); }
			return result;
		}
		const CString fb2 = FbeLoadRuntimeStringByKey(L"fbe.file_filter.fb2", L"FictionBook book");
		const CString fbd = FbeLoadRuntimeStringByKey(L"fbe.file_filter.fbd", L"FictionBook description");
		const CString allFiles = FbeLoadRuntimeStringByKey(L"fbe.file_filter.all", L"All files");
		const COMDLG_FILTERSPEC filters[] = {{fb2, L"*.fb2"}, {fbd, L"*.fbd"}, {allFiles, L"*.*"}};
		CString selectedEncoding(input.selectedEncoding);
		ModernFileDialog::Request request;
		request.save = true;
		request.pathMustExist = true;
		request.overwritePrompt = true;
		request.defaultExtension = L"fb2";
		const std::filesystem::path suggestedPath(input.initialFileName.GetString());
		request.initialFileName = suggestedPath.filename().native();
		request.initialFolder = suggestedPath.parent_path().native();
		request.filters = filters;
		request.filterCount = _countof(filters);
		request.filterIndex = IsFbdFile(input.initialFileName) ? 2 : 1;
		request.customize = [&input, &selectedEncoding](IFileDialogCustomize* customize) -> HRESULT { const DWORD controlId = 1001; HRESULT hr = customize->AddComboBox(controlId); if (FAILED(hr)) return hr; hr = customize->SetControlLabel(controlId, FbeLoadRuntimeStringByKey(L"fbe.save_as.encoding", L"Encoding:").GetString()); if (FAILED(hr)) return hr; int index = 0, selectedIndex = 0; CString remaining(input.encodingList); while (!remaining.IsEmpty()) { const int comma = remaining.Find(L','); const CString item = comma >= 0 ? remaining.Left(comma) : remaining; remaining = comma >= 0 ? remaining.Mid(comma + 1) : CString(); if (!item.IsEmpty()) { customize->AddControlItem(controlId, ++index, item); if (item == selectedEncoding) selectedIndex = index; } } return customize->SetSelectedControlItem(controlId, selectedIndex ? selectedIndex : 1); };
		request.readCustomization = [&input, &selectedEncoding](IFileDialogCustomize* customize) { DWORD selected = 0; if (!customize || FAILED(customize->GetSelectedControlItem(1001, &selected))) return; int index = 0; CString remaining(input.encodingList); while (!remaining.IsEmpty()) { const int comma = remaining.Find(L','); const CString item = comma >= 0 ? remaining.Left(comma) : remaining; remaining = comma >= 0 ? remaining.Mid(comma + 1) : CString(); if (!item.IsEmpty() && ++index == static_cast<int>(selected)) { selectedEncoding = item; return; } } };
		FileCloseSaveDialogProbe::Events probe;
		if (nativeRecoveryProbe || (RuntimeTests::IsScenario(L"file-close-runtime") && FileCloseSaveDialogProbe::Current().active)) request.events = &probe;
		const ModernFileDialog::Result dialogResult = ModernFileDialog::Show(owner, request);
		SaveResult result;
		if (dialogResult.outcome == ModernFileDialog::Outcome::Failed) {
			result.error = dialogResult.error;
			StartupTrace::HResult(L"file-dialog", L"FD102", result.error, L"Save FictionBook dialog");
		}
		if (dialogResult.outcome == ModernFileDialog::Outcome::Accepted) { result.accepted = true; result.encoding = selectedEncoding; result.documentType = dialogResult.filterIndex == 2 ? FictionBookFileType::Fbd : dialogResult.filterIndex == 1 ? FictionBookFileType::Fb2 : ResolveFictionBookTargetType(CString(), input.currentFileName); result.path = AddFictionBookExtensionIfMissing(CString(dialogResult.paths.front().c_str()), result.documentType); }
		return result;
	}
}
