[CmdletBinding()]
param([string]$FbeExe = (Join-Path $PSScriptRoot '../../out/Release/FBE.exe'))
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
if (-not ('FbeHiddenWindowsDesktop' -as [type])) {
    Add-Type -Path (Join-Path $PSScriptRoot 'HiddenWindowsDesktop.cs')
}
$utf8 = [Text.UTF8Encoding]::new($false)
foreach ($mode in 'portable', 'installed') {
    $runtime = New-IsolatedFbeRuntime -FbeExe $FbeExe -Name "profile-migration-$mode"
    $desktop = $null
    $passed = $false
    try {
        $settings = Join-Path $runtime.DataPath 'Settings'
        $scripts = if ($mode -eq 'portable') { Join-Path $runtime.DataPath 'Scripts' } else { Join-Path $settings 'Scripts' }
        $marker = Join-Path $runtime.Root 'imported-script-ran.txt'
        $null = New-IsolatedFbeSettingsSeed -Isolation $runtime
        $settingsXml = Join-Path $settings 'Settings.xml'
        [xml]$previous = Get-Content -Raw -LiteralPath $settingsXml
        $general = $previous.SelectSingleNode('/FBE/Settings[@ID="0"]')
        $preserved = $general.SelectSingleNode('ColorBG')
        if (!$preserved) { $preserved = $general.AppendChild($previous.CreateElement('ColorBG')) }
        $preserved.InnerText = '1193046'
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
        }
        $manifest = [ordered]@{ formatVersion = 1; fbeVersion = '3.0.11'; components = @('general','scripts'); files = @() }
        $pending = Join-Path $settings 'Profile.pending.zip'
        $zip = [IO.Compression.ZipFile]::Open($pending, [IO.Compression.ZipArchiveMode]::Create)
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
        $process = $desktop.Start($runtime.Exe, $runtime.Root, [string[]]@("--$mode", '-b', $report), $options)
        $code = Wait-IsolatedFbeProcess -Process $process -Isolation $runtime -Scenario "profile-migration-$mode" -Report $report -TimeoutSeconds 60
        if ($code -ne 0 -or (Get-Content -Raw -LiteralPath $report) -notmatch 'result=PASS' -or
            (Get-Content -Raw -LiteralPath $output) -ne 'PASS' -or (Test-Path -LiteralPath $pending) -or
            (Test-Path -LiteralPath $marker) -or !(Test-Path -LiteralPath (Join-Path $scripts 'HTML/profile-check.htm'))) {
            throw "Profile migration failed in $mode"
        }
        [xml]$loaded = Get-Content -Raw -LiteralPath $settingsXml
        $general = $loaded.SelectSingleNode('/FBE/Settings[@ID="0"]')
        if ($general.ShowFullPathInWindowTitle -notin '1', 'true' -or $general.ColorBG -ne '1193046' -or
            ($mode -eq 'portable' -and [IO.Path]::IsPathRooted($general.ScriptsFolder))) {
            throw "Incorrect selective merge or relocation in $mode"
        }
        $passed = $true
        Write-Host "PASS: profile import at startup, selective settings, relocated scripts and no script auto-run ($mode)."
    } finally {
        if ($desktop) { $desktop.Dispose() }
        Complete-IsolatedFbeRuntime -Isolation $runtime -Passed $passed
    }
}
