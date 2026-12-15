[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$InstallerPath,
    [Parameter(Mandatory)][string]$PreviousInstallerPath,
    [Parameter(Mandatory)][ValidatePattern('^[0-9a-fA-F]{64}$')][string]$ExpectedFbeSha256
)

$ErrorActionPreference = 'Stop'
if ($env:GITHUB_ACTIONS -cne 'true' -or $env:RUNNER_ENVIRONMENT -cne 'github-hosted') {
    throw 'This installer test requires a disposable GitHub-hosted Windows runner.'
}
$installer = (Resolve-Path -LiteralPath $InstallerPath).Path
$previous = (Resolve-Path -LiteralPath $PreviousInstallerPath).Path
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
if (-not ('FbeHiddenWindowsDesktop' -as [type])) { Add-Type -Path (Join-Path $PSScriptRoot 'HiddenWindowsDesktop.cs') }
$root = (New-Item -ItemType Directory -Path (Join-Path $env:RUNNER_TEMP "embedded-template-$([Guid]::NewGuid().ToString('N'))")).FullName
$installation = New-IsolatedFbeScratchDirectory -Name 'embedded-template-installed' -RuntimePayload
$directory = $installation.Root
$editor = Join-Path $directory 'FBE.exe'
$uninstaller = Join-Path $directory 'uninst.exe'
$oldTemplate = Join-Path $directory 'blank.fb2'
$oldTemplateHash = $null
$installedChecksPassed = $false

function Invoke-Nsis([string]$Executable, [string[]]$Arguments) {
    $process = Start-Process -FilePath $Executable -ArgumentList $Arguments -Wait -PassThru -WindowStyle Hidden
    if ($process.ExitCode -ne 0) { throw "NSIS failed (exit $($process.ExitCode)): $Executable" }
}

function Test-InstalledEditor([string]$Phase, [bool]$CheckLegacyBook) {
    $editorHash = (Get-FileHash -LiteralPath $editor).Hash
    if ($editorHash -ne $ExpectedFbeSha256) { throw "Installed editor does not match the candidate at $Phase." }
    Write-Host "Installed FBE.exe SHA-256 ($Phase) $editorHash"
    $iso = New-IsolatedFbeRuntime -FbeExe $editor -Name "embedded-template-installer-$Phase"
    $desktop = $null
    $passed = $false
    try {
        $scripts = Join-Path $iso.Root 'acceptance-scripts'
        $null = New-IsolatedFbeSettingsSeed -Isolation $iso -StartupScriptsDirectory $scripts
        $script = Join-Path $scripts 'installed.batch.js'
        $failure = Join-Path $iso.Root 'installed-failure.txt'
        $test = @'
function Run() {
    var api = window.external;
    function check(ok, label) {
        if (ok) return;
        api.WriteTextFileEx(@@FAILURE@@, label + ": " + api.GetLastScriptingError(), true, "utf-8");
        throw new Error(label);
    }
    function isNew() {
        return !api.GetDocumentFilePath() && !api.IsDocumentModified() &&
            api.GetXML().indexOf("LEGACY_UPGRADE_BOOK") < 0 && api.GetXML().indexOf("<empty-line") >= 0;
    }
    check(isNew() && api.NewDocument() && isNew(), "embedded startup and New");
    if (@@CHECK@@) {
        check(api.OpenDocument(@@LEGACY@@, "abort", "normal") && api.GetXML().indexOf("LEGACY_UPGRADE_BOOK") >= 0, "explicit legacy book");
        check(api.CloseCurrentDocument() && api.NewDocument(), "return to empty book");
    }
    check(api.ExitApplication(), "exit installed FBE");
}
'@
        $test = $test.Replace('@@CHECK@@', $CheckLegacyBook.ToString().ToLowerInvariant())
        $test = $test.Replace('@@LEGACY@@', (ConvertTo-Json -InputObject $oldTemplate -Compress))
        $test = $test.Replace('@@FAILURE@@', (ConvertTo-Json -InputObject $failure -Compress))
        [IO.File]::WriteAllText($script, $test, [Text.UTF8Encoding]::new($true))
        $report = Join-Path $root "$Phase.txt"
        $options = @{
            FBE_NEXT_TEST_MODE = '1'
            FBE_NEXT_TEST_SETTINGS_DIRECTORY = Join-Path $iso.DataPath 'Settings'
            FBE_NEXT_TEST_SCENARIO = 'document-automation-runtime'
            FBE_NEXT_TEST_AUTOMATION_SCRIPT = $script
        }
        $desktop = [FbeHiddenWindowsDesktop]::new()
        $process = $desktop.Start($editor, $directory, @('--installed', '-b', $report), $options)
        $exitCode = Wait-IsolatedFbeProcess -Process $process -Isolation $iso -Scenario $Phase -Report $report -TimeoutSeconds 90
        $result = if (Test-Path -LiteralPath $report) { Get-Content -LiteralPath $report -Raw } else { 'No runtime report.' }
        if ($exitCode -ne 0 -or $result -notmatch '(?m)^result=PASS\r?$') {
            if (Test-Path -LiteralPath $failure) { $result = Get-Content -LiteralPath $failure -Raw }
            throw "Installed editor failed $Phase (exit $exitCode). $result"
        }
        $passed = $true
    } finally {
        if ($desktop) { $desktop.Dispose() }
        Complete-IsolatedFbeRuntime -Isolation $iso -Passed $passed
    }
}

function Assert-LegacyHash {
    if (!(Test-Path -LiteralPath $oldTemplate -PathType Leaf) -or (Get-FileHash -LiteralPath $oldTemplate).Hash -cne $oldTemplateHash) {
        throw 'The old user template was removed or modified.'
    }
}

try {
    if ($directory -match '\s') { throw 'NSIS /D requires a space-free test destination for this runner.' }
    $installArguments = @('/S', '/CURRENTUSER', "/D=$directory")
    Invoke-Nsis $installer $installArguments
    foreach ($name in 'blank.fb2', 'new-document.fb2') {
        if (Test-Path -LiteralPath (Join-Path $directory $name)) { throw "Fresh setup installed loose template $name." }
    }
    $catalog = Get-Content -Raw -LiteralPath (Join-Path $directory 'Lang/en-US/fbe.json') | ConvertFrom-Json
    $historyCatalog = Get-Content -Raw -Encoding UTF8 -LiteralPath (Join-Path $PSScriptRoot '../../localization/app-ui/fbe-small-dialogs.json') | ConvertFrom-Json
    if ($catalog.strings.'fbe.document.new_history' -cne $historyCatalog.strings.'fbe.document.new_history'.translations.'en-US') { throw 'Installed English catalog lacks the localized key.' }
    Test-InstalledEditor 'fresh-install' $false
    Invoke-Nsis $uninstaller @('/S')
    if (Test-Path -LiteralPath $editor) { throw 'Fresh uninstall left FBE.exe.' }
    Write-Host 'Fresh install, installed startup/New and uninstall PASS.'

    Invoke-Nsis $previous $installArguments
    $legacy = [Xml.XmlDocument]::new()
    $legacy.Load($oldTemplate)
    $paragraph = $legacy.SelectSingleNode('/*[local-name()="FictionBook"]/*[local-name()="body"]//*[local-name()="p"]')
    if (!$paragraph) { throw 'The previous official template lacks a body paragraph.' }
    $null = $paragraph.AppendChild($legacy.CreateTextNode(' LEGACY_UPGRADE_BOOK'))
    $legacy.Save($oldTemplate)
    $oldTemplateHash = (Get-FileHash -LiteralPath $oldTemplate).Hash
    $profile = (New-Item -ItemType Directory -Path (Join-Path $env:LOCALAPPDATA 'FBE Next') -Force).FullName
    $settings = Join-Path $profile 'Settings.xml'
    [IO.File]::WriteAllText($settings, '<FBE><Settings ID="0"><DescriptionLayout>classic</DescriptionLayout></Settings></FBE>')
    $settingsHash = (Get-FileHash -LiteralPath $settings).Hash
    Invoke-Nsis $installer $installArguments
    Assert-LegacyHash
    if ((Get-FileHash -LiteralPath $settings).Hash -cne $settingsHash) { throw 'Upgrade changed existing Settings.xml.' }
    Test-InstalledEditor 'official-upgrade' $true
    Assert-LegacyHash
    Invoke-Nsis $uninstaller @('/S')
    Assert-LegacyHash
    if (Test-Path -LiteralPath $editor) { throw 'Upgrade uninstall left FBE.exe.' }
    Write-Host "Official upgrade, installed startup/New, explicit opening and uninstall PASS. Legacy SHA-256 $oldTemplateHash."
    Write-Host "Candidate setup SHA-256 $((Get-FileHash -LiteralPath $installer).Hash)"
    Write-Host "Previous official setup SHA-256 $((Get-FileHash -LiteralPath $previous).Hash)"
    $installedChecksPassed = $true
} finally {
    try { if (Test-Path -LiteralPath $uninstaller -PathType Leaf) { Invoke-Nsis $uninstaller @('/S') } }
    finally { Complete-IsolatedFbeRuntime -Isolation $installation -Passed $installedChecksPassed }
}
