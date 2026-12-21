#Requires -Version 7.0
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$FbeExe,
    [string]$ArtifactDirectory,
    [switch]$HiddenDesktop,
    [switch]$IncludeClipboard,
    [switch]$Capture,
    [switch]$CheckProfileTransfer
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
. (Join-Path $PSScriptRoot 'RuntimeClipboardSnapshot.ps1')
$fixture = Join-Path $PSScriptRoot 'fixtures/soft-hyphens.fb2'
& (Join-Path $PSScriptRoot 'Compare-Fb2Semantic.ps1') -Expected $fixture -Actual $fixture
$isolation = New-IsolatedFbeRuntime -FbeExe $FbeExe -Name 'soft-hyphens'
$names = 'FBE_NEXT_TEST_MODE', 'FBE_NEXT_TEST_SCENARIO', 'FBE_NEXT_TEST_SHY_RESTART', 'FBE_NEXT_TEST_SHY_CLIPBOARD', 'FBE_NEXT_TEST_SHY_SAVE_FILE', 'FBE_NEXT_TEST_SHY_CAPTURE_DIR', 'FBE_NEXT_TEST_PROFILE_SOURCE'
$old = @{}
foreach ($name in $names) { $old[$name] = [Environment]::GetEnvironmentVariable($name) }
$passed = $false
$desktop = $null
try {
    if ($HiddenDesktop) {
        if (-not ('FbeHiddenWindowsDesktop' -as [type])) { Add-Type -Path (Join-Path $PSScriptRoot 'HiddenWindowsDesktop.cs') }
        $desktop = [FbeHiddenWindowsDesktop]::new()
    }
    $seed = New-IsolatedFbeSettingsSeed -Isolation $isolation -StartupScriptsDirectory (Join-Path $isolation.Root 'empty-scripts')
    $settings = [IO.File]::ReadAllText($seed).Replace('</Settings>', '<CustomDict>shy-regression.dic</CustomDict><CustomDictCodePage>65001</CustomDictCodePage></Settings>')
    [IO.File]::WriteAllText($seed, $settings, [Text.UTF8Encoding]::new($false))
    $inputBook = Join-Path $isolation.DataPath 'soft-hyphens.fb2'
    Copy-Item -LiteralPath $fixture -Destination $inputBook
    if ($Capture) {
        if (!$ArtifactDirectory) { throw 'Capture requires -ArtifactDirectory.' }
        $env:FBE_NEXT_TEST_SHY_CAPTURE_DIR = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($ArtifactDirectory)
        $null = New-Item -ItemType Directory -Force $env:FBE_NEXT_TEST_SHY_CAPTURE_DIR
    } else { $env:FBE_NEXT_TEST_SHY_CAPTURE_DIR = $null }
    $env:FBE_NEXT_TEST_MODE = '1'
    $env:FBE_NEXT_TEST_SCENARIO = 'soft-hyphens'
    foreach ($phase in 'initial', 'restart') {
        $report = Join-Path $isolation.DataPath "$phase.txt"
        $savedBook = Join-Path $isolation.DataPath "$phase-roundtrip.fb2"
        $env:FBE_NEXT_TEST_SHY_RESTART = if ($phase -eq 'restart') { '1' } else { $null }
        $env:FBE_NEXT_TEST_SHY_CLIPBOARD = if ($IncludeClipboard -and $phase -eq 'initial') { '1' } else { $null }
        $env:FBE_NEXT_TEST_SHY_SAVE_FILE = $savedBook
        $clipboard = if ($env:FBE_NEXT_TEST_SHY_CLIPBOARD) { Save-FbeRuntimeClipboard }
        try {
            $arguments = @('--portable', '-b', $report, $inputBook)
            $process = if ($desktop) { $desktop.Start($isolation.Exe, $isolation.Runtime, $arguments, $null) }
                else { Start-Process -FilePath $isolation.Exe -WorkingDirectory $isolation.Runtime -ArgumentList @('--portable','-b',('"'+$report+'"'),('"'+$inputBook+'"')) -WindowStyle Hidden -PassThru }
            $code = Wait-IsolatedFbeProcess -Process $process -Isolation $isolation -Scenario "soft-hyphens/$phase" -Report $report -TimeoutSeconds 90
        } finally { if ($clipboard) { Restore-FbeRuntimeClipboard $clipboard } }
        $result = Get-Content -LiteralPath $report -Raw
        if ($ArtifactDirectory) {
            $null = New-Item -ItemType Directory -Force $ArtifactDirectory
            Copy-Item -LiteralPath $report -Destination $ArtifactDirectory -Force
        }
        if ($code -ne 0 -or $result -notmatch '(?m)^result=PASS\r?$') { throw $result }
        & (Join-Path $PSScriptRoot 'Compare-Fb2Semantic.ps1') -Expected $fixture -Actual $savedBook
        $dictionary = Join-Path $isolation.DataPath 'Settings/shy-regression.dic'
        $entries = [IO.File]::ReadAllLines($dictionary, [Text.UTF8Encoding]::new($false, $true))
        if ($entries.Count -ne 1 -or $entries[0] -cne 'шзфвплщ') { throw 'Expected one canonical custom dictionary entry without SHY.' }
        Write-Output $result
    }
    if ($CheckProfileTransfer) {
        $value = '<FBE><Settings ID="0"><ShowSoftHyphens>true</ShowSoftHyphens></Settings></FBE>'
        $bytes = [Text.UTF8Encoding]::new($false).GetBytes($value)
        $digest = [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($bytes)).ToLowerInvariant()
        $manifest = @{ formatVersion = 1; fbeVersion = '3.0.12'; components = @('appearance'); files = @(@{path='Settings/Appearance.xml';sha256=$digest}) }
        $archive = Join-Path $isolation.DataPath 'appearance-import.zip'
        $zip = [IO.Compression.ZipFile]::Open($archive, [IO.Compression.ZipArchiveMode]::Create)
        try {
            $stream = $zip.CreateEntry('Settings/Appearance.xml').Open()
            try { $stream.Write($bytes, 0, $bytes.Length) } finally { $stream.Dispose() }
            $manifestBytes = [Text.UTF8Encoding]::new($false).GetBytes(($manifest | ConvertTo-Json -Compress -Depth 6))
            $stream = $zip.CreateEntry('manifest.json').Open()
            try { $stream.Write($manifestBytes, 0, $manifestBytes.Length) } finally { $stream.Dispose() }
        } finally { $zip.Dispose() }
        $env:FBE_NEXT_TEST_SCENARIO = 'profile-queue-runtime'
        $env:FBE_NEXT_TEST_PROFILE_SOURCE = $archive
        $report = Join-Path $isolation.DataPath 'profile-queue.txt'
        $process = if ($desktop) { $desktop.Start($isolation.Exe, $isolation.Runtime, @('--portable','-b',$report), $null) }
            else { Start-Process -FilePath $isolation.Exe -WorkingDirectory $isolation.Runtime -ArgumentList @('--portable','-b',('"'+$report+'"')) -WindowStyle Hidden -PassThru }
        $code = Wait-IsolatedFbeProcess -Process $process -Isolation $isolation -Scenario 'soft-hyphens/profile-queue' -Report $report -TimeoutSeconds 90
        $result = Get-Content -LiteralPath $report -Raw
        if ($ArtifactDirectory) { Copy-Item -LiteralPath $report -Destination $ArtifactDirectory -Force }
        if ($code -ne 0 -or $result -notmatch '(?m)^result=PASS\r?$') { throw $result }
        $backups = @(Get-ChildItem -LiteralPath (Join-Path $isolation.DataPath 'Settings/ProfileBackups') -Filter '*.zip')
        if ($backups.Count -ne 1) { throw 'Expected one automatic profile export.' }
        $zip = [IO.Compression.ZipFile]::OpenRead($backups[0].FullName)
        try {
            $entry = $zip.GetEntry('Settings/Appearance.xml')
            if (!$entry) { throw 'Appearance settings missing from profile export.' }
            $reader = [IO.StreamReader]::new($entry.Open())
            try { [xml]$exported = $reader.ReadToEnd() } finally { $reader.Dispose() }
            if ($exported.SelectSingleNode('/FBE/Settings[@ID="0"]/ShowSoftHyphens').InnerText -ne 'false') {
                throw 'Profile export did not preserve the disabled SHY setting.'
            }
        } finally { $zip.Dispose() }
        $env:FBE_NEXT_TEST_SCENARIO = 'soft-hyphens'
        $env:FBE_NEXT_TEST_SHY_RESTART = '1'
        $env:FBE_NEXT_TEST_SHY_CLIPBOARD = $null
        $env:FBE_NEXT_TEST_SHY_SAVE_FILE = $null
        $report = Join-Path $isolation.DataPath 'profile-import.txt'
        $process = if ($desktop) { $desktop.Start($isolation.Exe, $isolation.Runtime, @('--portable','-b',$report,$inputBook), $null) }
            else { Start-Process -FilePath $isolation.Exe -WorkingDirectory $isolation.Runtime -ArgumentList @('--portable','-b',('"'+$report+'"'),('"'+$inputBook+'"')) -WindowStyle Hidden -PassThru }
        $code = Wait-IsolatedFbeProcess -Process $process -Isolation $isolation -Scenario 'soft-hyphens/profile-import' -Report $report -TimeoutSeconds 90
        $result = Get-Content -LiteralPath $report -Raw
        if ($ArtifactDirectory) { Copy-Item -LiteralPath $report -Destination $ArtifactDirectory -Force }
        if ($code -ne 0 -or $result -notmatch '(?m)^result=PASS\r?$' -or $result -notmatch '(?m)^persisted-on=1\r?$') { throw $result }
        Write-Output 'Profile export OFF and imported ON: PASS'
    }
    $passed = $true
} finally {
    foreach ($name in $names) { [Environment]::SetEnvironmentVariable($name, $old[$name]) }
    if ($desktop) { $desktop.Dispose() }
    Complete-IsolatedFbeRuntime -Isolation $isolation -Passed $passed
}
