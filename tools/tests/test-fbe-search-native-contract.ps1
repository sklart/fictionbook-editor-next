[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$source = Get-Content -Raw -LiteralPath (Join-Path $repoRoot 'src\fbe\FBEview.cpp')
$header = Get-Content -Raw -LiteralPath (Join-Path $repoRoot 'src\fbe\FBEview.h')
$scintillaRegexHeader = Get-Content -Raw -LiteralPath (Join-Path $repoRoot 'src\fbe\search\ScintillaRegexSearch.h')
$scintillaRegexSource = Get-Content -Raw -LiteralPath (Join-Path $repoRoot 'src\fbe\search\ScintillaRegexSearch.cpp')
$controller = Get-Content -Raw -LiteralPath (Join-Path $repoRoot 'src\fbe\search\DesignSearchController.cpp')
$dialog = Get-Content -Raw -LiteralPath (Join-Path $repoRoot 'src\fbe\SearchReplace.h')
$pane = Get-Content -Raw -LiteralPath (Join-Path $repoRoot 'src\fbe\FindResultsPane.cpp')
$frame = Get-Content -Raw -LiteralPath (Join-Path $repoRoot 'src\fbe\mainfrm.cpp')
$parser = Get-Content -Raw -LiteralPath (Join-Path $repoRoot 'src\fbe\search\ReplacementParser.cpp')
$snapshot = Get-Content -Raw -LiteralPath (Join-Path $repoRoot 'src\fbe\search\SearchTextSnapshot.cpp')
$regexBackend = Get-Content -Raw -LiteralPath (Join-Path $repoRoot 'src\fbe\search\RegexBackend.h')

function Assert-Contains([string]$text, [string]$pattern, [string]$description) {
    if ($text -notmatch $pattern) { throw "Missing $description." }
}

function Assert-NotContains([string]$text, [string]$pattern, [string]$description) {
    if ($text -match $pattern) { throw "Unexpected $description." }
}

Assert-Contains $controller 'm_lastZeroLengthQuery' 'zero-length query identity'
Assert-Contains $source 'PrepareZeroLengthSearch\(query\)' 'zero-length criteria reset delegation'
Assert-Contains $controller 'HasSameSearchCriteria\(m_lastZeroLengthQuery, query\)' 'zero-length criteria reset'
Assert-Contains $controller 'TryGetZeroLengthContinuation[\s\S]{0,800}compareEndPoints' 'zero-length continuation validated against the live caret'
Assert-Contains $source 'CanReuseDocumentSearch\(query, generation\)' 'cached Find Next decision'
Assert-Contains $source 'GetSession\(\)\.IsValidFor\(generation\)' 'cached session generation validation'
Assert-Contains $source 'GetResults\(\)\.IsValidFor\(generation\)' 'cached results generation validation'
Assert-Contains $source 'openingReplace = !m_replace_dlg \|\| !m_replace_dlg->IsValid\(\)' 'Replace reopen detection'
Assert-Contains $source 'm_design_search\.ClearReplacePreview\(\)' 'Replace preview reset on reopen'
$openReplace = [regex]::Match($source, '(?ms)^LRESULT CFBEView::OnReplace\(.*?^}').Value
Assert-NotContains $openReplace 'm_fo\.scope = AU::Search::SearchScope::WholeDocument' 'Replace must not discard Find scope on open'
Assert-NotContains $openReplace 'm_fo\.unicodeProperties = false' 'Replace must not discard UCP on open'
Assert-Contains $source 'return DoSearchNative\(fMore, AU::Search::SearchMode::Regex\);' 'native regex Find Next'
Assert-NotContains $source 'DoSearchNative\(fMore, AU::Search::SearchMode::Regex\);\s*/\*\s*Legacy implementation' 'unreachable legacy regexp implementation'
Assert-NotContains $source 'GetReplStr\(' 'replacement parser copy in FBEview'
Assert-Contains $source 'AU::Search::ExpandRegexReplacement' 'FBE uses the production replacement parser'
Assert-Contains $parser 'Empty and nonparticipating captures are intentional empty output' 'empty capture replacement semantics'
Assert-Contains $parser 'CloseRun\(result, activeFlags, activeStart, formatting\)' 'format runs close at mode changes'
Assert-Contains $parser 'ReplacementFormatStrong' 'production strong formatting run'
Assert-Contains $snapshot 'explicit anchor for an empty source paragraph' 'mapped zero-length paragraph anchor'
Assert-Contains $frame 'SCI_SETSTATUS, SC_STATUS_OK' 'Source search resets Scintilla status'
Assert-Contains $frame 'SCI_GETSTATUS' 'Source search reads Scintilla status'
Assert-Contains $source 'fbe\.regex\.error\.source' 'Source regexp error is localized'
Assert-NotContains $frame 'num_pat_nbsp|num_rep_nbsp' 'NBSP byte-offset correction arithmetic'
Assert-Contains $frame 'const int resume = matchlen == 0 \? static_cast<int>\(m_source\.SendMessage\(SCI_GETTARGETEND\)\)[\s\S]*?last_match = matchlen == 0 \? ScintillaPositionAfter\(m_source, resume\)' 'Source Replace All advances zero-length matches through SCI_POSITIONAFTER'
Assert-Contains $source 'skipCurrentZeroLength[\s\S]*?const int nextPosition = rev \? guardBoundary : ScintillaPositionAfter\(src, guardBoundary\)' 'Source Find starts reverse filtering at the protected boundary and advances forward through SCI_POSITIONAFTER'
Assert-Contains $source 'exhaustedZeroLengthPosition = !rev && nextPosition == guardBoundary' 'Source recognizes exhausted zero-length document boundaries without suppressing reverse guard filtering'
Assert-Contains $source '!exhaustedZeroLengthPosition && \(p1 != p2 \|\| \(m_fo\.fRegexp && !rev && p1 != p3\)\)' 'Source allows a forward regex match at EOF unless the guard already protects EOF'
Assert-Contains $source 'repeatedPosition = ::SendMessage\(src, SCI_SEARCHINTARGET, len, \(LPARAM\)tmp\.data\(\)\) == previousPosition &&\s*::SendMessage\(src, SCI_GETTARGETEND, 0, 0\) == previousPosition' 'Source revalidates the old zero-length hit before skipping or restoring it'
Assert-Contains $source 'zeroLengthGuardStart, int zeroLengthGuardEnd' 'Source Find receives the replaced zero-length guard interval'
Assert-Contains $source 'isProtectedZeroLengthHit' 'Source wrap recognizes a replaced internal zero-length hit'
Assert-Contains $source 'hitStart >= zeroLengthGuardFirst && hitStart <= zeroLengthGuardLast' 'Source protects the complete zero-length source-to-result interval'
Assert-Contains $source 'guardBoundary = rev \? zeroLengthGuardFirst : zeroLengthGuardLast' 'Source starts reverse and forward searches from the respective guard boundary'
Assert-Contains $source 'skipProtectedZeroLengthHits\(p2\)' 'Source rejects protected hits from the initial Scintilla result'
Assert-Contains $source 'const int wrapEnd = m_fo\.fRegexp \? p2 : p1' 'Source regex wrap retains complete lookahead context'
Assert-Contains $source 'skipProtectedZeroLengthHits\(wrapEnd\)' 'Source rejects protected hits after wrap'
Assert-Contains $source 'ret == -1 || isProtectedZeroLengthHit\(\)' 'Source reverse guard invokes the line fallback after a protected hit or an ordinary reverse miss'
Assert-NotContains $header 'FindPreviousSkippingZeroLengthGuard' 'Source view must not own the reverse zero-length fallback'
Assert-NotContains $source 'bool CFBEView::FindPreviousSkippingZeroLengthGuard' 'Source view must not define the reverse zero-length fallback'
Assert-Contains $scintillaRegexHeader 'FindPreviousSkippingZeroLengthGuard' 'shared reverse zero-length fallback declaration'
Assert-Contains $scintillaRegexSource 'bool FindPreviousSkippingZeroLengthGuard' 'shared reverse zero-length fallback definition'
Assert-Contains $scintillaRegexSource 'SCI_LINEFROMPOSITION, zeroLengthGuardFirst' 'shared reverse fallback obtains the protected anchor line through Scintilla'
Assert-Contains $scintillaRegexSource 'SCI_POSITIONFROMLINE, guardLine' 'shared reverse fallback obtains the protected line start through Scintilla'
Assert-Contains $scintillaRegexSource 'SCI_GETLINEENDPOSITION, guardLine' 'shared reverse fallback obtains the protected line end through Scintilla'
Assert-Contains $scintillaRegexSource 'scanBegin = \(std::max\)\(lineStart, rangeEnd\)' 'shared reverse fallback begins within the protected anchor line and reverse range'
Assert-Contains $scintillaRegexSource 'int scanStart = scanBegin' 'shared reverse fallback scans only the protected anchor line'
Assert-Contains $scintillaRegexSource 'foundStart < zeroLengthGuardFirst && foundEnd <= zeroLengthGuardFirst' 'shared reverse fallback selects only results before the protected guard'
Assert-NotContains $scintillaRegexSource 'int scanStart = rangeEnd' 'shared reverse fallback must not rescan the document prefix'
Assert-Contains $scintillaRegexSource 'SCI_GETLINEENDPOSITION, guardLine - 1' 'shared reverse fallback starts at the preceding logical line end, including an empty first line'
Assert-Contains $scintillaRegexSource 'return search\(previousLineEnd, rangeEnd\)' 'shared reverse fallback resumes ordinary reverse search before the previous line'
Assert-Contains $source 'AU::Search::FindPreviousSkippingZeroLengthGuard\(src, flags, tmp\.data\(\)' 'Source Find delegates reverse guard filtering to the shared helper'
Assert-Contains $frame 'm_zero_length_guard_start = zeroLengthGuardStart' 'Source Replace records the original zero-length anchor'
Assert-Contains $frame 'm_zero_length_guard_end = resume' 'Source Replace records the post-replacement zero-length anchor'
Assert-Contains $source 'const CString& searchPattern = m_fo\.pattern;\s*DWORD\s+len=::WideCharToMultiByte\(CP_UTF8,0, searchPattern' 'Source Find encodes the exact pattern'
Assert-Contains $frame 'const CString& patternText = m_view->m_fo\.pattern;\s*const CString& replacementText = m_view->m_fo\.replacement;\s*int patlen = 0;\s*ScopedMallocChar pattern\(AU::ToUtf8\(patternText, patlen\)\);[\s\S]*?ScopedMallocChar replacement\(AU::ToUtf8\(replacementText, replen\)\)' 'Source Replace All encodes the exact pattern and replacement'
Assert-Contains $source 'CheckReplacementRange' 'production replacement preflight'
Assert-Contains $source 'fbe\.replace\.cross_paragraph' 'clear cross-paragraph replacement error'
Assert-Contains $source 'const std::size_t count = m_design_search\.Coordinator\(\)\.GetResults\(\)\.GetCount\(\);\s*if \(count == 0\)\s*return 0;' 'GlobalReplace does not open an empty mutation path'
Assert-Contains $source 'if \(mutationApplied\)\s*AdvanceSearchDocumentGeneration\(\);' 'failed replacement advances semantic generation only after a real DOM mutation'
Assert-Contains $header 'CString\s+m_last_search_error' 'native search diagnostic channel'
Assert-Contains $source 'm_last_search_error\s*=\s*nativeError\.c_str\(\)' 'PCRE2 diagnostic retained by native Find'
Assert-Contains $dialog 'LastSearchError\(\)\.IsEmpty\(\)' 'Find Next checks the actual regexp diagnostic'
Assert-Contains $dialog 'LastSearchErrorIsRegexp\(\)' 'Find Next reserves modal diagnostics for real regexp failures'
Assert-Contains $dialog '::MessageBox\(m_hWnd, m_view->LastSearchError\(\)' 'Find Next shows the actual regexp diagnostic'
Assert-Contains $source 'm_last_search_error_is_regexp = expressionError' 'scope-state and mapping failures are not classified as regexp errors'
Assert-Contains $source 'Coordinator\(\)\.Rebuild\(Document\(\), generation, query, errorText, &range\)[\s\S]*?\*expressionError = query\.Mode == AU::Search::SearchMode::Regex;' 'scoped regexp query failures preserve the regexp diagnostic'
Assert-Contains $dialog 'DoFindAll\(true, &error, m_hWnd\)' 'Find All receives native regexp diagnostic in the initiating dialog'
Assert-Contains $dialog 'fbe\.search\.error\.mapping_failed' 'unknown Find All failure has an explicit status error rather than a false regexp diagnosis'
Assert-Contains $dialog 'const HWND field = GetDlgItem\(IDC_FIND_STATUS\);[\s\S]*?m_tooltips\.UpdateText\(field, tooltip\)' 'Find status tooltip tracks the exact current diagnostic'
Assert-Contains $dialog 'OnCancel[\s\S]*?GetData\(\);\s*SaveString\(\); SaveHistory\(\);' 'Cancel saves current Find options and history'
Assert-Contains $dialog 'OnClose[\s\S]*?GetData\(\);\s*SaveString\(\); SaveHistory\(\);' 'close button saves current Find options and history'
Assert-Contains $dialog 'CBN_DROPDOWN, OnScopeDropDown' 'Scope is refreshed when its list opens'
Assert-Contains $dialog 'HasSavedSearchScope\(\)' 'saved Selection scope stays available while generation is current'
Assert-Contains $dialog '::EnableWindow\(unicode,[\s\S]*?::IsDlgButtonChecked' 'UCP availability follows RegExp without clearing its state'
Assert-Contains $dialog 'class CReplaceDlgBase[\s\S]*?PopulateFindScopes\(\)' 'Replace exposes the same scope list as Find'
Assert-Contains $dialog 'class CReplaceDlgBase[\s\S]*?IDC_FIND_UNICODE_PROPERTIES' 'Replace exposes UCP'
Assert-Contains $dialog 'class CReplaceDlgBase[\s\S]*?IDC_FIND_FROM_START' 'Replace exposes From start'
Assert-Contains $dialog 'class CReplaceDlgBase[\s\S]*?OnScopeChanged[\s\S]*?ResetSearchScope' 'Replace scope changes invalidate only the saved scope range'
Assert-Contains $dialog 'class CReplaceDlgBase[\s\S]*?OnFindFromStart[\s\S]*?DoSearchFromScopeStart' 'Replace From start uses the shared Search Core entry point'
Assert-Contains $dialog 'otherDialogOpen[\s\S]*?IsFindDialogOpen\(\)[\s\S]*?IsReplaceDialogOpen\(\)' 'opening the peer dialog preserves unsaved common search options'
Assert-Contains $pane 'OnListCustomDraw' 'Results pane custom-draw match presentation'
Assert-Contains $pane 'selected \? THEME_COLOR_SELECTION_BACKGROUND : THEME_COLOR_WINDOW' 'selected result context uses the themed selection background'
Assert-Contains $pane 'ThemeManager::Brush\(selected \? THEME_COLOR_SELECTION_BACKGROUND : THEME_COLOR_WINDOW\)' 'each custom-drawn context cell is fully cleared before repaint'
Assert-Contains $pane 'ThemeManager::SelectionTextColor\(\)' 'selected result context uses the themed selection text color'
Assert-Contains $pane 'm_list\.GetItemState\(item, LVIS_SELECTED\) & LVIS_SELECTED' 'custom draw uses authoritative ListView selection state'
Assert-Contains $pane 'GetSubItemRect\(item, 1, LVIR_BOUNDS' 'selected result paints the complete context cell'
Assert-Contains $pane 'L" \\x2014 \\x00AB" \+ query \+ L"\\x00BB \\x2014 "' 'Results header uses codepage-independent Unicode punctuation'
Assert-Contains $pane 'OnItemActivate' 'Results pane activation navigates to a result'
Assert-Contains $frame 'SetSinglePaneMode\(SPLIT_PANE_LEFT\)' 'Results pane is hidden as a single editor pane by default and on close'
Assert-Contains $frame 'SetSplitterPanes\(m_view, m_find_results_pane\)' 'Results pane is nested below the editor'

$selectResult = [regex]::Match($source, 'bool\s+CFBEView::SelectFindResult\(std::size_t index\)\s*\{[\s\S]*?\r?\n}\r?\n\r?\nvoid\s+CFBEView::ClearSearchHighlights').Value
if ([string]::IsNullOrWhiteSpace($selectResult)) { throw 'Unable to locate Find result selection path.' }
Assert-Contains $selectResult 'PositionFoundRange' 'result selection navigates the editor'
Assert-Contains $selectResult 'RefreshSearchHighlights' 'result selection refreshes highlights'
Assert-NotContains $selectResult 'OnViewToolBar|IsBandVisible|ATL_IDW_BAND_FIRST' 'result selection must not change rebar-band visibility'
Assert-Contains $dialog 'IDC_FIND_FROM_START' 'Find exposes a separate From start command'
Assert-Contains $dialog 'DoSearchFromScopeStart' 'From start uses the current Search Core scope'
Assert-Contains $source 'DoSearchNative\(true, m_fo\.fRegexp \? AU::Search::SearchMode::Regex : AU::Search::SearchMode::Literal, true\)' 'From start keeps the existing direction state while using a dedicated action'
Assert-Contains $source 'm_design_search\.Scope\(query\.Scope\) \? m_design_search\.Scope\(query\.Scope\)->Start : 0' 'From start begins at the current scope boundary'
Assert-Contains $source 'AU::Search::SearchDirection::Forward, &wrapped' 'From start selects the first match without adding a third direction'
Assert-Contains $dialog 'SyncSearchOptionsToOpenDialogs\(this\)' 'common options update the shared model immediately'
Assert-Contains $source 'SyncSearchOptionsToOpenDialogs\(FRBase\* source\)' 'open Find and Replace dialogs synchronize their common controls'

$singleReplace = [regex]::Match($source, '(?ms)^void\s+CFBEView::DoReplace\([^)]*\)\s*\{.*?^}').Value
if ([string]::IsNullOrWhiteSpace($singleReplace)) { throw 'Unable to locate native single Replace path.' }
Assert-Contains $singleReplace 'CheckReplacementRange\(sel, m_fo\.fRegexp\) == ReplacementPreflightResult::CrossParagraph[\s\S]*?CrossParagraphReplacementError\(\)[\s\S]*?return;' 'single Replace production preflight rejection'
$singleGuard = $singleReplace.IndexOf('CheckReplacementRange(sel, m_fo.fRegexp)')
$singleUndo = $singleReplace.IndexOf('MarkupUndoUnitScope(m_mk_srv, L"replace")')
if ($singleGuard -lt 0 -or $singleUndo -lt 0 -or $singleGuard -gt $singleUndo) { throw 'Single Replace must reject a cross-paragraph range before opening Undo.' }
if ($header -notmatch 'MSHTML::IHTMLTxtRangePtr\s+m_selection_search_scope') { throw 'Selection scope must retain a live MSHTML anchor across a single replacement.' }
Assert-Contains $singleReplace 'bool replaced = false;' 'single Replace tracks a successful DOM text mutation'
Assert-Contains $singleReplace 'TryGetZeroLengthContinuation[\s\S]*?CreateResultRange' 'position replacement uses a verified exact document range'
Assert-Contains $singleReplace 'zeroLengthNoOp = m_fo\.match->Length == 0 && rep\.IsEmpty\(\) && rl\.empty\(\)' 'Design single Replace recognizes zero-length empty no-op'
Assert-Contains $singleReplace 'if \(!zeroLengthNoOp\)[\s\S]*?MarkupUndoUnitScope\(m_mk_srv, L"replace"\)' 'Design no-op does not open an Undo mutation'
Assert-Contains $singleReplace 'undo\.reset\(\);[\s\S]*?U::ReportError\(failure\)' 'Single Replace releases its owned Undo before reporting an error'
Assert-Contains $singleReplace 'if \(replaced\)[\s\S]*?m_fo\.ClearMatch\(\);[\s\S]*?AdvanceSearchDocumentGeneration\(\);' 'single Replace clears the saved match and invalidates snapshots before the next Find'
Assert-NotContains $singleReplace 'oldLen|newLen|replacementDelta|offsetDelta' 'single Replace must not compensate stale search offsets by text-length deltas'
Assert-Contains $source 'void CFBEView::ResetSearchScope\(\)[\s\S]*?m_selection_search_scope\.Release\(\);' 'resetting search scope releases its live Selection anchor'
Assert-Contains $source 'if \(m_selection_search_scope\)[\s\S]*?scopeSelection = m_selection_search_scope->duplicate\(\);' 'Selection search remaps its live scope after snapshot invalidation'
Assert-Contains $source 'm_design_search\.SetScope\(range, query\.Scope\);[\s\S]*?if \(query\.Scope == AU::Search::SearchScope::Selection\)[\s\S]*?m_selection_search_scope = scopeSelection->duplicate\(\);' 'initial Selection search captures a live scope anchor'

$replaceAll = [regex]::Match($source, 'int\s+CFBEView::ReplaceAllSearchCore\(CString\* errorText, HWND dialog\)[\s\S]*?\r?\n}\r?\n\r?\nint\s+CFBEView::GlobalReplace').Value
if ([string]::IsNullOrWhiteSpace($replaceAll)) { throw 'Unable to locate native Replace All path.' }
Assert-Contains $replaceAll 'CheckReplacementRange\(range, checkParagraphs\) == ReplacementPreflightResult::CrossParagraph[\s\S]*?\*errorText = CrossParagraphReplacementError\(\)[\s\S]*?return -1;' 'Replace All production preflight rejection and error'
$allGuard = $replaceAll.IndexOf('CheckReplacementRange(range, checkParagraphs)')
$allUndo = $replaceAll.IndexOf('MarkupUndoUnitScope(m_mk_srv, L"replace all")')
if ($allGuard -lt 0 -or $allUndo -lt 0 -or $allGuard -gt $allUndo) { throw 'Replace All must reject a cross-paragraph range before opening Undo.' }
Assert-Contains $replaceAll 'SetReplaceAllCompletion\(replaced\);[\s\S]*?WM_FINALIZE_REPLACE_ALL_COMPLETION' 'successful Replace All defers completion until queued MSHTML notifications have drained'
Assert-Contains $replaceAll 'if \(!previewIsCurrent\(\)\)[\s\S]*?DoFindAll\(true, &searchError, dialog\)' 'first Replace All builds and displays the preview'
Assert-Contains $replaceAll 'MB_YESNO \| MB_ICONQUESTION' 'Replace All has one Yes/No confirmation'
Assert-Contains $replaceAll 'MB_YESNO \| MB_ICONQUESTION\) != IDYES\)\s*return -2;[\s\S]*?if \(!previewIsCurrent\(\)\)' 'preview identity is rechecked after confirmation'
Assert-NotContains $replaceAll 'fbe\.replace\.preview\.ready|MB_OK \| MB_ICONINFORMATION' 'obsolete second-click Replace All information prompt'
Assert-Contains $replaceAll 'MB_YESNO \| MB_ICONQUESTION\) != IDYES\)\s*return -2;[\s\S]*?std::vector<MSHTML::IHTMLTxtRangePtr> ranges' 'No leaves preview intact before any replacement range is opened'
Assert-Contains $replaceAll 'if \(!previewIsCurrent\(\)\)[\s\S]*?return -1;[\s\S]*?std::vector<MSHTML::IHTMLTxtRangePtr> ranges' 'changed preview identity blocks replacement before ranges and Undo'
Assert-Contains $source 'OnFinalizeReplaceAllCompletion[\s\S]*?m_find_results_completion_status = completion;' 'successful replacement clears stale preview rows and reports completion'
Assert-Contains $replaceAll 'std::unique_ptr<FbeDom::MarkupUndoUnitScope> undo;' 'Replace All owns an exception-safe Undo scope'
Assert-Contains $replaceAll 'zeroLengthNoOp = result->Hit\.Length == 0 && replacement\.IsEmpty\(\) && formatting\.empty\(\);[\s\S]*?if \(zeroLengthNoOp\)[\s\S]*?continue;' 'Design Replace All skips zero-length empty no-op writes'
Assert-Contains $replaceAll 'if \(!undo\)[\s\S]*?MarkupUndoUnitScope\(m_mk_srv, L"replace all"\)' 'Replace All opens Undo only for a real write'
Assert-Contains $replaceAll '~ControlledMutationScope\(\) \{ search\.SetControlledReplaceAllMutation\(false\); \}' 'Replace All clears controlled mutation on every exit'
Assert-Contains $replaceAll 'catch \(const std::bad_alloc&\)[\s\S]*?failure = E_OUTOFMEMORY;' 'Replace All reports allocation failure'
Assert-Contains $replaceAll 'catch \(const ATL::CAtlException& error\)[\s\S]*?failure = error\.m_hr;' 'Replace All reports CString allocation failure'
Assert-Contains $replaceAll 'try \{[\s\S]*?undo->Close\(\);\s*\}[\s\S]*?catch \(const _com_error& error\) \{ failure = error\.Error\(\); \}' 'Replace All handles failure to close Undo'
Assert-Contains $replaceAll 'SetReplaceAllCompletion\(replaced\);[\s\S]*?PostMessage\(m_hWnd, AU::WM_FINALIZE_REPLACE_ALL_COMPLETION' 'successful Replace All schedules one protected completion phase'

Assert-Contains $source 'OnFinalizeReplaceAllCompletion[\s\S]*?TakeReplaceAllCompletion\(\);[\s\S]*?AdvanceSearchDocumentGeneration\(false\);[\s\S]*?m_find_results_completion_status = completion;[\s\S]*?WM_REFRESH_FIND_RESULTS_PANE' 'posted completion finalizes one invalidation before publishing the Results-pane status'
Assert-Contains $source 'case RANGE_SINK:[\s\S]*?if \(!m_design_search\.ControlledReplaceAllMutation\(\) && !m_design_search\.ReplaceAllCompletionPending\(\)\)\s*\{\s*AdvanceSearchDocumentGeneration\(true, !m_ignore_changes\);' 'ordinary RANGE_SINK invalidates searches while controlled and pending Replace All notifications are coalesced'

$globalReplace = [regex]::Match($source, 'int\s+CFBEView::GlobalReplace\(MSHTML::IHTMLElementPtr elem, CString cntTag\)[\s\S]*?\r?\n}\r?\n\r?\nint\s+CFBEView::ToolWordsGlobalReplace').Value
if ([string]::IsNullOrWhiteSpace($globalReplace)) { throw 'Unable to locate Search Core GlobalReplace path.' }
Assert-Contains $globalReplace 'const std::size_t count = m_design_search\.Coordinator\(\)\.GetResults\(\)\.GetCount\(\);\s*if \(count == 0\)\s*return 0;' 'GlobalReplace does not open a no-op Undo unit or invalidate results'
Assert-Contains $globalReplace 'bool mutationApplied = false;' 'GlobalReplace tracks actual DOM writes'
Assert-Contains $globalReplace 'zeroLengthNoOp = result->Hit\.Length == 0 && replacement\.IsEmpty\(\) && formatting\.empty\(\);[\s\S]*?if \(zeroLengthNoOp\)[\s\S]*?continue;' 'Global Replace skips zero-length empty no-op writes'
Assert-Contains $globalReplace 'if \(!undo\)[\s\S]*?MarkupUndoUnitScope\(m_mk_srv, L"replace"\)' 'GlobalReplace opens Undo only for a real write'
Assert-Contains $globalReplace 'undo\.reset\(\);[\s\S]*?U::ReportError\(failure\)' 'GlobalReplace releases its owned Undo before reporting an error'
Assert-Contains $globalReplace 'catch \(_com_error& err\)[\s\S]*?if \(mutationApplied\)\s*AdvanceSearchDocumentGeneration\(\);' 'GlobalReplace invalidates partial failed writes only'
Assert-Contains $regexBackend 'return L"\(\?<!\[\\\\p\{L\}\\\\p\{N\}_\]\)\(\?:" \+ pattern' 'whole-word RegExp always adds external Unicode boundaries'
Assert-NotContains $regexBackend 'pattern\.Find\(L"\\\\b"\)|pattern\.Find\(L"\(\?<="\)' 'whole-word RegExp no longer depends on internal boundaries or lookarounds'

Write-Host 'Native Search Core contracts passed.'
