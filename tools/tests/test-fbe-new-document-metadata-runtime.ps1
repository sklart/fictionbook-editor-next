[CmdletBinding()]
param([Parameter(Mandatory)][string]$FbeExe, [ValidateSet('portable', 'installed')][string]$Mode = 'portable',
    [ValidateRange(1,600)][int]$LiveLanguageSwitchTimeoutSeconds = 120)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
if (-not ('FbeHiddenWindowsDesktop' -as [type])) {
    Add-Type -Path (Join-Path $PSScriptRoot 'HiddenWindowsDesktop.cs')
}
$iso = New-IsolatedFbeRuntime -FbeExe $FbeExe -Name "new-document-metadata-$Mode"
$desktop = $null
$passed = $false
try {
    $desktop = [FbeHiddenWindowsDesktop]::new()
    $scripts = Join-Path $iso.Root 'suite'
    $null = New-IsolatedFbeSettingsSeed -Isolation $iso -StartupScriptsDirectory $scripts
    $options = @{
        FBE_NEXT_TEST_MODE = '1'
        FBE_NEXT_TEST_SETTINGS_DIRECTORY = Join-Path $iso.DataPath 'Settings'
        FBE_NEXT_TEST_SCENARIO = 'document-automation-runtime'
        FBE_NEXT_TEST_AUTOMATION_SCRIPT = Join-Path $scripts 'metadata.batch.js'
    }
    $obsoleteTemplate = Join-Path $iso.Root 'blank.fb2'
    if (Test-Path -LiteralPath $obsoleteTemplate) { throw 'The input runtime contains a loose blank.fb2.' }
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'fixtures/existing-book.fb2') -Destination $obsoleteTemplate
    $templateHash = (Get-FileHash -LiteralPath $obsoleteTemplate).Hash
    function Assert-OldTemplateHash([string]$Expected, [string]$Scenario) {
        if (!(Test-Path -LiteralPath $obsoleteTemplate -PathType Leaf) -or
            (Get-FileHash -LiteralPath $obsoleteTemplate).Hash -cne $Expected) {
            throw "Old user template was removed or modified during $Scenario."
        }
    }
    $version = [regex]::Match((Get-Content -Raw (Join-Path $PSScriptRoot '../../src/version.h')), 'FBE_VERSION_STRING "([^"]+)"').Groups[1].Value
    $data = @{ existing = $obsoleteTemplate; output = $scripts; program = "FictionBook Editor Next $version"; corrupt = $false }
    $script = @'
function Run() {
    var api = window.external, data = @@CASE@@;
    var seen = {};
    function check(ok, label) {
        if (ok) return;
        var details = label + ": " + api.GetLastScriptingError();
        api.WriteTextFileEx(api.CombinePath(data.output, "failure.txt"), details, true, "utf-8");
        throw new Error(details);
    }
    function metadata() {
        var dom = api.GetXMLDocument();
        dom.setProperty("SelectionNamespaces", "xmlns:f='http://www.gribuser.ru/xml/fictionbook/2.0'");
        var info = dom.selectSingleNode("/f:FictionBook/f:description/f:document-info");
        var title = dom.selectSingleNode("/f:FictionBook/f:description/f:title-info");
        var history = info.selectSingleNode("f:history/f:p");
        return {id: info.selectSingleNode("f:id").text, program: info.selectSingleNode("f:program-used").text,
                version: info.selectSingleNode("f:version").text, date: info.selectSingleNode("f:date").getAttribute("value"),
                history: history ? history.text : "", body: dom.selectSingleNode("/f:FictionBook/f:body").text,
                author: info.selectSingleNode("f:author").text, title: title.selectSingleNode("f:book-title").text,
                annotation: title.selectSingleNode("f:annotation")};
    }
    function verifyNew(label) {
        var source = api.GetXML().replace(/^(<\?xml[^?]*\bencoding\s*=\s*["'])[^"']+(["'])/i, "$1utf-8$2");
        check(api.WriteTextFileEx(api.CombinePath(data.output, label + ".fb2"), source, true, "utf-8"), label + " XML report");
        check(!api.IsDocumentModified() && !api.GetDocumentFilePath(), label + " clean untitled");
        var info = metadata();
        check(/^[0-9a-f]{8}(-[0-9a-f]{4}){3}-[0-9a-f]{12}$/i.test(info.id) && !seen[info.id], label + " new UUID");
        seen[info.id] = true;
        check(info.version === "1.0" && info.program === data.program, label + " version and program");
        check(/^\d{4}-\d{2}-\d{2}$/.test(info.date) && info.history.indexOf("1.0") === 0, label + " date and history");
        check(/^\s*$/.test(info.body) && /^\s*$/.test(info.author) && /^\s*$/.test(info.title) && !info.annotation,
              label + " empty book");
        return info;
    }
    verifyNew("startup");
    check(api.NewDocument(), "first API NewDocument");
    verifyNew("first");
    if (data.corrupt) {
        check(api.CloseCurrentDocument() && api.NewDocument(), "close and create with corrupt legacy template");
        verifyNew("second");
        check(api.ExitApplication(), "exit with corrupt legacy template");
        return;
    }
    check(api.NewDocument(), "second API NewDocument");
    var beforeSave = verifyNew("second"), saved = api.CombinePath(data.output, "new-saved.fb2");
    check(api.SaveDocumentAs(saved) && api.NewDocument() && api.OpenDocument(saved), "save and reopen new document");
    var info = metadata();
    check(info.id === beforeSave.id && info.history === beforeSave.history && info.date === beforeSave.date, "new metadata after save");
    check(api.OpenDocument(data.existing), "open independent book named blank.fb2");
    info = metadata();
    check(info.id === "existing-book-id" && info.program === "Other application" && info.version === "2.0" &&
        info.date === "2025-01-02" && info.title === "Existing book" &&
        info.body.indexOf("This test book mentions blank.fb2.") >= 0 && !api.IsDocumentModified(), "existing metadata and text unchanged");
    var copy = api.CombinePath(data.output, "existing.fb2");
    check(api.SaveDocumentAs(copy) && api.OpenDocument(copy), "save and reopen existing document");
    info = metadata();
    check(info.id === "existing-book-id" && info.program === "Other application" && info.version === "2.0", "existing metadata after save");
    check(api.CloseCurrentDocument() && api.NewDocument() && api.ExitApplication(), "close and finish on a clean new document");
}
'@
    function Invoke-MetadataScenario([string]$Name, [string]$Hash) {
        [IO.File]::WriteAllText($options.FBE_NEXT_TEST_AUTOMATION_SCRIPT,
            $script.Replace('@@CASE@@', ($data | ConvertTo-Json -Compress)), [Text.UTF8Encoding]::new($true))
        $report = Join-Path $iso.Root "$Name.txt"
        $process = $desktop.Start($iso.Exe, $iso.Root, [string[]]@("--$Mode", '-b', $report), $options)
        $code = Wait-IsolatedFbeProcess -Process $process -Isolation $iso -Scenario $Name -Report $report -TimeoutSeconds 60
        if ($code -ne 0) {
            $failure = Join-Path $scripts 'failure.txt'
            $details = if (Test-Path -LiteralPath $failure) { Get-Content -Raw -LiteralPath $failure }
                       else { Get-Content -Raw -LiteralPath $report }
            throw "Metadata scenario $Name failed (exit $code): $details"
        }
        Assert-OldTemplateHash $Hash $Name
    }
    Invoke-MetadataScenario 'metadata-old-valid' $templateHash
    $readerSettings = [Xml.XmlReaderSettings]::new()
    $readerSettings.ValidationType = [Xml.ValidationType]::Schema
    $readerSettings.Schemas.XmlResolver = [Xml.XmlUrlResolver]::new()
    $schema = (Resolve-Path (Join-Path $PSScriptRoot '../../runtime/FictionBook.xsd')).Path
    $null = $readerSettings.Schemas.Add('http://www.gribuser.ru/xml/fictionbook/2.0', $schema)
    foreach ($path in @((Join-Path $PSScriptRoot '../../src/fbe/res/new-document.fb2')) + @('startup','first','second','new-saved','existing' | ForEach-Object {Join-Path $scripts "$_.fb2"})) {
        $reader = [Xml.XmlReader]::Create((Resolve-Path -LiteralPath $path).Path, $readerSettings)
        try { while ($reader.Read()) {} } finally { $reader.Dispose() }
    }
    $options.FBE_NEXT_TEST_SCENARIO = 'new-document-metadata-ui'
    foreach ($profile in 'default','legacy') {
        if ($profile -eq 'legacy') {
            $legacy = '<FBE><HkGroups><HkGroup><GroupName>Edit</GroupName><Hotkeys><Hotkey><Name>AddEpigraph</Name><Accel>9;78</Accel></Hotkey></Hotkeys></HkGroup></HkGroups></FBE>'
            [IO.File]::WriteAllText((Join-Path $iso.DataPath 'Settings/Hotkeys.xml'), $legacy, [Text.UTF8Encoding]::new($false))
        }
        $report = Join-Path $iso.Root "metadata-$profile.txt"
        $process = $desktop.Start($iso.Exe, $iso.Root, [string[]]@("--$Mode", '-b', $report), $options)
        $code = Wait-IsolatedFbeProcess -Process $process -Isolation $iso -Scenario $options.FBE_NEXT_TEST_SCENARIO -Report $report -TimeoutSeconds 45
        $result = Get-Content -Raw -LiteralPath $report
        if ($code -ne 0 -or $result -cne 'startup=1 menu=1 hotkey=1 description=1 source=1 clean=1') {
            throw "New metadata UI scenario ($profile) failed (exit $code): $result"
        }
        Assert-OldTemplateHash $templateHash "menu and Ctrl+N ($profile)"
    }
    if ($Mode -eq 'portable') {
        $options.FBE_NEXT_TEST_SCENARIO = 'new-document-localization-ui'
        function Assert-LocalizedNewDocument([string]$Name, [int]$Count) {
            $localeReport = Join-Path $iso.Root "$Name.txt"
            $process = $desktop.Start($iso.Exe, $iso.Root, [string[]]@("--$Mode", '-b', $localeReport), $options)
            $timeout = if ($Name -eq 'live-language-switch') { $LiveLanguageSwitchTimeoutSeconds } else { 120 }
            $code = Wait-IsolatedFbeProcess -Process $process -Isolation $iso -Scenario $Name -Report $localeReport -TimeoutSeconds $timeout
            $result = Get-Content -Raw -LiteralPath $localeReport
            if ($code -ne 0 -or $result -cne "locales=$Count") { throw "$Name failed (exit $code): $result" }
        }
        Assert-LocalizedNewDocument 'live-language-switch' 12
        $ru = Join-Path $iso.Root 'Lang/ru-RU/fbe.json'
        $en = Join-Path $iso.Root 'Lang/en-US/fbe.json'
        $ruCatalog = Get-Content -Raw -LiteralPath $ru | ConvertFrom-Json
        $text = 'Новая книга & <текст> "кавычки"'
        $ruCatalog.strings.'fbe.document.new_history' = $text
        $ruCatalog | ConvertTo-Json -Depth 20 | Set-Content -LiteralPath $ru -Encoding utf8NoBOM
        $options.FBE_NEXT_TEST_NEW_HISTORY = $text
        Assert-LocalizedNewDocument 'history-xml-escaping' 1
        $enCatalog = Get-Content -Raw -LiteralPath $en | ConvertFrom-Json
        $historyCatalog = Get-Content -Raw -Encoding UTF8 -LiteralPath (Join-Path $PSScriptRoot '../../localization/app-ui/fbe-small-dialogs.json') | ConvertFrom-Json
        if ($enCatalog.strings.'fbe.document.new_history' -cne $historyCatalog.strings.'fbe.document.new_history'.translations.'en-US') {
            throw 'The packaged English catalog lacks the expected history translation.'
        }
        $englishFallback = '1.0 — English JSON fallback probe'
        $enCatalog.strings.'fbe.document.new_history' = $englishFallback
        $enCatalog | ConvertTo-Json -Depth 20 | Set-Content -LiteralPath $en -Encoding utf8NoBOM
        $options.FBE_NEXT_TEST_NEW_HISTORY = $englishFallback
        Remove-Item -LiteralPath $ru
        Assert-LocalizedNewDocument 'history-missing-json' 1
        '{ broken' | Set-Content -LiteralPath $ru -Encoding utf8NoBOM
        Assert-LocalizedNewDocument 'history-invalid-json' 1
        Remove-Item -LiteralPath $en
        $options.FBE_NEXT_TEST_NEW_HISTORY = '1.0 — document created'
        Assert-LocalizedNewDocument 'history-built-in-fallback' 1
    }
    Assert-OldTemplateHash $templateHash 'runtime language changes and exit'
    [IO.File]::WriteAllText($obsoleteTemplate, '<?xml version="1.0"?><FictionBook><broken')
    $corruptHash = (Get-FileHash -LiteralPath $obsoleteTemplate).Hash
    $options.FBE_NEXT_TEST_SCENARIO = 'document-automation-runtime'
    $data.corrupt = $true
    Invoke-MetadataScenario 'metadata-old-corrupt' $corruptHash
    Write-Host "Legacy blank.fb2 preserved (valid SHA-256 $templateHash, corrupted SHA-256 $corruptHash)."
    $passed = $true
} finally {
    if ($desktop) { $desktop.Dispose() }
    Complete-IsolatedFbeRuntime -Isolation $iso -Passed $passed
}
Write-Host "New FB2 metadata and independent XSD validation passed ($Mode)."
