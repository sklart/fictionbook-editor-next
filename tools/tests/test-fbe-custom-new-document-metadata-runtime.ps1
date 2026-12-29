[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$FbeExe,
    [Parameter(Mandatory)][string]$EvidenceDirectory
)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
if (-not ('FbeHiddenWindowsDesktop' -as [type])) { Add-Type -Path (Join-Path $PSScriptRoot 'HiddenWindowsDesktop.cs') }
if (-not ('FbeSettingsTraceWindows' -as [type])) { Add-Type -Path (Join-Path $PSScriptRoot 'SettingsWindowProbe.cs') }
$evidence = (New-Item -ItemType Directory -Force $EvidenceDirectory).FullName
$ns = 'http://www.gribuser.ru/xml/fictionbook/2.0'
$iso = New-IsolatedFbeRuntime -FbeExe $FbeExe -Name 'custom-metadata' -AbandonedRuntimeSweepDone
$desktop = [FbeHiddenWindowsDesktop]::new()
$passed = $false
$process = $null
$options = @{ FBE_NEXT_TRACE = '1'; FBE_NEXT_TEST_MODE = '0' }

function Send-Command([IntPtr]$Window, [int]$Id) {
    if (-not [FbeSettingsTraceWindows]::PostMessage($Window, 0x111, [IntPtr]$Id, [IntPtr]::Zero)) { throw "Cannot post command $Id" }
}
function Click([IntPtr]$Button) {
    if ($Button -eq [IntPtr]::Zero -or
        -not [FbeSettingsTraceWindows]::PostMessage($Button, 0x00F5, [IntPtr]::Zero, [IntPtr]::Zero)) { throw 'Cannot click control' }
}
function Wait-Closed([IntPtr]$Window) {
    $timer = [Diagnostics.Stopwatch]::StartNew()
    while ([FbeSettingsTraceWindows]::IsWindow($Window) -and $timer.Elapsed.TotalSeconds -lt 15) { Start-Sleep -Milliseconds 40 }
    if ([FbeSettingsTraceWindows]::IsWindow($Window)) { throw 'Dialog did not close' }
}
function Show-Settings {
    Send-Command $main 32834
    [FbeSettingsTraceWindows]::WaitFor($desktop.Handle, $process, $true)
}
function Import-ThroughDialog([IntPtr]$Settings, [string]$Path) {
    Click ([FbeSettingsTraceWindows]::ChildWithId($Settings, 6628))
    $picker = [FbeSettingsTraceWindows]::WaitForDialog($desktop.Handle, $process, 1148, $Settings)
    $edit = [FbeSettingsTraceWindows]::Edit([FbeSettingsTraceWindows]::GetDlgItem($picker, 1148))
    if ($edit -eq [IntPtr]::Zero -or
        -not [FbeSettingsTraceWindows]::SendMessage($edit, 0x000C, [IntPtr]::Zero, $Path)) { throw 'Cannot fill the FB2 file name' }
    Click ([FbeSettingsTraceWindows]::GetDlgItem($picker, 1))
    Wait-Closed $picker
    Write-Host "Submitted synthetic template $([IO.Path]::GetFileName($Path))"
    $caption = [FbeSettingsTraceWindows]::ControlText([FbeSettingsTraceWindows]::ChildWithId($Settings, 6625))
    $message = [FbeSettingsTraceWindows]::WaitForMessage($desktop.Handle, $process, $Settings, $caption)
    $buttonId = 1
    $ok = [FbeSettingsTraceWindows]::GetDlgItem($message, $buttonId)
    if ($ok -eq [IntPtr]::Zero) {
        $buttonId = 2
        $ok = [FbeSettingsTraceWindows]::GetDlgItem($message, $buttonId)
    }
    if ($ok -eq [IntPtr]::Zero) { throw "Import result has no OK button: $([FbeSettingsTraceWindows]::Describe($message))" }
    if (-not [FbeSettingsTraceWindows]::PostMessage($message, 0x111, [IntPtr]$buttonId, $ok)) { throw 'Cannot acknowledge import result' }
    Wait-Closed $message
}
function Close-Editor {
    if (-not [FbeSettingsTraceWindows]::PostMessage($main, 0x10, [IntPtr]::Zero, [IntPtr]::Zero) -or
        -not $process.WaitForExit(15000) -or $process.ExitCode -ne 0) { throw 'Editor did not exit cleanly' }
}
function Read-MetadataSettings {
    if (-not (Test-Path -LiteralPath $settingsPath)) { return @{ enabled=$false; value='' } }
    [xml]$settingsXml = Get-Content -Raw -LiteralPath $settingsPath
    $enabled = $settingsXml.SelectSingleNode('//UseNewDocumentMetadata')
    $value = $settingsXml.SelectSingleNode('//NewDocumentMetadata')
    @{ enabled=($null -ne $enabled -and $enabled.InnerText -ieq 'true'); value=$(if ($value) { $value.InnerText } else { '' }) }
}
function Verify-SavedBook([string]$Path, [bool]$Custom) {
    $document = New-Object -ComObject 'Msxml2.DOMDocument.6.0'
    $document.async = $false
    $document.resolveExternals = $false
    $document.setProperty('ProhibitDTD', $true)
    if (-not $document.load($Path)) { throw $document.parseError.reason }
    $cache = New-Object -ComObject 'Msxml2.XMLSchemaCache.6.0'
    $cache.add($ns, (Join-Path $iso.Root 'FictionBook.xsd'))
    $document.schemas = $cache
    $validation = $document.validate()
    if ($validation.errorCode -ne 0) { throw $validation.reason }
    $document.setProperty('SelectionNamespaces', "xmlns:f='$ns'")
    $description = $document.selectSingleNode('/f:FictionBook/f:description')
    $info = $description.selectSingleNode('f:document-info')
    $title = $description.selectSingleNode('f:title-info')
    $paragraphs = $info.selectNodes('f:history/f:p')
    if ($Custom) {
        $authors = $info.selectNodes('f:author')
        $urls = $info.selectNodes('f:src-url')
        if ($authors.length -ne 2 -or $authors.item(0).selectSingleNode('f:first-name').text -cne 'Анна' -or
            $authors.item(0).selectSingleNode('f:email').text -cne 'example@example.invalid' -or
            $authors.item(1).selectSingleNode('f:nickname').text -cne 'Ёлка' -or $authors.item(0).selectSingleNode('f:id') -or
            $urls.length -ne 2 -or $urls.item(0).text -cne 'https://example.invalid/a?x=1&y=2' -or
            $urls.item(1).text -cne 'https://example.invalid/b' -or $info.selectSingleNode('f:src-ocr').text -cne 'Архив' -or
            $title.selectSingleNode('f:genre').text -cne 'sf' -or $title.selectSingleNode('f:lang').text -cne 'uk') {
            throw 'Imported fields, author IDs or ordering differ'
        }
        if ($paragraphs.length -ne 2 -or $paragraphs.item(0).text -cne 'Было & <раньше>' -or
            $paragraphs.item(0).selectSingleNode('f:emphasis').text -cne '<раньше>') { throw 'History text or markup changed' }
    } elseif ($paragraphs.length -ne 1 -or $info.selectSingleNode('f:src-url') -or
        $info.selectSingleNode('f:src-ocr') -or $title.selectSingleNode('f:genre').text -cne 'other') { throw 'Built-in fallback changed' }
    if ($paragraphs.item($paragraphs.length - 1).text -notmatch '^1\.0' -or
        $info.selectSingleNode('f:version').text -cne '1.0' -or
        $info.selectSingleNode('f:date').getAttribute('value') -ne (Get-Date -Format 'yyyy-MM-dd') -or
        $info.selectSingleNode('f:program-used').text -notmatch '^FictionBook Editor Next 3\.1\.0' -or
        $title.selectSingleNode('f:book-title').text.Trim() -or $title.selectSingleNode('f:coverpage') -or
        $document.selectSingleNode('/f:FictionBook/f:binary') -or
        $document.selectSingleNode('/f:FictionBook/f:body').text.Trim()) { throw 'Built-in fields or empty body changed' }
    $id = $info.selectSingleNode('f:id').text
    if ($id -notmatch '^[0-9a-f]{8}(-[0-9a-f]{4}){3}-[0-9a-f]{12}$') { throw 'New document ID is not a UUID' }
    $id
}

try {
    $scripts = Join-Path $iso.Root 'suite'
    $null = New-IsolatedFbeSettingsSeed -Isolation $iso -StartupScriptsDirectory $scripts
    $fixture = Join-Path $iso.Root 'blank.fb2'
    $xml = @'
<?xml version="1.0" encoding="UTF-8"?>
<FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0">
  <description><title-info><genre>sf</genre><author><nickname>Book author</nickname></author>
    <book-title>Source title</book-title><lang>uk</lang></title-info>
    <document-info><author><first-name>Анна</first-name><last-name>Тест</last-name><email>example@example.invalid</email><id>remove-author-id</id></author>
      <author><nickname>Ёлка</nickname></author><program-used>Other application</program-used><date>2025</date>
      <src-url>https://example.invalid/a?x=1&amp;y=2</src-url><src-url>https://example.invalid/b</src-url>
      <src-ocr>Архив</src-ocr><id>source-id</id><version/><history><p>Было &amp; <emphasis>&lt;раньше&gt;</emphasis></p></history>
    </document-info></description>
  <body><section><p>Source body</p></section></body><binary id="remove-binary" content-type="application/octet-stream">YQ==</binary>
</FictionBook>
'@
    [IO.File]::WriteAllText($fixture, $xml, [Text.UTF8Encoding]::new($false))
    $hash = (Get-FileHash -LiteralPath $fixture).Hash
    $settingsPath = Join-Path $iso.DataPath 'Settings/Settings.xml'
    $process = $desktop.Start($iso.Exe, $iso.Root, [string[]]@('--portable'), $options)
    $main = [FbeSettingsTraceWindows]::WaitFor($desktop.Handle, $process, $false)
    $settings = Show-Settings
    Import-ThroughDialog $settings $fixture
    Click ([FbeSettingsTraceWindows]::ChildWithId($settings, 6626))
    Send-Command $settings 2
    Wait-Closed $settings
    if ((Read-MetadataSettings).value -or (Read-MetadataSettings).enabled) { throw 'Cancel persisted the imported draft' }
    $settings = Show-Settings
    Import-ThroughDialog $settings $fixture
    Click ([FbeSettingsTraceWindows]::ChildWithId($settings, 6626))
    Send-Command $settings 1
    Wait-Closed $settings
    $stored = Read-MetadataSettings
    if (-not $stored.enabled -or -not $stored.value) { throw 'OK did not persist the enabled template' }
    $savedSnapshot = [Text.Encoding]::UTF8.GetString([Convert]::FromBase64String($stored.value))
    if ($savedSnapshot -match 'remove-author-id|Source title|Source body|remove-binary' -or
        $savedSnapshot -notmatch 'example@example\.invalid') { throw 'Snapshot contains disallowed fields or misses imported fields' }
    $savedSnapshot | Set-Content -LiteralPath (Join-Path $evidence 'snapshot.xml') -Encoding utf8
    $invalidCases = @{
        'foreign.fb2' = '<FictionBook xmlns="urn:other"><description/></FictionBook>'
        'malformed.fb2' = '<FictionBook>'
        'large.fb2' = 'x' * (2MB + 1)
        'history.fb2' = $xml.Replace('<emphasis>&lt;раньше&gt;</emphasis>',
            '<a xmlns:l="http://www.w3.org/1999/xlink" l:href="#old">старый текст</a>')
    }
    foreach ($case in $invalidCases.GetEnumerator()) {
        $invalid = Join-Path $iso.Root $case.Key
        [IO.File]::WriteAllText($invalid, $case.Value)
        $settings = Show-Settings
        Import-ThroughDialog $settings $invalid
        Send-Command $settings 1
        Wait-Closed $settings
        if ((Read-MetadataSettings).value -cne $stored.value) { throw 'Rejected import replaced the previous template' }
    }
    foreach ($format in @('windows-1251','utf-16')) {
        if ($format -eq 'windows-1251' -and 'System.Text.CodePagesEncodingProvider' -as [type]) {
            [Text.Encoding]::RegisterProvider([Text.CodePagesEncodingProvider]::Instance)
        }
        $encodedFixture = Join-Path $iso.Root "$format.fb2"
        $encodedXml = $xml.Replace('UTF-8',$format).Replace('Анна','Ольга').Replace('<genre>sf</genre>','<genre/>').Replace('<lang>uk</lang>','<lang>?</lang>')
        [IO.File]::WriteAllText($encodedFixture, $encodedXml, [Text.Encoding]::GetEncoding($format))
        $settings = Show-Settings
        Import-ThroughDialog $settings $encodedFixture
        Send-Command $settings 1
        Wait-Closed $settings
        $decoded = [Text.Encoding]::UTF8.GetString([Convert]::FromBase64String((Read-MetadataSettings).value))
        if ($decoded -notmatch 'Ольга' -or $decoded -match '<(?:genre|lang)[ >]') { throw "Normalization failed for $format" }
        $decoded | Set-Content -LiteralPath (Join-Path $evidence "$format-snapshot.xml") -Encoding utf8
    }
    $settings = Show-Settings
    Import-ThroughDialog $settings $fixture
    Click ([FbeSettingsTraceWindows]::ChildWithId($settings, 6626))
    Send-Command $settings 1
    Wait-Closed $settings
    $disabled = Read-MetadataSettings
    if ($disabled.enabled -or $disabled.value -cne $stored.value) { throw 'Disabling did not keep the saved snapshot' }
    $settings = Show-Settings
    Click ([FbeSettingsTraceWindows]::ChildWithId($settings, 6629))
    Send-Command $settings 2
    Wait-Closed $settings
    if ((Read-MetadataSettings).value -cne $stored.value) { throw 'Cancel persisted the reset' }
    $settings = Show-Settings
    Click ([FbeSettingsTraceWindows]::ChildWithId($settings, 6629))
    Send-Command $settings 1
    Wait-Closed $settings
    if ((Read-MetadataSettings).value -or (Read-MetadataSettings).enabled) { throw 'Reset did not clear the snapshot' }
    $settings = Show-Settings
    Import-ThroughDialog $settings $fixture
    Click ([FbeSettingsTraceWindows]::ChildWithId($settings, 6626))
    Send-Command $settings 1
    Wait-Closed $settings
    Close-Editor
    if ((Get-FileHash -LiteralPath $fixture).Hash -cne $hash) { throw 'Source file changed after import' }
    Copy-Item -LiteralPath $fixture -Destination (Join-Path $evidence 'blank.fb2')
    Move-Item -LiteralPath $fixture -Destination (Join-Path $iso.Root 'blank-moved.fb2')
    $automation = Join-Path $scripts 'check-metadata.batch.js'
    $script = @'
function Run() {
    var api = window.external;
    var files = @@FILES@@;
    function check(ok, label) {
        if (ok) return;
        var details = label + ": " + api.GetLastScriptingError();
        api.WriteTextFileEx(files[3], details, true, "utf-8");
        throw new Error(details);
    }
    function save(path) {
        check(!api.IsDocumentModified() && !api.GetDocumentFilePath(), "clean untitled");
        check(api.SaveDocumentAs(path), "save new document");
    }
    save(files[0]);
    check(api.NewDocument(), "NewDocument");
    save(files[1]);
    check(api.CloseCurrentDocument() && api.NewDocument(), "New after Close");
    save(files[2]);
    check(api.OpenDocument(files[1]), "reopen");
    check(api.ExitApplication(), "exit");
}
'@
    $files = @(0..2 | ForEach-Object { Join-Path $scripts "new-$_.fb2" })
    $failure = Join-Path $scripts 'failure.txt'
    [IO.File]::WriteAllText($automation, $script.Replace('@@FILES@@', (ConvertTo-Json -InputObject ($files + $failure) -Compress)), [Text.UTF8Encoding]::new($true))
    $options.FBE_NEXT_TEST_MODE = '1'
    $options.FBE_NEXT_TEST_SCENARIO = 'document-automation-runtime'
    $options.FBE_NEXT_TEST_AUTOMATION_SCRIPT = $automation
    $report = Join-Path $evidence 'new-document.txt'
    $process = $desktop.Start($iso.Exe, $iso.Root, [string[]]@('--portable', '-b', $report), $options)
    $code = Wait-IsolatedFbeProcess -Process $process -Isolation $iso -Scenario 'custom-metadata' -Report $report -TimeoutSeconds 60
    if ($code -ne 0) {
        if (Test-Path -LiteralPath $failure) { Get-Content -LiteralPath $failure }
        throw "New-document automation failed ($code)."
    }
    $ids = @($files | ForEach-Object { Verify-SavedBook $_ $true })
    if (@($ids | Select-Object -Unique).Count -ne 3) { throw 'New documents reused an ID' }
    Copy-Item -LiteralPath $files -Destination $evidence
    if ((Get-FileHash -LiteralPath (Join-Path $iso.Root 'blank-moved.fb2')).Hash -cne $hash) { throw 'Source changed after restart' }
    [xml]$profile = Get-Content -LiteralPath $settingsPath -Raw
    $profile.SelectSingleNode('//NewDocumentMetadata').InnerText = 'damaged'
    $profile.Save($settingsPath)
    $files = @(0..2 | ForEach-Object { Join-Path $scripts "fallback-$_.fb2" })
    [IO.File]::WriteAllText($automation, $script.Replace('@@FILES@@', (ConvertTo-Json -InputObject ($files + $failure) -Compress)), [Text.UTF8Encoding]::new($true))
    $report = Join-Path $evidence 'fallback.txt'
    $process = $desktop.Start($iso.Exe, $iso.Root, [string[]]@('--portable', '-b', $report), $options)
    $code = Wait-IsolatedFbeProcess -Process $process -Isolation $iso -Scenario 'custom-metadata-fallback' -Report $report -TimeoutSeconds 60
    if ($code -ne 0) { throw "Fallback automation failed ($code)." }
    $null = @($files | ForEach-Object { Verify-SavedBook $_ $false })
    Copy-Item -LiteralPath $files -Destination $evidence
    if ((Read-MetadataSettings).value -cne 'damaged') { throw 'Fallback silently discarded the damaged setting' }
    $passed = $true
} finally {
    if ($process -and !$process.HasExited) { $process.Kill(); $process.WaitForExit() }
    Complete-IsolatedFbeRuntime -Isolation $iso -Passed $passed
    $desktop.Dispose()
}
@{
    settingsImport = 'PASS'
    savedBooks = $ids.Count
    uniqueDocumentIds = @($ids | Select-Object -Unique).Count
    savedBookSchema = 'PASS'
    fallbackBookSchema = 'PASS'
} | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $evidence 'summary.json') -Encoding utf8
Write-Host 'Custom metadata Settings workflow and new FB2 XSD checks passed.'
