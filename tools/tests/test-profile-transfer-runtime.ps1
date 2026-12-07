[CmdletBinding()]
param([string]$FbeExe = (Join-Path $PSScriptRoot '../../out/Release/FBE.exe'))
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
if (-not ('FbeHiddenWindowsDesktop' -as [type])) {
    Add-Type -Path (Join-Path $PSScriptRoot 'HiddenWindowsDesktop.cs')
}
$utf8 = [Text.UTF8Encoding]::new($false)
foreach ($mode in 'portable', 'installed') {
    $runtime = New-IsolatedFbeRuntime -FbeExe $FbeExe -Name "profile-migration-$mode" -AbandonedRuntimeSweepDone
    $desktop = $null
    $passed = $false
    try {
        $settings = Join-Path $runtime.DataPath 'Settings'
        $scripts = if ($mode -eq 'portable') { Join-Path $runtime.DataPath 'Scripts' } else { Join-Path $settings 'Scripts' }
        $marker = Join-Path $runtime.Root 'imported-script-ran.txt'
        $originalScripts = Join-Path $runtime.Root 'original-scripts'
        $null = New-IsolatedFbeSettingsSeed -Isolation $runtime -StartupScriptsDirectory $originalScripts
        'function Run() {}' | Set-Content -LiteralPath (Join-Path $originalScripts 'existing.js') -Encoding utf8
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
    if (!cardFound) throw new Error("Missing card for the relocated script");
    if (!api.WriteTextFile(@@OUTPUT@@, "PASS") || !api.ExitApplication())
        throw new Error("Could not finish test");
}
'@.Replace('@@SCRIPTS@@', (ConvertTo-Json -Compress -InputObject $scripts)).
            Replace('@@OUTPUT@@', (ConvertTo-Json -Compress -InputObject $output))
        $entries = [ordered]@{
            'Settings/General.xml' = '<FBE><Settings ID="0"><ShowFullPathInWindowTitle>true</ShowFullPathInWindowTitle></Settings></FBE>'
            'Scripts/profile-verify.batch.js' = $verifier
            'Scripts/migration-check.js' = 'new ActiveXObject("Scripting.FileSystemObject").CreateTextFile(' +
                (ConvertTo-Json -Compress -InputObject $marker) + ',true).Close(); function Run() {}'
            'HTML/profile-check.htm' = '<title>Profile migration</title>'
            'ScriptCardsForScripts/migration-check.js.json' = '{"schema":1,"title":"Migrated card","version":"1.0","summary":"Migration fixture","description":"Migration fixture","scope":"book","modifiesDocument":false,"requiresSelection":false,"usage":[],"warnings":[],"authors":[{"name":"Fixture","role":"author"}],"dependencies":[],"dependenciesComplete":true,"sourceRevision":{"algorithm":"sha256-raw-js-v1","sha256":null,"reviewStatus":"unknown"}}'
            'Plugins/export-html.json' = '{"schemaVersion":1,"values":{"CustomFontFamily":"Проверка"}}'
        }
        $manifest = [ordered]@{ formatVersion = 1; fbeVersion = '3.0.11'; components = @('general','scripts','script-identity','plugins'); files = @() }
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
            $queueReport = Join-Path $runtime.Root "queue-$step.txt"
            $queueProcess = $desktop.Start($runtime.Exe, $runtime.Root, [string[]]@("--$mode", '-b', $queueReport), $queueOptions)
            $exitCode = Wait-IsolatedFbeProcess -Process $queueProcess -Isolation $runtime -Scenario "profile-queue-$step-$mode" -Report $queueReport -TimeoutSeconds 60
            $result = Get-Content -Raw -LiteralPath $queueReport
            if ($exitCode -ne 0 -or $result -notmatch 'result=PASS' -or !(Test-Path -LiteralPath $pending)) {
                throw "Profile queue failed for $step in $mode. $result"
            }
        }
        Queue-TestProfile $incoming 'import'
        $backups = @(Get-ChildItem -LiteralPath (Join-Path $settings 'ProfileBackups') -Filter '*.zip')
        if ($backups.Length -ne 1) { throw 'Profile import did not create an automatic backup.' }
        $process = $desktop.Start($runtime.Exe, $runtime.Root, [string[]]@("--$mode", '-b', $report), $options)
        $code = Wait-IsolatedFbeProcess -Process $process -Isolation $runtime -Scenario "profile-migration-$mode" -Report $report -TimeoutSeconds 60
        if ($code -ne 0 -or (Get-Content -Raw -LiteralPath $report) -notmatch 'result=PASS' -or
            (Get-Content -Raw -LiteralPath $output) -ne 'PASS' -or (Test-Path -LiteralPath $pending) -or
            (Test-Path -LiteralPath $marker) -or !(Test-Path -LiteralPath (Join-Path $scripts 'HTML/profile-check.htm'))) {
            throw "Profile migration failed in $mode"
        }
        [xml]$loaded = Get-Content -Raw -LiteralPath $settingsXml
        $general = $loaded.SelectSingleNode('/FBE/Settings[@ID="0"]')
        $pluginPath = if ($mode -eq 'portable') { 'Plugins/export-html.json' } else { 'Plugins/export-html.profile.json' }
        $plugin = Get-Content -Raw -LiteralPath (Join-Path $settings $pluginPath) | ConvertFrom-Json
        if ($general.ShowFullPathInWindowTitle -notin '1', 'true' -or $general.ColorBG -ne '1193046' -or
            $plugin.values.CustomFontFamily -ne 'Проверка' -or
            ($mode -eq 'portable' -and [IO.Path]::IsPathRooted($general.ScriptsFolder))) {
            throw "Incorrect selective merge or relocation in $mode"
        }
        Queue-TestProfile $backups[0].FullName 'restore'
        $process = $desktop.Start($runtime.Exe, $runtime.Root, [string[]]@("--$mode", '-b', $report), $options)
        $code = Wait-IsolatedFbeProcess -Process $process -Isolation $runtime -Scenario "profile-restore-$mode" -Report $report -TimeoutSeconds 60
        [xml]$restored = Get-Content -Raw -LiteralPath $settingsXml
        if ($code -ne 0 -or (Test-Path -LiteralPath $pending) -or
            $restored.SelectSingleNode('/FBE/Settings[@ID="0"]').ShowFullPathInWindowTitle -ne 'false') {
            throw "Backup restore failed in $mode."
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
        $passed = $true
        Write-Host "PASS: ZIP import, backup restore, $folder migration, selective settings, relocated scripts and no script auto-run ($mode)."
    } finally {
        if ($desktop) { $desktop.Dispose() }
        Complete-IsolatedFbeRuntime -Isolation $runtime -Passed $passed
    }
}
