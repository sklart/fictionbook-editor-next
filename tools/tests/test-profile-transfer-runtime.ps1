[CmdletBinding()]
param(
    [string]$FbeExe = (Join-Path $PSScriptRoot '../../out/Release/FBE.exe'),
    [switch]$Baseline,
    [switch]$Ribbon
)
$ErrorActionPreference = 'Stop'
if ($Baseline -and $Ribbon) { throw 'The baseline does not support Ribbon preferences.' }
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
if (-not ('FbeHiddenWindowsDesktop' -as [type])) {
    Add-Type -Path (Join-Path $PSScriptRoot 'HiddenWindowsDesktop.cs')
}
$utf8 = [Text.UTF8Encoding]::new($false)
$portableTransfer = $null
$ribbonPreferences = @{
    portable = @{ InterfaceStyle = 'ribbon'; RibbonCollapsed = 'true'; RibbonTab = '7'; RibbonQuickAccess = '57603,57601,57643' }
    installed = @{ InterfaceStyle = 'classic'; RibbonCollapsed = 'false'; RibbonTab = '1'; RibbonQuickAccess = 'none' }
}
function Assert-RibbonPreferences([Xml.XmlElement]$General, [hashtable]$Expected, [string]$Context) {
    foreach ($name in $Expected.Keys) {
        $element = $General.SelectSingleNode($name)
        if (!$element -or $element.InnerText -cne $Expected[$name]) {
            throw "$Context changed $name. Expected '$($Expected[$name])', got '$($element.InnerText)'."
        }
    }
}
foreach ($mode in 'portable', 'installed') {
    $runtime = New-IsolatedFbeRuntime -FbeExe $FbeExe -Name "profile-migration-$mode" -AbandonedRuntimeSweepDone
    $desktop = $null
    $passed = $false
    try {
        $settings = Join-Path $runtime.DataPath 'Settings'
        $scripts = if ($mode -eq 'portable') { Join-Path $runtime.DataPath 'Scripts' } else { Join-Path $settings 'Scripts' }
        $marker = Join-Path $runtime.Root 'imported-script-ran.txt'
        $originalScripts = Join-Path $runtime.Root 'original-profile/Scripts'
        $null = New-IsolatedFbeSettingsSeed -Isolation $runtime -StartupScriptsDirectory $originalScripts
        'function Run() {}' | Set-Content -LiteralPath (Join-Path $originalScripts 'existing.js') -Encoding utf8
        $originalHash = (Get-FileHash -LiteralPath (Join-Path $originalScripts 'existing.js')).Hash
        New-Item -ItemType Directory -Force -Path $scripts | Out-Null
        $managedScript = Join-Path $scripts 'managed-keep.js'
        $unmanagedFile = Join-Path $scripts 'notes.custom'
        '// Original managed script' | Set-Content -LiteralPath $managedScript -Encoding utf8
        'Unrelated user data' | Set-Content -LiteralPath $unmanagedFile -Encoding utf8
        $managedHash = (Get-FileHash -LiteralPath $managedScript).Hash
        $unmanagedHash = (Get-FileHash -LiteralPath $unmanagedFile).Hash
        $uid = '5f000001-0bbb-433c-933b-376262e2191e'
        $fixtureRegistry = [Collections.Generic.List[string]]::new()
        $fixtureRegistry.Add("<Script uid=""$uid"" path=""existing.js"" fingerprint="""" />")
        $fixtureCards = Join-Path $settings 'ScriptCards/_external'
        New-Item -ItemType Directory -Force -Path $fixtureCards | Out-Null
        $primaryCard = $null
        $number = 0
        foreach ($group in 'first','second','third') {
            $number++
            $relative = "$group/same.js"
            $file = Join-Path $originalScripts $relative
            New-Item -ItemType Directory -Force -Path (Split-Path -Parent $file) | Out-Null
            [IO.File]::WriteAllText($file, "function Run() { return '$group'; }", $utf8)
            $scriptUid = ('00000000-0000-4000-8000-{0:d12}' -f $number)
            $fixtureRegistry.Add("<Script uid=""$scriptUid"" path=""$relative"" fingerprint="""" />")
            $sha = [Security.Cryptography.SHA256]::Create()
            try { $key = [BitConverter]::ToString($sha.ComputeHash([Text.Encoding]::Unicode.GetBytes($file.ToLowerInvariant()))) }
            finally { $sha.Dispose() }
            $storedName = $key.Replace('-', '').ToLowerInvariant() + '.json.fbe-external'
            $title = if ($group -eq 'first') { 'First card' } else { 'Second card' }
            $card = [ordered]@{
                schema = 1; title = $title; version = '1.0'; summary = 'Fixture'; description = 'Fixture'
                scope = 'book'; modifiesDocument = $false; requiresSelection = $false; usage = @(); warnings = @()
                authors = @(@{name='Fixture'; role='author'}); dependencies = @(); dependenciesComplete = $true
                sourceRevision = @{algorithm='sha256-raw-js-v1'; reviewStatus='reviewed'; sha256=(Get-FileHash -LiteralPath $file).Hash.ToLowerInvariant()}
            } | ConvertTo-Json -Compress -Depth 6
            if ($group -eq 'first') { $primaryCard = $card }
            if ($group -eq 'third') { $card = $primaryCard }
            [IO.File]::WriteAllText((Join-Path $fixtureCards $storedName), $card, $utf8)
        }
        (@('<Scripts version="1">') + $fixtureRegistry + '</Scripts>') |
            Set-Content -LiteralPath (Join-Path $settings 'ScriptRegistry.xml') -Encoding unicode
        "<Toolbars version=""2""><Toolbar id=""scripts-main"" kind=""scripts""><Script uid=""$uid"" path=""existing.js"" name=""Existing"" /></Toolbar></Toolbars>" |
            Set-Content -LiteralPath (Join-Path $settings 'Toolbars.xml') -Encoding unicode
        "<?xml version=""1.0"" encoding=""utf-8""?><FBE><HkGroups><HkGroup><GroupName>Scripts</GroupName><Hotkeys><Hotkey><Name>script:$uid</Name><Accel>9;120</Accel></Hotkey></Hotkeys></HkGroup></HkGroups></FBE>" |
            Set-Content -LiteralPath (Join-Path $settings 'Hotkeys.xml') -Encoding utf8
        $settingsXml = Join-Path $settings 'Settings.xml'
        [xml]$previous = Get-Content -Raw -LiteralPath $settingsXml
        $general = $previous.SelectSingleNode('/FBE/Settings[@ID="0"]')
        $preserved = $general.SelectSingleNode('ColorBG')
        if (!$preserved) { $preserved = $general.AppendChild($previous.CreateElement('ColorBG')) }
        $preserved.InnerText = '1193046'
        $fullPath = $general.SelectSingleNode('ShowFullPathInWindowTitle')
        if (!$fullPath) { $fullPath = $general.AppendChild($previous.CreateElement('ShowFullPathInWindowTitle')) }
        $fullPath.InnerText = 'false'
        $previous.Save($settingsXml)
        $verify = Join-Path $scripts 'profile-verify.batch.js'
        $output = Join-Path $runtime.Root 'profile-verify.txt'
        $html = @'
<!DOCTYPE html><html><head><title>Profile dialog probe</title>
<script type="text/javascript">
function finish() {
    if (window.dialogArguments) {
        document.title = "@@MARKER@@";
        return;
    }
    window.returnValue = "@@MARKER@@";
    window.close();
}
window.onload = function() { window.setTimeout(finish, window.dialogArguments ? 100 : 600); };
</script></head><body>@@MARKER@@</body></html>
'@
        $stockHtml = Join-Path $runtime.Root 'HTML/profile-check.htm'
        $externalHtml = Join-Path (Split-Path -Parent $originalScripts) 'HTML/profile-check.htm'
        $legacyHtml = Join-Path $originalScripts 'HTML/legacy-profile.htm'
        foreach ($asset in @(@($stockHtml,'STOCK-ONLY'), @($externalHtml,'EXTERNAL-MARKER'), @($legacyHtml,'LEGACY-MARKER'))) {
            New-Item -ItemType Directory -Force -Path (Split-Path -Parent $asset[0]) | Out-Null
            [IO.File]::WriteAllText($asset[0], $html.Replace('@@MARKER@@', $asset[1]), $utf8)
        }
        $assetHashes = @(Get-FileHash -LiteralPath @($stockHtml, $externalHtml, $legacyHtml))
        $dialogScript = @'
function Run() {
    var api = window.external;
    var windowProbe = window.showModelessDialog("HTML/profile-check.htm", true, "dialogWidth:180px;dialogHeight:140px");
    var result = window.showModalDialog("HTML/profile-check.htm", "", "dialogWidth:180px;dialogHeight:140px");
    var modeless = windowProbe.document.title;
    windowProbe.close();
    api.SetScriptResult('["' + result + '","' + modeless + '"]');
}
'@
        $verifier = @'
function Run() {
    var api = window.external;
    if (api.GetScriptsRootDirectory().replace(/\\$/, "").toLowerCase() !== @@SCRIPTS@@.toLowerCase())
        throw new Error("Imported Scripts path");
    if (!api.FileExists(api.CombinePath(api.GetScriptsRootDirectory(), "migration-check.js")))
        throw new Error("Missing imported script");
    var scripts = JSON.parse(api.ListScripts()).scripts;
    var cardFound = false;
    for (var i = 0; i < scripts.length; ++i)
        if (/migration-check\.js$/i.test(scripts[i].path) && scripts[i].title === "Migrated card") cardFound = true;
    if (!@@BASELINE@@ && !cardFound) throw new Error("Missing card for the relocated script");
    var child = JSON.parse(api.RunDocumentScriptEx(api.CombinePath(@@SCRIPTS@@, "profile-dialog.js")));
    if (child.status !== "ok" || !child.result || child.result.join(",") !== "IMPORTED-MARKER,IMPORTED-MARKER") {
        api.WriteTextFile(@@OUTPUT@@, JSON.stringify(child));
        api.ExitApplication();
        return;
    }
    if (!api.WriteTextFile(@@OUTPUT@@, "PASS") || !api.ExitApplication())
        throw new Error("Could not finish test");
}
'@.Replace('@@SCRIPTS@@', (ConvertTo-Json -Compress -InputObject $scripts)).
            Replace('@@OUTPUT@@', (ConvertTo-Json -Compress -InputObject $output)).
            Replace('@@BASELINE@@', ([bool]$Baseline).ToString().ToLowerInvariant())
        $entries = [ordered]@{
            'Settings/General.xml' = '<FBE><Settings ID="0"><ShowFullPathInWindowTitle>true</ShowFullPathInWindowTitle></Settings></FBE>'
            'Scripts/profile-verify.batch.js' = $verifier
            'Scripts/migration-check.js' = 'new ActiveXObject("Scripting.FileSystemObject").CreateTextFile(' +
                (ConvertTo-Json -Compress -InputObject $marker) + ',true).Close(); function Run() {}'
            'Scripts/profile-dialog.js' = $dialogScript
            'Scripts/managed-keep.js' = '// Imported version'
            'HTML/profile-check.htm' = $html.Replace('@@MARKER@@', 'IMPORTED-MARKER')
            'Settings/Toolbars.xml' = '<Toolbars version="2"><Toolbar id="scripts-main" kind="scripts" name="Migration"><Script uid="migration" path="migration-check.js" name="Migrated" /><Script uid="kept" path="managed-keep.js" /><Script uid="missing" path="missing.js" name="Missing fixture" /></Toolbar></Toolbars>'
            'Settings/Hotkeys.xml' = '<?xml version="1.0" encoding="utf-8"?><FBE><HkGroups><HkGroup><GroupName>Scripts</GroupName><Hotkeys><Hotkey><Name>script:missing</Name><Accel>9;120</Accel></Hotkey></Hotkeys></HkGroup></HkGroups></FBE>'
            'ScriptCardsForScripts/migration-check.js.json' = '{"schema":1,"title":"Migrated card","version":"1.0","summary":"Migration fixture","description":"Migration fixture","scope":"book","modifiesDocument":false,"requiresSelection":false,"usage":[],"warnings":[],"authors":[{"name":"Fixture","role":"author"}],"dependencies":[],"dependenciesComplete":true,"sourceRevision":{"algorithm":"sha256-raw-js-v1","sha256":null,"reviewStatus":"unknown"}}'
            'Plugins/export-html.json' = '{"schemaVersion":1,"values":{"CustomFontFamily":"Проверка"}}'
        }
        $manifest = [ordered]@{ formatVersion = 1; fbeVersion = '3.0.11'; components = @('general','scripts','script-identity','plugins','toolbars','hotkeys'); files = @() }
        $entries['ScriptCards/orphan-card.json'] = $entries['ScriptCardsForScripts/migration-check.js.json']
        if ($Baseline) {
            $entries.Remove('ScriptCards/orphan-card.json')
            $entries.Remove('ScriptCardsForScripts/migration-check.js.json')
            $manifest.components = @($manifest.components | Where-Object { $_ -ne 'script-identity' })
        }
        $pending = Join-Path $settings 'Profile.pending.zip'
        $incoming = Join-Path $runtime.Root 'incoming-profile.zip'
        $zip = [IO.Compression.ZipFile]::Open($incoming, [IO.Compression.ZipArchiveMode]::Create)
        try {
            foreach ($key in $entries.Keys) {
                $bytes = $utf8.GetBytes($entries[$key])
                $hash = [Security.Cryptography.SHA256]::Create()
                try { $digest = [BitConverter]::ToString($hash.ComputeHash($bytes)).Replace('-', '').ToLowerInvariant() }
                finally { $hash.Dispose() }
                $manifest.files += @{ path = $key; sha256 = $digest }
                $stream = $zip.CreateEntry($key).Open()
                try { $stream.Write($bytes, 0, $bytes.Length) }
                finally { $stream.Dispose() }
            }
            $manifestBytes = $utf8.GetBytes(($manifest | ConvertTo-Json -Compress -Depth 6))
            $manifestStream = $zip.CreateEntry('manifest.json').Open()
            try { $manifestStream.Write($manifestBytes, 0, $manifestBytes.Length) }
            finally { $manifestStream.Dispose() }
        } finally { $zip.Dispose() }
        $desktop = [FbeHiddenWindowsDesktop]::new()
        $report = Join-Path $runtime.Root 'native.txt'
        $options = @{
            FBE_NEXT_TEST_MODE = '1'
            FBE_NEXT_TRACE = '1'
            FBE_NEXT_TEST_SCENARIO = 'document-automation-runtime'
            FBE_NEXT_TEST_AUTOMATION_SCRIPT = $verify
            FBE_NEXT_TEST_SETTINGS_DIRECTORY = $settings
        }
        function Queue-TestProfile([string]$source, [string]$step) {
            $queueOptions = $options.Clone()
            $queueOptions.FBE_NEXT_TEST_SCENARIO = 'profile-queue-runtime'
            $queueOptions.FBE_NEXT_TEST_PROFILE_SOURCE = $source
            if ($step -eq 'overlay') { $queueOptions.FBE_NEXT_TEST_PROFILE_RESTORE = '1' }
            if ($step -in 'restore','normal-restore') { $queueOptions.FBE_NEXT_TEST_PROFILE_RESTORE = '2' }
            if ($step -eq 'normal-restore') { $queueOptions.FBE_NEXT_TEST_PROFILE_CLOSE = '1' }
            if ($step -eq 'import') { $queueOptions.FBE_NEXT_TEST_PROFILE_LAYOUT = '1' }
            $queueReport = Join-Path $runtime.Root "queue-$step.txt"
            $queueProcess = $desktop.Start($runtime.Exe, $runtime.Root, [string[]]@("--$mode", '-b', $queueReport), $queueOptions)
            $exitCode = Wait-IsolatedFbeProcess -Process $queueProcess -Isolation $runtime -Scenario "profile-queue-$step-$mode" -Report $queueReport -TimeoutSeconds 60
            $result = Get-Content -Raw -LiteralPath $queueReport
            if ($exitCode -ne 0 -or $result -notmatch 'result=PASS' -or !(Test-Path -LiteralPath $pending)) {
                throw "Profile queue failed for $step in $mode. $result"
            }
            if ($step -eq 'import' -and ($result -notmatch 'from_archive=2\b' -or
                $result -notmatch 'unavailable=1\b')) {
                throw "Incorrect projected script counts in $mode. $result"
            }
            if ($step -eq 'overlay' -and $result -notmatch 'in_external=1\b') {
                throw "Restored external script was missing from the projection in $mode. $result"
            }
            if ($step -eq 'restore' -and ($result -notmatch 'files_to_remove=(\d+)' -or [int]$Matches[1] -lt 5)) {
                throw "Missing deletion preview for managed files in $mode. $result"
            }
        }
        if ($Baseline) {
            Copy-Item -LiteralPath $incoming -Destination $pending
        } else {
            Queue-TestProfile $incoming 'import'
            $backups = @(Get-ChildItem -LiteralPath (Join-Path $settings 'ProfileBackups') -Filter '*.zip')
            if ($backups.Length -ne 1) { throw 'Profile import did not create an automatic backup.' }
        }
        $process = $desktop.Start($runtime.Exe, $runtime.Root, [string[]]@("--$mode", '-b', $report), $options)
        $code = Wait-IsolatedFbeProcess -Process $process -Isolation $runtime -Scenario "profile-migration-$mode" -Report $report -TimeoutSeconds 60
        if ($Baseline) {
            $dialog = Get-Content -Raw -LiteralPath $output | ConvertFrom-Json
            if (($dialog.result -join ',') -ne 'STOCK-ONLY,STOCK-ONLY' -or
                !(Test-Path -LiteralPath (Join-Path $scripts 'HTML/profile-check.htm'))) {
                throw "Baseline did not reproduce stock HTML shadowing the imported file: $($dialog | ConvertTo-Json -Compress -Depth 5)"
            }
            Write-Host "BASELINE: both dialogs ran the stock HTML while the imported file existed ($mode)."
            $passed = $true
            continue
        }
        if ($code -ne 0 -or (Get-Content -Raw -LiteralPath $report) -notmatch 'result=PASS' -or
            (Get-Content -Raw -LiteralPath $output) -ne 'PASS' -or (Test-Path -LiteralPath $pending) -or
            (Test-Path -LiteralPath $marker) -or !(Test-Path -LiteralPath (Join-Path (Split-Path -Parent $scripts) 'HTML/profile-check.htm'))) {
            $detail = if (Test-Path -LiteralPath $output) { Get-Content -Raw -LiteralPath $output }
            throw "Profile migration failed in $mode. $detail"
        }
        [xml]$loaded = Get-Content -Raw -LiteralPath $settingsXml
        $general = $loaded.SelectSingleNode('/FBE/Settings[@ID="0"]')
        $pluginPath = if ($mode -eq 'portable') { 'Plugins/export-html.json' } else { 'Plugins/export-html.profile.json' }
        $plugin = Get-Content -Raw -LiteralPath (Join-Path $settings $pluginPath) | ConvertFrom-Json
        if ($general.ShowFullPathInWindowTitle -notin '1', 'true' -or $general.ColorBG -ne '1193046' -or
            $plugin.values.CustomFontFamily -ne 'Проверка' -or
            (Get-FileHash -LiteralPath $managedScript).Hash -eq $managedHash -or
            ($mode -eq 'portable' -and [IO.Path]::IsPathRooted($general.ScriptsFolder))) {
            throw "Incorrect selective merge or relocation in $mode"
        }
        $restoredVerifier = @'
function Run() {
    var api = window.external;
    if (api.GetScriptsRootDirectory().replace(/\\$/, "").toLowerCase() !== @@SCRIPTS@@.toLowerCase())
        throw new Error("Original script directory not restored");
    var result = api.RunDocumentScriptEx(api.CombinePath(@@SCRIPTS@@, "external-dialogs.js"));
    var probe = JSON.parse(result);
    if (probe.status !== "ok" || probe.result.join(",") !== "EXTERNAL-MARKER,LEGACY-MARKER")
        throw new Error("External and legacy HTML roots: " + result);
    api.WriteTextFile(@@OUTPUT@@, "RESTORED");
    api.ExitApplication();
}
'@.Replace('@@SCRIPTS@@', (ConvertTo-Json -Compress -InputObject $originalScripts)).
            Replace('@@OUTPUT@@', (ConvertTo-Json -Compress -InputObject $output))
        $options.FBE_NEXT_TEST_AUTOMATION_SCRIPT = Join-Path $originalScripts 'verify-original.batch.js'
        $restoredVerifier | Set-Content -LiteralPath $options.FBE_NEXT_TEST_AUTOMATION_SCRIPT -Encoding utf8
        @'
function Run() {
    var list = [window.showModalDialog("HTML/profile-check.htm", "", ""),
                window.showModalDialog("HTML/legacy-profile.htm", "", "")];
    window.external.SetScriptResult('["' + list.join('","') + '"]');
}
'@ | Set-Content -LiteralPath (Join-Path $originalScripts 'external-dialogs.js') -Encoding utf8
        Queue-TestProfile $backups[0].FullName 'overlay'
        $process = $desktop.Start($runtime.Exe, $runtime.Root, [string[]]@("--$mode", '-b', $report), $options)
        $code = Wait-IsolatedFbeProcess -Process $process -Isolation $runtime -Scenario "profile-overlay-$mode" -Report $report -TimeoutSeconds 60
        if ($code -ne 0 -or (Test-Path -LiteralPath $pending) -or
            (Get-Content -Raw -LiteralPath $output) -ne 'RESTORED' -or
            !(Test-Path -LiteralPath (Join-Path $scripts 'migration-check.js'))) {
            throw "Overlay restore did not restore the script path and preserve other files in $mode."
        }
        $changePaths = @($managedScript, $unmanagedFile, $settingsXml, $externalHtml, $stockHtml,
            (Join-Path $scripts 'migration-check.js'), (Join-Path $scripts 'profile-verify.batch.js'),
            (Join-Path $settings 'Toolbars.xml'), (Join-Path $settings $pluginPath))
        function Get-ProfileDigests {
            $result = foreach ($file in $changePaths) {
                if (Test-Path -LiteralPath $file) { (Get-FileHash -LiteralPath $file).Hash }
                else { '<missing>' }
            }
            return $result -join ','
        }
        function Invoke-QueuedResult([string]$scenario = 'profile-apply-result', [string]$Executable = $runtime.Exe) {
            $probeOptions = $options.Clone()
            $probeOptions.FBE_NEXT_TEST_SCENARIO = $scenario
            $child = $desktop.Start($Executable, $runtime.Root, [string[]]@("--$mode"), $probeOptions)
            return Wait-IsolatedFbeProcess -Process $child -Isolation $runtime -Scenario "$scenario-$mode" -Report $report -TimeoutSeconds 60
        }
        if ($mode -eq 'portable' -and !$Baseline) {
            $junction = Join-Path (Split-Path -Parent $runtime.Root) ('fp-' + [guid]::NewGuid().ToString('N'))
            New-Item -ItemType Junction -Path $junction -Target $runtime.Root | Out-Null
            try {
                $linkedEditor = Join-Path $junction 'FBE.exe'
                if ((Invoke-QueuedResult -Executable $linkedEditor) -ne 1) {
                    throw 'A portable startup through a junction reported an error while the queue was empty.'
                }
                [IO.File]::WriteAllText($pending, 'This fixture must not be accessed through a junction.')
                try {
                    $pendingHash = (Get-FileHash -LiteralPath $pending).Hash
                    if ((Invoke-QueuedResult -Executable $linkedEditor) -ne [int]0x8007000D -or
                        !(Test-Path -LiteralPath $pending) -or
                        (Get-FileHash -LiteralPath $pending).Hash -ne $pendingHash) {
                        throw 'An existing queued profile was not protected against access through a junction.'
                    }
                } finally { Remove-Item -LiteralPath $pending -Force }
            } finally { [IO.Directory]::Delete($junction) }
        }
        $deletion = Join-Path $scripts 'migration-check.js'
        $addition = Join-Path $scripts 'new-after-confirm.js'
        $approval = Join-Path $settings 'Profile.pending.approval'
        $backupDir = Join-Path $settings 'ProfileBackups'
        foreach ($change in 'added','changed-delete','changed-replace','swapped','missing-approval','cancel','rollback') {
            Queue-TestProfile $backups[0].FullName 'restore'
            $modified = if ($change -eq 'changed-replace') { $managedScript } else { $deletion }
            $originalBytes = [IO.File]::ReadAllBytes($modified)
            $expected = [int]0x8007051A # ERROR_REVISION_MISMATCH
            try {
                switch ($change) {
                    'added' { '// appeared after review' | Set-Content -LiteralPath $addition }
                    { $_ -in 'changed-delete','changed-replace' } { '// edited after review' | Set-Content -LiteralPath $modified }
                    'swapped' { Move-Item -LiteralPath $deletion -Destination $addition }
                    'missing-approval' { Remove-Item -LiteralPath $approval }
                    'cancel' { $expected = 0 }
                    'rollback' {
                        $locked = Get-Item -LiteralPath (Join-Path $scripts 'profile-verify.batch.js')
                        $locked.IsReadOnly = $true
                        $expected = [int]0x80070005
                    }
                }
                $snapshotBefore = Get-ProfileDigests
                $addedHash = if (Test-Path -LiteralPath $addition) { (Get-FileHash -LiteralPath $addition).Hash }
                $scenario = if ($change -eq 'cancel') { 'profile-cancel-result' } else { 'profile-apply-result' }
                $actual = Invoke-QueuedResult $scenario
                if ($actual -ne $expected -or (Test-Path -LiteralPath $pending) -or
                    (Test-Path -LiteralPath $approval) -or (Get-ProfileDigests) -ne $snapshotBefore -or
                    (Invoke-QueuedResult) -ne 1 -or
                    ($addedHash -and (Get-FileHash -LiteralPath $addition).Hash -ne $addedHash)) {
                    throw "Unsafe or unexpected exact restore result ($mode/$change, HRESULT $actual, expected $expected)"
                }
            } finally {
                if ($change -eq 'rollback' -and $locked) { $locked.IsReadOnly = $false }
                if (Test-Path -LiteralPath $addition) { Remove-Item -LiteralPath $addition }
                if ($change -in 'changed-delete','changed-replace','swapped') {
                    [IO.File]::WriteAllBytes($modified, $originalBytes)
                }
            }
        }
        $recovery = Get-ChildItem -LiteralPath $backupDir -Directory -Filter 'profile-*.files'
        if (@($recovery | Where-Object { Test-Path -LiteralPath (Join-Path $_.FullName 'plan.txt') }).Count -lt 7 -or
            @(Get-ChildItem -LiteralPath $backupDir -Filter 'cancelled-*.zip').Count -lt 7 -or
            @(Get-ChildItem -LiteralPath $backupDir -Filter 'cancelled-*.failure.txt').Count -lt 6) {
            throw "Exact restore did not retain the checked backups and diagnostic plans ($mode)"
        }
        Queue-TestProfile $backups[0].FullName 'normal-restore'
        $process = $desktop.Start($runtime.Exe, $runtime.Root, [string[]]@("--$mode", '-b', $report), $options)
        $code = Wait-IsolatedFbeProcess -Process $process -Isolation $runtime -Scenario "profile-restore-$mode" -Report $report -TimeoutSeconds 60
        [xml]$restored = Get-Content -Raw -LiteralPath $settingsXml
        $registry = [Xml.XmlDocument]::new()
        $registry.Load((Join-Path $settings 'ScriptRegistry.xml'))
        $toolbars = [Xml.XmlDocument]::new()
        $toolbars.Load((Join-Path $settings 'Toolbars.xml'))
        $hotkeys = [Xml.XmlDocument]::new()
        $hotkeys.Load((Join-Path $settings 'Hotkeys.xml'))
        if ($code -ne 0 -or (Test-Path -LiteralPath $pending) -or
            (Get-Content -Raw -LiteralPath $output) -ne 'RESTORED' -or
            $restored.SelectSingleNode('/FBE/Settings[@ID="0"]').ShowFullPathInWindowTitle -ne 'false' -or
            $registry.SelectSingleNode('/Scripts/Script[@path="existing.js"]').uid -ne $uid -or
            !$toolbars.SelectSingleNode("//Script[@uid='$uid']") -or
            $hotkeys.SelectSingleNode("//Hotkey[Name='script:$uid']/Accel").InnerText -ne '9;120' -or
            (Test-Path -LiteralPath (Join-Path $scripts 'migration-check.js')) -or
            (Test-Path -LiteralPath (Join-Path (Split-Path -Parent $scripts) 'HTML/profile-check.htm')) -or
            (Test-Path -LiteralPath (Join-Path $settings $pluginPath)) -or
            (Get-FileHash -LiteralPath $managedScript).Hash -ne $managedHash -or
            (Get-FileHash -LiteralPath $unmanagedFile).Hash -ne $unmanagedHash -or
            (Get-FileHash -LiteralPath (Join-Path $originalScripts 'existing.js')).Hash -ne $originalHash) {
            throw "Exact backup restore failed in $mode."
        }
        foreach ($asset in $assetHashes) {
            if ((Get-FileHash -LiteralPath $asset.Path).Hash -cne $asset.Hash) { throw "HTML asset changed: $($asset.Path)" }
        }
        $folder = if ($mode -eq 'portable') { 'Classic/Data' } else { 'Next/Settings' }
        $settingName = if ($mode -eq 'portable') { 'ShowFullPathInTitle' } else { 'ShowFullPathInWindowTitle' }
        $sourceFolder = Join-Path $runtime.Root $folder
        New-Item -ItemType Directory -Path $sourceFolder | Out-Null
        $sourceSettings = Join-Path $sourceFolder 'Settings.xml'
        "<FBE><Settings ID=""0""><$settingName>true</$settingName><UnsupportedProfileFixture>1</UnsupportedProfileFixture></Settings></FBE>" |
            Set-Content -LiteralPath $sourceSettings -Encoding utf8
        Queue-TestProfile $sourceSettings 'folder'
        $process = $desktop.Start($runtime.Exe, $runtime.Root, [string[]]@("--$mode", '-b', $report), $options)
        $code = Wait-IsolatedFbeProcess -Process $process -Isolation $runtime -Scenario "profile-folder-$mode" -Report $report -TimeoutSeconds 60
        [xml]$migrated = Get-Content -Raw -LiteralPath $settingsXml
        if ($code -ne 0 -or (Test-Path -LiteralPath $pending) -or
            $migrated.SelectSingleNode('/FBE/Settings[@ID="0"]').ShowFullPathInWindowTitle -ne 'true') {
            throw "Setting from $folder was not mapped after restart."
        }
        $templatePath = Join-Path $settings 'SearchTemplates.xml'
        $template = '<SearchTemplates version="1"><Template id="xml-' + $mode +
            '" name="XML multiline" context="source" regexp="1" matchCase="0" wholeWord="0" unicodeProperties="1" hasReplacement="0" xmlMode="pcre2" xmlMultiline="1" xmlDotAll="0"><Find>&lt;title&gt;\s*&lt;empty-line/&gt;</Find></Template></SearchTemplates>'
        $template | Set-Content -LiteralPath $templatePath -Encoding unicode -NoNewline
        $profileSettings = $migrated.SelectSingleNode('/FBE/Settings[@ID="0"]')
        $xmlOptions = $profileSettings.SelectSingleNode('XmlSearchOptions')
        if (!$xmlOptions) { $xmlOptions = $profileSettings.AppendChild($migrated.CreateElement('XmlSearchOptions')) }
        # Portable exports PCRE2 with absolute anchors, DOTALL, ASCII classes and Match case.
        $xmlOptions.InnerText = if ($mode -eq 'portable') { '507' } else { '133' }
        if ($Ribbon) {
            foreach ($name in $ribbonPreferences[$mode].Keys) {
                $element = $profileSettings.SelectSingleNode($name)
                if (!$element) { $element = $profileSettings.AppendChild($migrated.CreateElement($name)) }
                $element.InnerText = $ribbonPreferences[$mode][$name]
            }
        }
        $migrated.Save($settingsXml)
        $captured = Join-Path $runtime.Root 'transfer-v2.zip'
        $captureOptions = $options.Clone()
        $captureOptions.FBE_NEXT_TEST_SCENARIO = 'profile-capture-runtime'
        $captureOptions.FBE_NEXT_TEST_PROFILE_SOURCE = $captured
        $captureOptions.FBE_NEXT_TEST_PROFILE_SEARCH_TEMPLATES = '1'
        $captureProcess = $desktop.Start($runtime.Exe, $runtime.Root, [string[]]@("--$mode", '-b', $report), $captureOptions)
        if ((Wait-IsolatedFbeProcess -Process $captureProcess -Isolation $runtime -Scenario "profile-capture-$mode" -Report $report -TimeoutSeconds 60) -ne 0) {
            throw "Could not capture ZIP v2 ($mode)"
        }
        $zip = [IO.Compression.ZipFile]::OpenRead($captured)
        try {
            $manifestReader = [IO.StreamReader]::new($zip.GetEntry('manifest.json').Open())
            try { $cardManifest = $manifestReader.ReadToEnd() | ConvertFrom-Json }
            finally { $manifestReader.Dispose() }
            $one = $cardManifest.cards | Where-Object { $_.PSObject.Properties['scriptPath'] -and $_.scriptPath -eq 'first/same.js' }
            $two = $cardManifest.cards | Where-Object { $_.PSObject.Properties['scriptPath'] -and $_.scriptPath -eq 'second/same.js' }
            $three = $cardManifest.cards | Where-Object { $_.PSObject.Properties['scriptPath'] -and $_.scriptPath -eq 'third/same.js' }
            if ($cardManifest.formatVersion -ne 2 -or @($zip.Entries | Where-Object FullName -like 'ScriptCardsForScripts/*').Count -or
                !$one -or !$two -or !$three -or $one.file -ne $three.file -or $two.file -eq $one.file -or
                @($zip.Entries | Where-Object FullName -eq $one.file).Count -ne 1 -or
                $one.uid -ne '00000000-0000-4000-8000-000000000001') {
                throw "Incorrect card objects, paths or identities in ZIP v2 ($mode)"
            }
            $templateEntry = $zip.GetEntry('Settings/SearchTemplates.xml')
            if (!$templateEntry) { throw "Search templates missing from the profile export ($mode)." }
            $generalEntry = $zip.GetEntry('Settings/General.xml')
            if (!$generalEntry) { throw "Search preferences missing from the profile export ($mode)." }
            $generalReader = [IO.StreamReader]::new($generalEntry.Open())
            try {
                [xml]$exportedGeneralSettings = $generalReader.ReadToEnd()
                if ($exportedGeneralSettings.SelectSingleNode('/FBE/Settings[@ID="0"]/XmlSearchOptions').InnerText -ne $xmlOptions.InnerText) {
                    throw "Export changed the XML search preferences ($mode)."
                }
                if ($Ribbon) {
                    Assert-RibbonPreferences ($exportedGeneralSettings.SelectSingleNode('/FBE/Settings[@ID="0"]')) $ribbonPreferences[$mode] "Export ($mode)"
                }
            } finally { $generalReader.Dispose() }
            $templateReader = [IO.StreamReader]::new($templateEntry.Open(), [Text.Encoding]::Unicode)
            try {
                if ($templateReader.ReadToEnd() -cne $template) {
                    throw "Export changed the XML search mode or expression ($mode)."
                }
            } finally { $templateReader.Dispose() }
        } finally { $zip.Dispose() }
        $incomingV2 = $captured
        if ($mode -eq 'portable') { $portableTransfer = [IO.File]::ReadAllBytes($captured) }
        elseif ($portableTransfer) {
            $incomingV2 = Join-Path $runtime.Root 'incoming-from-portable.zip'
            [IO.File]::WriteAllBytes($incomingV2, $portableTransfer)
        }
        if ($Ribbon -and $mode -eq 'portable') {
            # Change the active values so importing the archive has an observable effect.
            [xml]$current = Get-Content -Raw -LiteralPath $settingsXml
            $currentGeneral = $current.SelectSingleNode('/FBE/Settings[@ID="0"]')
            foreach ($name in $ribbonPreferences.installed.Keys) {
                $currentGeneral.SelectSingleNode($name).InnerText = $ribbonPreferences.installed[$name]
            }
            $current.Save($settingsXml)
        }
        Move-Item -LiteralPath $templatePath -Destination (Join-Path $runtime.Root 'templates-before-v2.xml')
        Queue-TestProfile $incomingV2 'v2-transfer'
        $cardOptions = $options.Clone()
        $cardOptions.FBE_NEXT_TEST_SCENARIO = 'profile-card-state-runtime'
        $cardProcess = $desktop.Start($runtime.Exe, $runtime.Root, [string[]]@("--$mode", '-b', $report), $cardOptions)
        if ((Wait-IsolatedFbeProcess -Process $cardProcess -Isolation $runtime -Scenario "profile-card-state-$mode" -Report $report -TimeoutSeconds 60) -ne 0 -or
            (Get-Content -Raw -LiteralPath $report) -notmatch 'result=PASS' -or
            (Test-Path -LiteralPath $pending) -or (Test-Path -LiteralPath (Join-Path $settings 'ScriptCards/_objects'))) {
            throw "Card placement, identity or source verification failed in $mode"
        }
        [xml]$importedTemplates = Get-Content -Raw -LiteralPath $templatePath
        $importedTemplate = $importedTemplates.SelectSingleNode('/SearchTemplates/Template[@id="xml-portable"]')
        if (!$importedTemplate -or $importedTemplate.xmlMode -ne 'pcre2' -or
            $importedTemplate.xmlMultiline -ne '1' -or
            $importedTemplate.SelectSingleNode('Find').InnerText -ne '<title>\s*<empty-line/>') {
            throw "Import changed the XML search template or mode ($mode)."
        }
        [xml]$importedSettings = Get-Content -Raw -LiteralPath $settingsXml
        if ($importedSettings.SelectSingleNode('/FBE/Settings[@ID="0"]/XmlSearchOptions').InnerText -ne '507') {
            throw "Import changed the Portable XML search preferences ($mode)."
        }
        if ($Ribbon) {
            Assert-RibbonPreferences ($importedSettings.SelectSingleNode('/FBE/Settings[@ID="0"]')) $ribbonPreferences.portable "Import ($mode)"
            Write-Host "PASS: Ribbon mode, collapsed state, tab and ordered QAT across profile export and import ($mode)."
        }
        $passed = $true
        Write-Host "PASS: ZIP import, physical modal and modeless HTML dialogs, exact backup restore, stale-plan refusal, cancellation, rollback, ZIP v2 card bindings and revision status, $folder migration, selective settings and no script auto-run ($mode)."
    } finally {
        if ($desktop) { $desktop.Dispose() }
        Complete-IsolatedFbeRuntime -Isolation $runtime -Passed $passed
    }
}
