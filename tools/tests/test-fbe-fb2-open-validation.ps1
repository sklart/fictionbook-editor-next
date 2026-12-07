[CmdletBinding()]
param(
    [string]$FbeExe = (Join-Path $PSScriptRoot '../../out/Release/FBE.exe'),
    [string]$CalibreBook
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
$iso = New-IsolatedFbeRuntime -FbeExe $FbeExe -Name 'fb2-open-validation' -AbandonedRuntimeSweepDone
$passed = $false
$desktop = $null
$variables = @('FBE_NEXT_TEST_MODE', 'FBE_NEXT_TEST_SCENARIO', 'FBE_NEXT_TEST_AUTOMATION_SCRIPT')
$previous = @{}
foreach ($name in $variables) { $previous[$name] = [Environment]::GetEnvironmentVariable($name) }
try {
    if (-not ('FbeHiddenWindowsDesktop' -as [type])) {
        Add-Type -Path (Join-Path $PSScriptRoot 'HiddenWindowsDesktop.cs')
    }
    $desktop = [FbeHiddenWindowsDesktop]::new()
    $root = Join-Path $iso.Root 'batch'
    $null = New-IsolatedFbeSettingsSeed -Isolation $iso -StartupScriptsDirectory $root
    $valid = @"
<?xml version="1.0" encoding="utf-8"?>
<FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0" xmlns:l="http://www.w3.org/1999/xlink">
<description>
<title-info><genre>prose</genre><!-- metadata comment --><genre>sf</genre><author><nickname>Test</nickname></author>
<book-title>Название</book-title><lang>ru</lang></title-info>
<src-title-info><genre>prose</genre><author><nickname>Source</nickname></author><book-title>Source</book-title><lang>en</lang></src-title-info>
<document-info><author><nickname>Test</nickname></author><date>2026</date><id>order-test</id><version>1.0</version></document-info>
<publish-info><book-name>Original</book-name><publisher>Test press</publisher><city>Москва</city><year>2025</year></publish-info>
</description>
<body><section id="test"><p>Текст <emphasis>с выделением</emphasis>. <a l:href="#test">Ссылка</a><!-- body comment --></p></section></body>
<binary id="fixture.bin" content-type="application/octet-stream">AQIDBA==</binary>
</FictionBook>
"@
    $invalid = $valid.Replace('<book-title>Название</book-title><lang>ru</lang>', '<lang>ru</lang><book-title>Название</book-title>').
        Replace('<book-title>Source</book-title><lang>en</lang>', '<lang>en</lang><book-title>Source</book-title>').
        Replace('<id>order-test</id><version>1.0</version>', '<version>1.0</version><id>order-test</id>').
        Replace('<city>Москва</city><year>2025</year>', '<year>2025</year><city>Москва</city>')
    $valid | Set-Content -LiteralPath (Join-Path $root 'valid.fb2') -Encoding utf8
    $invalid | Set-Content -LiteralPath (Join-Path $root 'order.fb2') -Encoding utf8
    $invalid.Replace('<lang>ru</lang>', '<lang>ru</lang><unknown/>') |
        Set-Content -LiteralPath (Join-Path $root 'unsupported.fb2') -Encoding utf8
    $invalid.Replace('<p>Текст', '<p><xx>Текст').Replace('</p>', '</xx></p>') |
        Set-Content -LiteralPath (Join-Path $root 'also-bad.fb2') -Encoding utf8
    '<FictionBook><broken>' | Set-Content -LiteralPath (Join-Path $root 'malformed.fb2') -Encoding utf8
    if ($CalibreBook) { Copy-Item -LiteralPath $CalibreBook -Destination (Join-Path $root 'calibre.fb2') }
    $hashes = @(Get-ChildItem -LiteralPath $root -Filter '*.fb2' | Get-FileHash)
    $env:FBE_NEXT_TEST_MODE = '1'
    $env:FBE_NEXT_TEST_SCENARIO = 'document-automation-runtime'
    $env:FBE_NEXT_TEST_AUTOMATION_SCRIPT = Join-Path $root 'validation.batch.js'
    @'
function Run() {
    var api = window.external;
    var root = api.GetCurrentScriptDirectory();
    function local(name) { return api.CombinePath(root, name); }
    function check(ok, phase) { if (!ok) throw new Error(phase + " | " + api.GetLastScriptingError() + " | " + api.GetLastSourceDiagnostic()); }
    function diagnostic() { return JSON.parse(api.GetLastSourceDiagnostic()); }
    function readBook(path) {
        var book = new ActiveXObject("Msxml2.DOMDocument.6.0");
        book.async = false;
        check(book.load(local(path)), "read " + path);
        return book;
    }
    function verify(title, path) {
        check(api.OpenDocument(local(path), "abort", "normal"), title + ": normal opening");
        check(!api.OpenDocument(local(path), "abort", "strict") && !diagnostic().valid && diagnostic().message,
              title + ": strict refusal");
        check(api.GetDocumentFilePath() === local(path), title + ": strict refusal preserved the book");
        var book = readBook(path);
        check(!api.ValidateXML(book.xml), title + ": ValidateXML is strict");
        check(!api.ValidateXMLDocument(book), title + ": ValidateXMLDocument is strict");
        check(api.OpenDocument(local(path), undefined, "repair"), title + ": repair");
        var report = diagnostic();
        check(report.valid && report.line > 0 && report.message.indexOf("XSD revalidation passed") >= 0,
              title + ": repair diagnostics");
        if (path === "order.fb2")
            check(report.message.indexOf("title-info, src-title-info, document-info, publish-info") >= 0,
                  "all four metadata sections reported");
        check(api.IsDocumentModified(), title + ": repaired document is modified in memory");
        check(api.ValidateXML(api.GetXML()), title + ": repaired document validates");
        var copy = "repaired-" + path;
        check(api.SaveDocumentCopy(local(copy)), title + ": save repaired copy");
        check(api.ValidateXML(readBook(copy).xml), title + ": saved copy validates");
    }
    try {
        check(api.OpenDocument(local("valid.fb2"), "abort", "repair") && diagnostic().valid && !diagnostic().message &&
              !api.IsDocumentModified(), "valid document remains clean");
        var clean = api.GetXML();
        verify("synthetic", "order.fb2");
        var before = api.GetXML();
        check(!api.OpenDocument(local("unsupported.fb2"), "discard", "repair") && !diagnostic().valid,
              "unknown metadata refused before discard");
        check(!api.OpenDocument(local("also-bad.fb2"), "discard", "repair") &&
              diagnostic().message.indexOf("Revalidation failed") >= 0, "residual violations refused");
        check(!api.OpenDocument(local("malformed.fb2"), "discard", "repair") && diagnostic().message,
              "malformed XML refused");
        check(api.GetDocumentFilePath() === local("order.fb2") && api.IsDocumentModified() && api.GetXML() === before,
              "refusals preserved the modified book");
        check(!api.OpenDocument(local("valid.fb2"), "abort", "strict"), "abort still preserves unsaved repair");
        check(api.OpenDocument(local("valid.fb2"), "discard", "strict") && api.GetXML() === clean,
              "strict opening after discard");
        if (@@CALIBRE@@) verify("Calibre", "calibre.fb2");
        check(api.NewDocument("discard") && api.ExitApplication(), "deferred exit");
        api.WriteTextFile(local("result.txt"), "PASS");
    } catch (error) {
        api.WriteTextFile(local("result.txt"), String(error.description || error.message || error));
    }
}
'@.Replace('@@CALIBRE@@', ([bool]$CalibreBook).ToString().ToLowerInvariant()) |
        Set-Content -LiteralPath $env:FBE_NEXT_TEST_AUTOMATION_SCRIPT -Encoding utf8
    $report = Join-Path $iso.Root 'native-result.txt'
    $process = $desktop.Start($iso.Exe, $iso.Root, @('--portable', '-b', $report), $null)
    $code = Wait-IsolatedFbeProcess -Process $process -Isolation $iso -Scenario 'fb2-open-validation' -Report $report -TimeoutSeconds 75
    $result = Get-Content -Raw -LiteralPath (Join-Path $root 'result.txt')
    if ($code -ne 0 -or $result -cne 'PASS') { throw "FB2 opening modes: $result" }
    foreach ($hash in $hashes) {
        if ((Get-FileHash -LiteralPath $hash.Path).Hash -cne $hash.Hash) { throw "Source changed: $($hash.Path)" }
    }
    $saved = [xml](Get-Content -Raw -LiteralPath (Join-Path $root 'repaired-order.fb2'))
    $ns = [Xml.XmlNamespaceManager]::new($saved.NameTable)
    $ns.AddNamespace('fb', 'http://www.gribuser.ru/xml/fictionbook/2.0')
    $ns.AddNamespace('l', 'http://www.w3.org/1999/xlink')
    if (($saved.SelectNodes('//fb:title-info/fb:genre', $ns).InnerText -join ',') -cne 'prose,sf' -or
        $saved.SelectSingleNode('//fb:section[@id="test"]/fb:p/fb:emphasis', $ns).InnerText -cne 'с выделением' -or
        !$saved.SelectSingleNode('//fb:a[@l:href="#test"]', $ns) -or
        !$saved.SelectSingleNode('//comment()[contains(., "metadata comment")]') -or
        !$saved.SelectSingleNode('//comment()[contains(., "body comment")]') -or
        $saved.SelectSingleNode('//fb:binary[@id="fixture.bin"]', $ns).InnerText.Trim() -cne 'AQIDBA==') {
        throw 'Repaired copy lost XML content.'
    }
    if ($CalibreBook) {
        function Get-BookContent([string]$path) {
            $document = [Xml.XmlDocument]::new()
            $document.Load($path)
            $namespaces = [Xml.XmlNamespaceManager]::new($document.NameTable)
            $namespaces.AddNamespace('fb', 'http://www.gribuser.ru/xml/fictionbook/2.0')
            $namespaces.AddNamespace('l', 'http://www.w3.org/1999/xlink')
            $text = ($document.SelectNodes('/fb:FictionBook/fb:body', $namespaces).InnerText -join ' ') -replace '\s+', ' '
            $ids = @($document.SelectNodes('//@id').Value | Sort-Object)
            $links = @($document.SelectNodes('//@l:href', $namespaces).Value | Sort-Object)
            $binary = @($document.SelectNodes('/fb:FictionBook/fb:binary', $namespaces) | ForEach-Object {
                $_.GetAttribute('id') + ':' + ($_.InnerText -replace '\s+', '')
            } | Sort-Object)
            @{ Text = $text.Trim(); Ids = ($ids -join '|'); Links = ($links -join '|'); Binary = ($binary -join '|') }
        }
        $original = Get-BookContent (Join-Path $root 'calibre.fb2')
        $repaired = Get-BookContent (Join-Path $root 'repaired-calibre.fb2')
        foreach ($part in $original.Keys) {
            if ($original[$part] -cne $repaired[$part]) { throw "Calibre output changed $part." }
        }
    }
    $passed = $true
    Write-Host "PASS: ordinary, strict and repair opening, four metadata sections, diagnostics, XML preservation and source hashes. Calibre fixture: $([bool]$CalibreBook)."
} finally {
    if ($desktop) { $desktop.Dispose() }
    foreach ($name in $variables) { [Environment]::SetEnvironmentVariable($name, $previous[$name]) }
    Complete-IsolatedFbeRuntime -Isolation $iso -Passed $passed
}
