<# Ensures every catalog text is either bound by the generic dialog layer or
   consumed by an existing explicit runtime-localization implementation. #>
[CmdletBinding()]
param([string]$RuntimeDirectory)

$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$catalog = Get-Content -Raw -LiteralPath (Join-Path $repoRoot 'localization\app-ui\fbe-small-dialogs.json') | ConvertFrom-Json
$bindingSource = Get-Content -Raw -LiteralPath (Join-Path $repoRoot 'src\fbe\RuntimeLocalization.cpp')
$mainFrameSource = Get-Content -Raw -LiteralPath (Join-Path $repoRoot 'src\fbe\mainfrm.cpp')

if ($RuntimeDirectory) {
    $runtimeStrings = @{}
    foreach ($language in $catalog.targetLanguages) {
        $file = Join-Path $RuntimeDirectory "Lang/$language/fbe.json"
        $runtimeStrings[$language] = (Get-Content -Raw -LiteralPath $file | ConvertFrom-Json).strings
    }
}

# Each DIALOGEX must be connected to a concrete initialization path.  Generic
# bindings are valid only when that dialog actually calls the generic helper;
# the remaining dialogs retain their existing specialised consumer.
$consumers = @{
    IDR_MAINFRAME = @{ File = 'src\fbe\mainfrm.cpp'; AdditionalFiles = @('src\fbe\FBDoc.cpp', 'src\fbe\FBEview.cpp'); Invocation = 'FbeLoadRuntimeStringByKey' }
    RibbonHost = @{ File = 'src\fbe\ui\ribbon\RibbonHost.cpp'; AdditionalFiles = @('src\fbe\ui\ribbon\RibbonCatalog.h', 'src\fbe\ui\ribbon\MainFrameRibbon.inl'); Invocation = 'FbeLoadRuntimeStringByKey' }
    IDD_PROFILE_TRANSFER = @{ File = 'src\fbe\settings\ui\ProfileTransferDialog.h'; AdditionalFiles = @('src\fbe\mainfrm.cpp', 'src\fbe\FBE.cpp'); Invocation = 'FbeLoadRuntimeStringByKey' }
    IDD_PROFILE_REVIEW = @{ File = 'src\fbe\settings\ui\ProfileTransferDialog.h'; Invocation = 'FbeLoadRuntimeStringByKey' }
    IDD_DIAGNOSTICS = @{ File = 'src\fbe\diagnostics\DiagnosticDialog.h'; Invocation = 'FbeLoadRuntimeStringByKey' }
    IDD_TABLE = @{ File = 'src\fbe\FBEview.h'; Invocation = 'FbeApplyRuntimeDialogLocalization\(m_hWnd,\s*IDD_TABLE\)' }
    IDD_INPUTBOX = @{ File = 'src\fbe\apputils.cpp'; Invocation = 'FbeApplyRuntimeDialogLocalization\(m_hWnd,\s*IDD_INPUTBOX\)' }
    IDD_ADDIMAGE = @{ File = 'src\fbe\FBEview.h'; Invocation = 'FbeApplyRuntimeDialogLocalization\(m_hWnd,\s*IDD_ADDIMAGE\)' }
    IDD_TOOLS_SETTINGS = @{ File = 'src\fbe\settings\ui\SettingsDlg.cpp'; Invocation = 'FbeApplyRuntimeDialogLocalization\(m_hWnd,\s*IDD_TOOLS_SETTINGS\)' }
    IDD_ABOUTBOX = @{ File = 'src\fbe\AboutBox.cpp'; Invocation = 'FbeApplyRuntimeDialogLocalization\(m_hWnd,\s*IDD_ABOUTBOX\)' }
    IDD_SETTINGS_WORDS = @{ File = 'src\fbe\settings\ui\SettingsWordsDlg.cpp'; Invocation = 'SetRuntimeSettingsWordsText' }
    IDD_HOTKEYS = @{ File = 'src\fbe\settings\ui\SettingsHotkeysDlg.cpp'; Invocation = 'SetRuntimeHotkeysText' }
    IDD_FIND = @{ File = 'src\fbe\SearchReplace.h'; AdditionalFiles = @('src\fbe\FBEview.cpp', 'src\fbe\search\SearchPresetCatalog.cpp', 'src\fbe\search\RegexQuickReference.h', 'src\fbe\search\ui\RegexQuickReferencePopup.cpp', 'src\fbe\search\ui\RegexHelpLauncher.cpp'); Invocation = 'SetRuntimeDialogTitle' }
    IDD_REPLACE = @{ File = 'src\fbe\SearchReplace.h'; Invocation = 'SetRuntimeDialogTitle' }
    IDD_FIND_RESULTS = @{ File = 'src\fbe\FindResultsPane.cpp'; Invocation = 'FbeLoadRuntimeStringByKey' }
    IDD_BATCH_CONVERSION = @{ File = 'src\fbe\plugins\BatchConversionDialog.cpp'; AdditionalFiles = @('src\common\conversion\ConversionReport.cpp', 'src\fbe\mainfrm.cpp'); Invocation = 'FbeLoadRuntimeStringByKey\(full,\s*fallback\)' }
    IDD_FB2_QUALITY_RESULTS = @{ File = 'src\fbe\Fb2QualityChecker.cpp'; AdditionalFiles = @('src\fbe\mainfrm.cpp'); Invocation = 'FbeLoadRuntimeStringByKey' }
    IDD_SCRIPTS_TOOLBAR_CUSTOMIZE = @{ File = 'src\fbe\ScriptsToolbarCustomizeDlg.cpp'; AdditionalFiles = @('src\fbe\mainfrm.cpp'); Invocation = 'FbeApplyRuntimeDialogLocalization\(m_hWnd,\s*IDD\)' }
    IDD_SCRIPT_TOOLBAR_MANAGER = @{ File = 'src\fbe\ScriptToolbarManagerDlg.cpp'; Invocation = 'FbeApplyRuntimeDialogLocalization\(m_hWnd,\s*IDD\)' }
    IDD_SPELL_CHECK = @{ File = 'src\fbe\Speller.cpp'; Invocation = 'FbeApplyRuntimeDialogLocalization\(m_hWnd,\s*IDD_SPELL_CHECK\)' }
    IDD_WORDS = @{ File = 'src\fbe\Words.cpp'; Invocation = 'FbeApplyRuntimeDialogLocalization\(m_hWnd,\s*IDD_WORDS\)' }
    IDD_SETTINGS_IMAGES = @{ File = 'src\fbe\settings\ui\SettingsImagesPage.cpp'; Invocation = 'FbeApplyRuntimeDialogLocalization\(m_hWnd,\s*IDD_SETTINGS_IMAGES\)' }
    IDD_SETTINGS_GENERAL = @{ File = 'src\fbe\settings\ui\SettingsGeneralPage.cpp'; AdditionalFiles = @('src\fbe\settings\ui\ThemeDesignerDialog.cpp', 'src\fbe\settings\ui\ThemeDesignerLayout.inl', 'src\fbe\settings\ui\ThemeDesignerPreview.inl', 'src\fbe\settings\ui\ThemeDesignerInteraction.inl', 'src\fbe\settings\ui\ThemeDesignerInspector.inl', 'src\fbe\settings\ui\ThemeDesignerCatalog.inl', 'src\fbe\settings\ui\ThemeDesignerRuntimeTests.inl', 'src\fbe\settings\ui\ThemeDesignerCode.h', 'src\fbe\settings\ui\ThemeDesignerBodySample.h', 'src\fbe\settings\ui\ThemeDesignerSampleParts.h'); Invocation = 'FbeApplyRuntimeDialogLocalization\(m_hWnd,\s*IDD_SETTINGS_GENERAL\)' }
    IDD_SETTINGS_PALETTE_DETAILS = @{ File = 'src\fbe\settings\ui\ThemeDesignerDialog.cpp'; Invocation = 'SetWindowText\(FbeLoadRuntimeStringByKey\(L"fbe\.settings\.palette\.properties"' }
    IDD_SETTINGS_EDITOR = @{ File = 'src\fbe\settings\ui\SettingsEditorPage.cpp'; Invocation = 'FbeApplyRuntimeDialogLocalization\(m_hWnd,\s*IDD_SETTINGS_EDITOR\)' }
    IDD_SETTINGS_SPELLING = @{ File = 'src\fbe\settings\ui\SettingsSpellingPage.cpp'; AdditionalFiles = @('src\fbe\settings\ui\SettingsDlg.cpp'); Invocation = 'FbeApplyRuntimeDialogLocalization\(m_hWnd,\s*IDD_SETTINGS_SPELLING\)' }
    IDD_SETTINGS_SOURCE = @{ File = 'src\fbe\settings\ui\SettingsSourcePage.cpp'; Invocation = 'FbeApplyRuntimeDialogLocalization\(m_hWnd,\s*IDD_SETTINGS_SOURCE\)' }
    IDD_SETTINGS_ADVANCED = @{ File = 'src\fbe\settings\ui\SettingsAdvancedPage.cpp'; Invocation = 'FbeApplyRuntimeDialogLocalization\(m_hWnd,\s*IDD_SETTINGS_ADVANCED\)' }
    IFileOpenDialog = @{ File = 'src\fbe\document\ui\DocumentFileDialogs.cpp'; Invocation = 'FbeLoadRuntimeStringByKey' }
    IFileSaveDialog = @{ File = 'src\fbe\document\ui\DocumentFileDialogs.cpp'; Invocation = 'FbeLoadRuntimeStringByKey' }
    IFileDialog = @{ File = 'src\fbe\document\ui\DocumentFileDialogs.cpp'; Invocation = 'FbeLoadRuntimeStringByKey' }
    Fb2OperationsDialog = @{ File = 'src\fbe\fb2-operations\Fb2OperationsDialog.cpp'; AdditionalFiles = @('src\fbe\fb2-operations\Fb2Operations.cpp', 'src\fbe\fb2-operations\Fb2OperationOutput.cpp', 'src\fbe\fb2-operations\Fb2OperationsCommand.cpp'); Invocation = 'FbeLoadRuntimeStringByKey' }
    'runtime/main.js' = @{ File = 'runtime\main.js'; Invocation = 'GetLocalizedString' }
    IDS_REPL_ALL_CAPT = @{ File = 'src\fbe\FBEview.cpp'; Invocation = 'FbeLoadRuntimeStringByKey' }
    IDS_REPL_DONE_MSG = @{ File = 'src\fbe\FBEview.cpp'; Invocation = 'FbeLoadRuntimeStringByKey' }
}

foreach ($resource in $consumers.Keys) {
    $consumer = $consumers[$resource]
    $consumerPath = Join-Path $repoRoot $consumer.File
    $consumerText = Get-Content -Raw -LiteralPath $consumerPath
    if ($consumer.ContainsKey('AdditionalFiles')) {
        foreach ($additionalFile in $consumer.AdditionalFiles) {
            $consumerText += "`n" + (Get-Content -Raw -LiteralPath (Join-Path $repoRoot $additionalFile))
        }
    }
    if ($consumerText -notmatch $consumer.Invocation) {
        throw "$resource does not invoke its declared runtime localization consumer: $($consumer.File)"
    }
    $consumers[$resource].Text = $consumerText
}

$batchDialog = Get-Content -Raw -LiteralPath (Join-Path $repoRoot $consumers.IDD_BATCH_CONVERSION.File)
$editorResources = Get-Content -Raw -LiteralPath (Join-Path $repoRoot 'src\fbe\FBE.rc')
$batchResource = [regex]::Match($editorResources, '(?ms)^IDD_BATCH_CONVERSION\s+DIALOGEX\b.*?^END[ \t]*\r?$')
if (-not $batchResource.Success) { throw 'Batch conversion dialog resource is missing.' }
foreach ($control in [regex]::Matches($batchResource.Value, '(?m)^\s*(?:DEFPUSHBUTTON|PUSHBUTTON|LTEXT|CONTROL)\s+"[^"]+",\s*(\w+)')) {
    $id = $control.Groups[1].Value
    if ($batchDialog -cnotmatch ('SetDlgItemText\(' + [regex]::Escape($id) + ',[^;]*\bText\(L"')) {
        throw "Batch conversion control $id has no localized text binding."
    }
}
foreach ($binding in [regex]::Matches($batchDialog, '\bText\(L"([^\"]+)",')) {
    $key = 'fbe.batch_conversion.' + $binding.Groups[1].Value
    if ($catalog.strings.$key.resource -cne 'IDD_BATCH_CONVERSION') {
        throw "Batch conversion text has no dialog catalog entry: $key"
    }
}

# Retain translations used by older Settings UI without treating them as live
# prompts. Each replacement must exist, be translated, and bind its own consumer.
$replacedDialogKeys = @{
    'fbe.settings.spelling.write_failed' = 'fbe.settings.save_failed'
    'fbe.theme.delete.confirm_inactive' = 'fbe.theme.delete.staged'
    'fbe.theme.delete.confirm_active' = 'fbe.theme.delete.staged'
}
function Test-ReplacedDialogKey([string]$Key) {
    if (-not $replacedDialogKeys.ContainsKey($Key)) { return $false }
    $replacementKey = $replacedDialogKeys[$Key]
    $property = $catalog.strings.PSObject.Properties[$replacementKey]
    if ($null -eq $property) { throw "Retained dialog key has no current replacement: $Key" }
    $replacement = $property.Value
    foreach ($language in $catalog.targetLanguages) {
        if ([string]::IsNullOrWhiteSpace($replacement.translations.$language)) { throw "Replacement lacks $language translation: $replacementKey" }
    }
    return $consumers[$replacement.resource].Text.Contains($replacementKey)
}
foreach ($legacy in $replacedDialogKeys.Keys) {
    $replacementKey = $replacedDialogKeys[$legacy]
    $replacement = $catalog.strings.PSObject.Properties[$replacementKey].Value
    $consumer = $consumers[$replacement.resource]
    $originalText = $consumer.Text
    try {
        $consumer.Text = $originalText.Replace($replacementKey, 'fixture.removed.binding')
        if (Test-ReplacedDialogKey $legacy) { throw 'A retained key accepted a missing runtime replacement binding.' }
    } finally { $consumer.Text = $originalText }
    $originalTranslation = $replacement.translations.'ru-RU'
    $rejected = $false
    try {
        $replacement.translations.'ru-RU' = ''
        try { $null = Test-ReplacedDialogKey $legacy } catch { $rejected = $true }
    } finally { $replacement.translations.'ru-RU' = $originalTranslation }
    if (-not $rejected) { throw 'A retained key accepted an untranslated replacement.' }
}
function Test-DescriptionRuntimeKey([string]$Key, [string]$ConsumerText) {
    if (-not $Key.StartsWith('fbe.description.')) { return $false }
    if (-not $ConsumerText.Contains('GetLocalizedStringOrDefault("fbe.description." + key, fallback)')) { return $false }
    $suffix = [regex]::Escape($Key.Substring('fbe.description.'.Length))
    # Attachment table headings are localized from an explicit suffix array.
    # Require both membership and the consumer loop, not a stray string.
    $headerArray = [regex]::Match($ConsumerText, '(?s)var\s+headerKeys\s*=\s*\[(?<keys>[^\]]*)\]')
    $headerBinding = $headerArray.Success -and
        $headerArray.Groups['keys'].Value -match ('"' + $suffix + '"') -and
        $ConsumerText -match 'for\s*\(\s*var\s+h\s*=\s*0\s*;\s*h\s*<\s*headerKeys\.length\s*;\s*h\+\+\s*\)\s*\{[^}]*DescriptionText\(headerKeys\[h\],\s*headerDefaults\[h\]\)'
    # Description actions, advisory warnings and legacy button captions all
    # pass a literal suffix through the same production localization helper.
    return $headerBinding -or $ConsumerText -match ('DescriptionText\("' + $suffix + '"') -or
        $ConsumerText -match ('warn\([^;\r\n]*,\s*"' + $suffix + '"') -or
        $ConsumerText -match ('key\s*=\s*"' + $suffix + '"')
}
# These catalog keys belong to action styling in the postponed modern
# Description. Keep them translated, but do not require removed controls in
# the legacy UI. Fail closed if either legacy styling hook gains behavior or
# the modern action initializer becomes callable from another site.
function Test-RetiredDescriptionAction([string]$Key, [string]$ConsumerText) {
    $retired = @('fbe.description.save_attachment', 'fbe.description.remove_attachment',
        'fbe.description.remove', 'fbe.description.duplicate', 'fbe.description.choose',
        'fbe.description.view', 'fbe.description.save')
    if ($Key -notin $retired) { return $false }
    foreach ($name in @('DescriptionStyleBinary', 'DescriptionStyleButtons')) {
        $body = [regex]::Match($ConsumerText, '(?s)function\s+' + $name + '\([^)]*\)\s*\{(?<body>[^{}]*)\}')
        if (-not $body.Success -or ($body.Groups['body'].Value -replace '(?m)//[^\r\n]*', '').Trim()) { return $false }
    }
    return [regex]::Matches($ConsumerText, '\bInitDescriptionActions\s*\(').Count -eq 1 -and
        $ConsumerText -match 'function\s+InitDescriptionActions\s*\('
}
function Test-DescriptionPluralReplacement([string]$ConsumerText) {
    return (Test-DescriptionRuntimeKey 'fbe.description.binary_file_forms' $ConsumerText) -and
        $ConsumerText.Contains('summary.innerText = DescriptionFileCount(rows.length)')
}
$descriptionConsumer = $consumers['runtime/main.js'].Text
if (-not (Test-RetiredDescriptionAction 'fbe.description.save_attachment' $descriptionConsumer) -or
    (Test-RetiredDescriptionAction 'fbe.description.fixture_unbound' $descriptionConsumer) -or
    (Test-RetiredDescriptionAction 'fbe.description.save_attachment' ($descriptionConsumer + "`nInitDescriptionActions(document);")) -or
    (Test-RetiredDescriptionAction 'fbe.description.save_attachment' $descriptionConsumer.Replace('// The 3.0.11 internal build uses the original Description presentation.', 'row.title = "changed";'))) {
    throw 'Retired Description action keys must remain limited to the disabled modern presentation.'
}
if (-not (Test-DescriptionRuntimeKey 'fbe.description.add_source' $descriptionConsumer) -or
    -not (Test-DescriptionRuntimeKey 'fbe.description.binary_id' $descriptionConsumer) -or
    (Test-DescriptionRuntimeKey 'fbe.description.binary_id' $descriptionConsumer.Replace('"binary_id"', '"fixture.removed.binding"')) -or
    (Test-DescriptionRuntimeKey 'fbe.description.binary_id' $descriptionConsumer.Replace('DescriptionText(headerKeys[h],headerDefaults[h])', 'fixtureRemovedHeaderBinding()')) -or
    -not (Test-DescriptionPluralReplacement $descriptionConsumer) -or
    (Test-DescriptionPluralReplacement $descriptionConsumer.Replace('"binary_file_forms"', '"fixture.removed.binding"')) -or
    (Test-DescriptionPluralReplacement $descriptionConsumer.Replace('summary.innerText = DescriptionFileCount(rows.length)', 'fixtureRemovedSummary()')) -or
    (Test-DescriptionRuntimeKey 'fbe.description.fixture_unbound' $descriptionConsumer) -or
    (Test-DescriptionRuntimeKey 'fbe.description.add_source' $descriptionConsumer.Replace('"add_source"', '"fixture.removed.binding"')) -or
    (Test-DescriptionRuntimeKey 'fbe.description.add_source' $descriptionConsumer.Replace('"fbe.description." + key', '"fixture.removed.prefix" + key'))) {
    throw 'Description localization binding must reject missing suffixes and a missing namespace bridge.'
}
$paletteWarningHandler = [regex]::Match($mainFrameSource, '(?s)LRESULT CMainFrame::OnPaletteLoadWarning\([^)]*\)\s*\{.*?\n\}').Value
$settingsFrameHandler = [regex]::Match($mainFrameSource, '(?s)bool CMainFrame::ShowSettingsDialog\([^)]*\)\s*\{.*?\n\}').Value
foreach ($entry in $catalog.strings.PSObject.Properties) {
    $key = $entry.Name
    $value = $entry.Value
    if ($value.targetId -eq 'IDC_STATIC') {
        throw "Runtime-localized control must have a stable ID, not IDC_STATIC: $key"
    }
    if (-not $consumers.ContainsKey($value.resource)) {
        throw "No runtime consumer is declared for $($value.resource), required by $key."
    }
    $consumerText = $consumers[$value.resource].Text
    $escapedKey = [regex]::Escape($key)
    $genericBindingPattern = '\{\s*' + [regex]::Escape($value.resource) + ',\s*[^,]+,\s*L"' + $escapedKey + '"\s*\}'
    $genericBinding = $bindingSource -match $genericBindingPattern
    $batchConversionBinding = $false
    if ($value.resource -eq 'IDD_BATCH_CONVERSION' -and $key -cmatch '^fbe\.batch_conversion\.(.+)$') {
        $suffix = $Matches[1]
        $suffixText = [regex]::Escape($suffix)
        $batchConversionBinding = $consumerText.Contains('CString(L"fbe.batch_conversion.") + key') -and
            ($consumerText -cmatch ('\bText\(L"' + $suffixText + '",') -or
             ($suffix.StartsWith('report.') -and $consumerText.Contains('std::wstring(L"fbe.batch_conversion.") + key') -and
              ($consumerText -cmatch ('std::pair\{L"' + $suffixText + '",') -or
               ($consumerText.Contains('std::wstring(L"report.") + code') -and
                $consumerText -cmatch ('case Issue::\w+: return L"' + [regex]::Escape($suffix.Substring(7)) + '";')))))
        foreach ($language in $catalog.targetLanguages) {
            if ([string]::IsNullOrWhiteSpace($value.translations.$language)) {
                throw "Batch conversion key $key has no translation for $language."
            }
            if ($RuntimeDirectory -and $runtimeStrings[$language].$key -cne $value.translations.$language) {
                throw "Packaged runtime translation differs from the catalog: $key ($language)."
            }
        }
    }
    # Built-in editor background labels are manifest-driven.  Their stable
    # localization keys are validated against backgrounds.json by the asset
    # contract; the page deliberately must not duplicate the preset list.
    $manifestDrivenBackgroundPreset = $key -like 'fbe.settings.editor_background.preset.*' -and
        $consumerText.Contains('m_builtInBackgrounds[i].localizationKey')
    # Search preset labels are generated from their stable IDs by SearchPresetCatalog.
    $dynamicSearchPresetKey = $value.resource -eq 'IDD_FIND' -and $key -like 'fbe.search_preset.*' -and
        $consumerText.Contains('StableBuiltInLocalizationKey') -and $consumerText.Contains('FbeLoadRuntimeStringByKey')
    $dynamicQualityRuleKey = $value.resource -eq 'IDD_FB2_QUALITY_RESULTS' -and $key -like 'fbe.quality.rule.*' -and
        $consumerText.Contains('L"fbe.quality.rule." + suffix') -and
        $consumerText.Contains('L"Q-' + $key.Substring('fbe.quality.rule.'.Length).ToUpperInvariant() + '"')
    $dynamicQualityHelpKey = $value.resource -eq 'IDD_FB2_QUALITY_RESULTS' -and
        ($key -like 'fbe.quality.detail.*' -or $key -like 'fbe.quality.action.*') -and
        $consumerText.Contains('L"' + $key.Substring(0, $key.LastIndexOf('.') + 1) + '"') -and
        $consumerText.Contains('suffix = L"' + $key.Substring($key.LastIndexOf('.') + 1) + '"')
    $dynamicFb2OperationKey = $false
    if ($value.resource -eq 'Fb2OperationsDialog' -and $key -match '^fbe\.fb2_operations\.([a-z0-9_]+)$') {
        $operationSuffix = $Matches[1]
        $dynamicFb2OperationKey = $consumerText.Contains('L"fbe.fb2_operations.") + suffix') -and
            $consumerText.Contains('L"' + $operationSuffix + '"')
        if (-not $dynamicFb2OperationKey -and $operationSuffix -match '^(engine_|output_)([a-z0-9_]+)$') {
            $dynamicFb2OperationKey = $consumerText.Contains('L"fbe.fb2_operations.' + $Matches[1] + '") + suffix') -and
                $consumerText.Contains('L"' + $Matches[2] + '"')
        }
    }
    $dynamicProfileComponentKey = $false
    if ($value.resource -eq 'IDD_PROFILE_TRANSFER' -and $key -cmatch '^fbe\.profile\.component\.([a-z0-9_]+)$') {
        $component = [regex]::Escape($Matches[1])
        $names = [regex]::Match($consumerText, '(?s)const wchar_t\* names\[\]\s*=\s*\{([^}]+)\};').Groups[1].Value
        $dynamicProfileComponentKey = $consumerText.Contains('CString(L"fbe.profile.component.") + names[i]') -and
            $consumerText.Contains('FbeLoadRuntimeStringByKey(key, fallback[i])') -and
            $names -cmatch ('L"' + $component + '"')
    }
    # Keep the translated legacy prompt; IFileSaveDialog now owns the visible
    # overwrite confirmation in the user's Windows UI language.
    $nativeOverwritePrompt = $key -eq 'fbe.quality.save.overwrite' -and
        $consumerText.Contains('request.overwritePrompt = true') -and
        $consumerText.Contains('FDEOR_DEFAULT')
    # Palette loading happens before settings are opened; its warning is shown
    # by the frame after startup, rather than by the General settings page.
    $paletteStartupWarning = $key -eq 'fbe.settings.palette.startup_error' -and
        $paletteWarningHandler.Contains('FbeLoadRuntimeStringByKey(L"' + $key + '"') -and
        $paletteWarningHandler.Contains('U::MessageBox(m_hWnd, message,')
    $toolbarRestoreWarning = $key -in @('fbe.settings.main_toolbar_icon_size.failed', 'fbe.settings.main_toolbar_icon_size.restore_failed', 'fbe.settings.script_icon_size.failed') -and
        $settingsFrameHandler.Contains('FbeLoadRuntimeStringByKey(L"' + $key + '"') -and
        $settingsFrameHandler.Contains('MessageBox(message,')
    $nbspHistoryWarning = $key -eq 'fbe.settings.editor.nbsp_history_changed' -and
        $mainFrameSource.Contains('MessageBox(FbeLoadRuntimeStringByKey(L"' + $key + '"') -and
        $mainFrameSource.Contains('HasNbspDisplayHistory()')
    $retainedReplacement = Test-ReplacedDialogKey $key
    $retiredDescriptionAction = $value.resource -eq 'runtime/main.js' -and (Test-RetiredDescriptionAction $key $consumerText)
    $dynamicDescriptionKey = $value.resource -eq 'runtime/main.js' -and
        (Test-DescriptionRuntimeKey $key $consumerText)
    # Retain the former fixed plural for older clients; the live summary uses
    # localized plural forms instead. Verify the replacement and its consumer.
    $retainedDescriptionPlural = $key -eq 'fbe.description.binary_files' -and
        (Test-DescriptionPluralReplacement $consumerText) -and
        $null -ne $catalog.strings.PSObject.Properties['fbe.description.binary_file_forms']
    if (-not $genericBinding -and -not $batchConversionBinding -and -not $manifestDrivenBackgroundPreset -and -not $dynamicSearchPresetKey -and
        -not $dynamicQualityRuleKey -and -not $dynamicQualityHelpKey -and -not $dynamicFb2OperationKey -and -not $nativeOverwritePrompt -and
        -not $dynamicProfileComponentKey -and -not $retainedReplacement -and -not $retiredDescriptionAction -and -not $dynamicDescriptionKey -and -not $retainedDescriptionPlural -and -not $paletteStartupWarning -and -not $toolbarRestoreWarning -and -not $nbspHistoryWarning -and -not $consumerText.Contains($key)) {
        throw "JSON dialog key has no binding in its concrete runtime consumer: $key ($($value.resource))."
    }
}

if (-not $bindingSource.Contains('FbeApplyRuntimeDialogLocalization')) {
    throw 'The generic runtime dialog binding is missing.'
}

# IDD_ADDIMAGE deliberately reuses IDCANCEL as the semantic "No" button.
# It must retain that identity after WM_INITDIALOG, rather than inherit the
# unrelated input-box Cancel caption from a later manual override.
$addImageSource = Get-Content -Raw -LiteralPath (Join-Path $repoRoot 'src\fbe\FBEview.h')
$addImageBlock = [regex]::Match($addImageSource, '(?s)class CAddImageDlg.*?(?=template<class T, int chgID>)').Value
if ([string]::IsNullOrEmpty($addImageBlock)) { throw 'CAddImageDlg definition is missing.' }
foreach ($required in @(
    'SetProp(m_hWnd, L"FBE_SKIP_SYSTEM_DIALOG_LOCALIZATION", reinterpret_cast<HANDLE>(1))',
    'FbeApplyRuntimeDialogLocalization(m_hWnd, IDD_ADDIMAGE)',
    'SetDlgItemText(m_hWnd, IDCANCEL, FbeLoadRuntimeStringByKey(L"fbe.dialog.idd_addimage.no", L"No"))',
    'COMMAND_ID_HANDLER(IDCANCEL, OnBtnClicked)',
    'wID == IDYES ? true : false'
)) {
    if (-not $addImageBlock.Contains($required)) { throw "IDD_ADDIMAGE No-button runtime contract is missing: $required" }
}
if ($addImageBlock.Contains('fbe.dialog.idd_inputbox.cancel')) {
    throw 'CAddImageDlg must not replace its No button with the input-box Cancel key.'
}
if ($mainFrameSource -notmatch 'GetProp\(hChildWnd, L"FBE_SKIP_SYSTEM_DIALOG_LOCALIZATION"\) == NULL') {
    throw 'The system-dialog localization hook no longer honors the per-dialog skip property.'
}
$addImageNo = $catalog.strings.'fbe.dialog.idd_addimage.no'
if ($null -eq $addImageNo -or $addImageNo.resource -ne 'IDD_ADDIMAGE' -or $addImageNo.targetId -ne 'IDCANCEL') {
    throw 'IDD_ADDIMAGE + IDCANCEL must be bound to fbe.dialog.idd_addimage.no.'
}
foreach ($language in $catalog.targetLanguages) {
    if ([string]::IsNullOrWhiteSpace($addImageNo.translations.$language)) { throw "IDD_ADDIMAGE No translation is missing: $language" }
}
Write-Host "Runtime dialog coverage verified: $(@($catalog.strings.PSObject.Properties).Count) catalog keys."
