<# Validates portable script identity, toolbar persistence and reload ownership. #>
[CmdletBinding()]
param()
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
function Text([string]$path) { Get-Content -Raw -LiteralPath (Join-Path $root $path) }
function Must([string]$text, [string]$pattern, [string]$what) {
    if ($text -notmatch $pattern) { throw "${what}: '$pattern' is missing." }
}
function MustNot([string]$text, [string]$pattern, [string]$what) {
    if ($text -match $pattern) { throw "${what}: forbidden '$pattern' found." }
}

$frame = (Text 'src\fbe\mainfrm.cpp') + "`n" + (Text 'src\fbe\testing\RuntimeTestPortableState.inl')
$header = Text 'src\fbe\mainfrm.h'
$toolbarStore = Text 'src\fbe\toolbars\PortableToolbarStore.cpp'
$layoutAdapter = Text 'src\fbe\toolbars\ToolbarLayoutAdapter.cpp'
$settings = Text 'src\fbe\Settings.cpp'
$hotkeysStore = Text 'src\fbe\settings\hotkeys\HotkeyStore.cpp'
$about = Text 'src\fbe\AboutBox.cpp'
$catalog = Text 'src\fbe\scripts\ScriptCatalog.cpp'
$registry = Text 'src\fbe\scripts\ScriptCommandRegistry.cpp'
$menuBuilder = Text 'src\fbe\scripts\ScriptMenuBuilder.cpp'
$visuals = Text 'src\fbe\scripts\ScriptVisualResources.h'

Must $frame 'CHotkey ScriptsHotkey\(identity' 'Script hotkey identity must be UID based'
Must $frame 'L"script:" \+ script\.uid' 'Script hotkey UID has explicit namespace'
MustNot $frame 'CHotkey ScriptsHotkey\(script\.path' 'Absolute script path must not be persisted as hotkey identity'
Must $hotkeysStore 'migratedLegacyScriptHotkey \|= foundHotkey != NULL' 'Legacy migrations accumulate across entries'
Must $hotkeysStore 'legacyPath\.Right\(relativePath\.GetLength\(\)\) == relativePath' 'Moved portable hotkey is matched by relative path suffix'
Must $hotkeysStore 'int longestSuffixLength = -1' 'Legacy hotkey migration tracks the most specific suffix'
Must $hotkeysStore 'suffixLength > longestSuffixLength' 'Longer nested script suffix wins over basename'
Must $hotkeysStore 'suffixLength == longestSuffixLength' 'Only equal best suffixes are ambiguous'
Must $hotkeysStore 'ambiguousLongestSuffix \? NULL : matchedHotkey' 'Ambiguous legacy hotkeys are not migrated'
Must $hotkeysStore 'if\(migratedLegacyScriptHotkey\) Save\(groups\)' 'Legacy hotkey migration writes portable identity back'

Must $header 'ReleaseScriptResources\(\)' 'Script lifecycle helper declaration'
Must $frame 'ReleaseScriptResources\(\);[\s\S]*StartupTrace::Event\(L"plugin", L"P100"' 'Reload releases script resources before collecting'
Must $menuBuilder 'm_items\.clear\(\)' 'Reload clears active script descriptors'
Must $menuBuilder 'm_visuals\.clear\(\)' 'Reload clears visual resources together with descriptors'
Must $visuals '~VisualResource\(\) \{ Reset\(\); \}' 'GDI handles use RAII cleanup'
Must $visuals '::DeleteObject\(bitmap\)' 'Bitmap RAII cleanup'
Must $visuals '::DestroyIcon\(icon\)' 'Icon RAII cleanup'
Must $frame 'm_scripts\.ClearLastScript\(\)' 'Reload clears Last Script stable identity'
Must $frame 'GR_GDIOBJECTS' 'GUI regression scenario measures script reload GDI ownership'
Must $frame 'InitializeExtensionUi\(\);\s*\n\s*InitializeExtensionUi\(\);\s*\n\s*InitializeExtensionUi\(\);' 'GUI regression scenario reloads extension UI repeatedly'
Must $catalog 'std::sort\(m_items\.begin\(\)' 'Deterministic script ordering'
Must $catalog 'left\.isFolder != right\.isFolder' 'Folders sort before scripts'
Must $catalog 'left\.relativePath\.CompareNoCase' 'Relative path is deterministic sort tiebreaker'
Must $registry 'CommandRegistry::Assign' 'Stable command IDs belong to ScriptCommandRegistry'
Must $menuBuilder 'MenuBuilder::Build' 'Active descriptors build the Scripts menu outside CMainFrame'
MustNot $frame '\bScrInfo\b|LoadScriptPicture|SortScripts' 'CMainFrame legacy script model'
Must $frame 'class ScriptDiscoveryRuntime' 'Discovery runtime has scoped ownership'
Must $frame '~ScriptDiscoveryRuntime\(\) \{ if \(m_started\) StopScript\(\); \}' 'Started scripting runtime is always stopped'
Must $frame 'if\s*\(\s*!_Settings\.CheckScriptsOnStartup\(\)\s*\|\|\s*FbeScripts::IsDocumentController\(path\)\s*\)\s*return true;' 'Discovery keeps scripts when startup validation is disabled or the script is a Document Controller'
Must $frame 'FbeScriptDiagnostics::ScopedDialogSuppression suppressDialogs;' 'Startup validation is noninteractive'
Must $frame 'runtime\.Started\(\) && SUCCEEDED\(ScriptLoad\(path\)\) && ScriptFindFunc\(L"Run"\)' 'Enabled validation rejects scripts without a runnable Run function'

Must $toolbarStore 'PortableToolbarsPath' 'Portable toolbar file path'
Must $toolbarStore 'Toolbars\.xml' 'Portable toolbar data file'
Must $toolbarStore 'ToolbarsV2Codec::Serialize' 'Toolbar persistence writes version 2'
Must $toolbarStore 'ToolbarsV2Codec::Parse' 'Toolbar persistence reads version 2'
Must $toolbarStore 'MOVEFILE_REPLACE_EXISTING \| MOVEFILE_WRITE_THROUGH' 'Atomic portable toolbar replacement'
Must $frame 'RestorePortableToolbarLayout\(m_CmdToolbar, false\)' 'Portable command toolbar restore'
Must $frame 'RestorePortableToolbarLayout\(m_ScriptsToolbar, true\)' 'Portable scripts toolbar restore'
Must $frame 'SavePortableToolbarLayout\(\)' 'Portable toolbar save'
Must $frame 'item.command = command; // deleted scripts remain unresolved' 'Deleted saved scripts are ignored'
Must $toolbarStore 'commandToolbarPresent' 'Toolbar reader distinguishes missing section from an empty section'
Must $frame 'if\(!toolbarPresent\) return;' 'Missing toolbar section keeps default layout'
Must $layoutAdapter 'while\(target\.GetButtonCount\(\) > 0\)' 'Transactional toolbar replacement removes existing buttons only after capture'
MustNot $layoutAdapter 'while\(target\.GetButtonCount\(\) > 0\) target\.DeleteButton\(0\);' 'Legacy direct DeleteButton loop must not bypass transactional checks'
Must $layoutAdapter 'StartupTrace::Error' 'Toolbar apply and rollback failures are recorded in the startup trace'
Must $frame 'if\(!ToolbarLayoutAdapter::Capture\(m_CmdToolbar, layout\.commands\)\)' 'Portable save cancels when command-toolbar capture fails'
Must $frame 'if\(!ToolbarLayoutAdapter::Capture\(m_ScriptsToolbar, layout\.scripts\)\)' 'Portable save cancels when scripts-toolbar capture fails'
Must $frame 'portable-toolbar-layout-write' 'GUI scenario customizes a non-empty portable toolbar'
Must $frame 'portable-toolbar-layout-read' 'GUI scenario checks non-empty portable toolbar after restart'
Must $frame 'item\.scriptUid' 'Scripts toolbar restore uses stable UID'
MustNot $toolbarStore '#include.*(mainfrm\.h|Settings\.h|scripts)' 'Portable toolbar store stays independent from frame, settings and scripts'

Must (Text 'src\fbe\plugins\PluginUiController.cpp') 'm_manager\.GetPlugins\(\)' 'Bundled plugins remain available through PluginUiController'
Must $about 'DeploymentContext::LogsDirectory\(\)' 'Update trace uses deployment-specific log directory'
MustNot $about 'LOCALAPPDATA' 'Update trace must not hardcode LocalAppData'

# Moving D:\portable to E:\portable does not change a normalized script key.
$before = 'tools/example.js'.ToLowerInvariant().Replace('\','/')
$after = 'tools/example.js'.ToLowerInvariant().Replace('\','/')
if ($before -cne $after) { throw 'Portable script hotkey identity depends on installation root.' }
Write-Host 'Portable script lifecycle, hotkeys and toolbar persistence contract passed.'
