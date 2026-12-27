<# Exercises BODY <-> SOURCE transitions through the real FBE lifecycle. #>
[CmdletBinding()]
param(
    [string]$FbeExe = (Join-Path $PSScriptRoot '..\..\out\Release\FBE.exe'),
    [int]$TimeoutSeconds = 90,
    [ValidateRange(6, 20000)]
    [int]$ParagraphCount = 6,
    [string]$ReportPath,
    [switch]$Clipboard,
    [switch]$ValidationOnly
)

$ErrorActionPreference = 'Stop'

. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
$isolation = New-IsolatedFbeRuntime -FbeExe $FbeExe -Name 'ci-runtime'
$FbeExe = $isolation.Exe
$isolationPassed = $false
try {
if ($ValidationOnly) {
    $null = New-IsolatedFbeSettingsSeed -Isolation $isolation -StartupScriptsDirectory (Join-Path $isolation.Root 'validation-scripts')
}
$FbeExe = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($FbeExe)
if(-not (Test-Path -LiteralPath $FbeExe -PathType Leaf)) { throw "Не найден FBE: $FbeExe" }
$directory = Join-Path $isolation.Root 'transition-fixture'
[void](New-Item -ItemType Directory -Path $directory)
$clipboardCaptured = $false
try {
    if ($Clipboard) {
        if ([Threading.Thread]::CurrentThread.GetApartmentState() -ne [Threading.ApartmentState]::STA) { throw 'Clipboard test requires PowerShell -STA.' }
        Add-Type -AssemblyName System.Windows.Forms
        Add-Type -AssemblyName System.Drawing
        $originalClipboard = [Windows.Forms.Clipboard]::GetDataObject()
        $clipboardSnapshot = [Windows.Forms.DataObject]::new()
        if ($originalClipboard) {
            foreach ($format in $originalClipboard.GetFormats($false)) {
                $value = $originalClipboard.GetData($format, $false)
                if ($null -eq $value) { throw "Cannot capture clipboard format: $format" }
                if ($value -is [IO.Stream]) {
                    $position = $value.Position; $value.Position = 0
                    $copy = [IO.MemoryStream]::new(); $value.CopyTo($copy); $value.Position = $position; $copy.Position = 0; $value = $copy
                } elseif ($value -is [Drawing.Image]) { $value = $value.Clone() }
                $clipboardSnapshot.SetData($format, $false, $value)
            }
        }
        $clipboardCaptured = $true
    }
    $fixture = Join-Path $directory 'transition.fb2'; $report = Join-Path $directory 'transition.txt'
    $filler = @(if ($ParagraphCount -gt 6) {
        7..$ParagraphCount | ForEach-Object { "<p>PHASE_B_BENCHMARK paragraph $_ " + ('source serialization search snapshot cache ' * 8) + '</p>' }
    })
    $split = [int][Math]::Floor($filler.Count / 2)
    $earlyFiller = @($filler | Select-Object -First $split)
    $lateFiller = @($filler | Select-Object -Skip $split)
    $prefix = '<?xml version="1.0" encoding="utf-8"?><FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0"><description><title-info><genre>prose</genre><author><first-name>T</first-name><last-name>T</last-name></author><book-title>transition</book-title><lang>en</lang></title-info><document-info><author><nickname>Test</nickname></author><date>2026-01-01</date><id>transition-test</id><version>1.0</version></document-info></description><body><section><title><p id="body-source-title">TITLE_BEGIN title selection TITLE_END</p></title><annotation><p id="body-source-annotation">ANNOTATION_BEGIN annotation selection ANNOTATION_END</p></annotation><p id="body-source-unicode">UNICODE_BEGIN ГРАНЬ_UNICODE UNICODE_END</p><p id="body-source-inline">PREFIX <strong>INLINE_FORMATTING</strong> SUFFIX</p><p id="body-source-repeat">REPEAT_TOKEN middle REPEAT_TOKEN_REPEAT_END</p><p id="body-source-boundary">BOUNDARY_BEGIN <emphasis>INLINE_BOUNDARY</emphasis> BOUNDARY_END</p><p id="body-source-caret">CARET_UNICODE tail</p></section><section id="body-source-pair"><p>P_TO_P_BEGIN first paragraph</p><p>second paragraph P_TO_P_END</p></section><section id="body-source-nested"><section><p>NESTED_BEGIN nested section NESTED_END</p></section></section><section><p>BODY_SOURCE_ORIGINAL</p>'
    $prefix = $prefix.Replace('<p id="body-source-unicode">', ($earlyFiller -join '') + '<p id="body-source-unicode">')
    if ($ParagraphCount -ge 100) {
        $selectionOffset = $prefix.IndexOf('id="body-source-unicode"', [StringComparison]::Ordinal)
        $totalLength = $prefix.Length + ($lateFiller -join '').Length
        if ($selectionOffset -lt $totalLength * 0.4 -or $selectionOffset -gt $totalLength * 0.6) { throw 'Selection fixture is not near the middle of the book.' }
    }
    @($prefix, ($lateFiller -join ''), '</section></body></FictionBook>') | Set-Content -LiteralPath $fixture -Encoding utf8
    $oldMode, $oldScenario, $oldClipboard = $env:FBE_NEXT_TEST_MODE, $env:FBE_NEXT_TEST_SCENARIO, $env:FBE_NEXT_TEST_SOURCE_CLIPBOARD
    try {
        $env:FBE_NEXT_TEST_MODE = '1'
        $env:FBE_NEXT_TEST_SCENARIO = if ($ValidationOnly) { 'validation-navigation-runtime' } else { 'body-source-transition-runtime' }
        $env:FBE_NEXT_TEST_SOURCE_CLIPBOARD = if ($Clipboard) { '1' } else { $null }
        $timer = [Diagnostics.Stopwatch]::StartNew()
        $process = Start-Process -FilePath $FbeExe -ArgumentList @('-b', $report, $fixture) -PassThru
        if(-not $process.WaitForExit($TimeoutSeconds * 1000)) { Stop-Process -Id $process.Id -Force; throw 'FBE не завершил BODY/SOURCE transition scenario.' }
		$timer.Stop()
        if($process.ExitCode -ne 0 -or -not (Test-Path -LiteralPath $report)) { $diagnostics = if(Test-Path -LiteralPath $report) { Get-Content -LiteralPath $report -Raw } else { '<report missing>' }; throw "FBE BODY/SOURCE transition scenario failed: exit $($process.ExitCode).`n$diagnostics" }
    } finally { $env:FBE_NEXT_TEST_MODE=$oldMode; $env:FBE_NEXT_TEST_SCENARIO=$oldScenario; $env:FBE_NEXT_TEST_SOURCE_CLIPBOARD=$oldClipboard }
    if ($ReportPath) {
        $destination = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($ReportPath)
        $null = New-Item -ItemType Directory -Force (Split-Path -Parent $destination)
        [IO.File]::Copy($report, $destination)
    }
    $rows = @{}; foreach($line in Get-Content -LiteralPath $report) { $parts = $line -split '='; if($parts.Count -eq 2) { $rows[$parts[0]] = $parts[1] } }
    if ($ValidationOnly) {
        foreach($key in @('body-error-before-selection','body-error-after-selection','body-error-after-cleared-selection',
            'description-error-with-selection','description-error-without-selection','source-fixture-and-history',
            'source-error-after-selection','source-error-before-caret-folded')) {
            if($rows[$key] -ne '1') { throw "FB2 validation navigation check failed: $key (value '$($rows[$key])')." }
        }
        Get-Content -LiteralPath $report
        $isolationPassed = $true
        return
    }
    foreach($key in @('source_checkpoint_current','checkpoint_reused','checkpoint_forced','body_checkpoint_current','body_browser_fits','folded_selection_restored','source_focus_after_selection','source_typing_after_selection','source_typing_undo','source_backspace','source_backspace_undo','source_delete','source_delete_undo','source_delete_redo','source_delete_restored','source_arrow_collapse')) { if($rows[$key] -ne '1') { throw "BODY/SOURCE checkpoint/layout check failed: $key (value '$($rows[$key])')." } }
    foreach($key in @('source_active','source_current','body_without_change','valid_edit','edited_source','cycles','invalid_rejected','invalid_preserved','selection_saved','title_selection','title_caret_selection','annotation_selection','unicode_inline_selection','inline_selection','repeated_text_selection','tag_boundary_selection','paragraph_pair_selection','nested_section_selection','collapsed_caret_selection','body_to_source_selection','description_to_source_no_selection')) { if($rows[$key] -ne '1') { throw "BODY/SOURCE transition check failed: $key (value '$($rows[$key])')." } }
    foreach($key in @('allocation_failure_preserved_source','allocation_failure_preserved_history','allocation_failure_rebuilt_snapshot')) {
        if($rows[$key] -ne '1') { throw "Body/Source allocation failure regression: $key (value '$($rows[$key])')." }
    }
    foreach($key in @('selection_index_faults_consumed','selection_index_commit_preserved','selection_index_fallback','selection_index_history_preserved','selection_index_retry')) {
        if($rows[$key] -ne '1') { throw "Body/Source selection index allocation regression: $key (value '$($rows[$key])')." }
        Write-Host "$key=$($rows[$key])"
    }
    if ($rows['edited_range_restored'] -ne '1') { throw 'The source selection was lost while applying the edited document.' }
    foreach($key in @('repeated_snapshot_reused','moved_source_selection','source_selection_after_synchronization')) { if($rows[$key] -ne '1') { throw "Unchanged Source cache/selection regression: $key (value '$($rows[$key])')." } }
    if($rows['checkpoint_shared'] -ne '1') { throw 'Identical saved and recovery checkpoints did not share HTML.' }
    if ($Clipboard) { foreach ($key in @('source_clipboard_exercised','source_copy_paste','source_copy_paste_undo','source_copy_paste_redo')) { if ($rows[$key] -ne '1') { throw "BODY/SOURCE clipboard check failed: $key (value '$($rows[$key])')." } } }
    Write-Host "FBE BODY/SOURCE transition runtime passed: paragraphs=$ParagraphCount, fixture_bytes=$((Get-Item -LiteralPath $fixture).Length), elapsed_ms=$($timer.ElapsedMilliseconds)."
} finally {
    if ($clipboardCaptured) {
        if ($originalClipboard) { [Windows.Forms.Clipboard]::SetDataObject($clipboardSnapshot, $true, 10, 100) }
        else { [Windows.Forms.Clipboard]::Clear() }
    }
}

$isolationPassed = $true
} finally { Complete-IsolatedFbeRuntime -Isolation $isolation -Passed $isolationPassed }
