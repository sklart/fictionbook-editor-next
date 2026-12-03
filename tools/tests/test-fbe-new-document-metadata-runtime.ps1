[CmdletBinding()]
param([Parameter(Mandatory)][string]$FbeExe)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
$iso = New-IsolatedFbeRuntime -FbeExe $FbeExe -Name 'new-document-metadata'
$old = @{}
foreach ($key in 'FBE_NEXT_TEST_MODE', 'FBE_NEXT_TEST_SCENARIO', 'FBE_NEXT_TEST_AUTOMATION_SCRIPT') {
    $old[$key] = [Environment]::GetEnvironmentVariable($key)
}
$passed = $false
try {
    $scripts = Join-Path $iso.Root 'suite'
    $null = New-IsolatedFbeSettingsSeed -Isolation $iso -StartupScriptsDirectory $scripts
    $env:FBE_NEXT_TEST_MODE = '1'
    $env:FBE_NEXT_TEST_SCENARIO = 'document-automation-runtime'
    $env:FBE_NEXT_TEST_AUTOMATION_SCRIPT = Join-Path $scripts 'metadata.batch.js'
    $template = Join-Path $iso.Root 'blank.fb2'
    # Use the actual template path to cover ordinary opens that previously initialized metadata.
    $encoding = [Text.Encoding]::GetEncoding(1251)
    $text = [IO.File]::ReadAllText($template, $encoding).Replace('<id/>', '<id>template-id</id>').Replace('<program-used/>', '<program-used>Other application</program-used>')
    [IO.File]::WriteAllText($template, $text, $encoding)
    $version = [regex]::Match((Get-Content -Raw (Join-Path $PSScriptRoot '../../src/version.h')), 'FBE_VERSION_STRING "([^"]+)"').Groups[1].Value
    $data = @{ template = $template; output = $scripts; program = "FictionBook Editor Next $version" } | ConvertTo-Json -Compress
    $script = @'
function Run() {
    var api = window.external, data = @@CASE@@;
    var seen = {};
    function check(ok, label) { if (!ok) throw new Error(label + ": " + api.GetLastScriptingError()); }
    function metadata() {
        var dom = api.GetXMLDocument();
        dom.setProperty("SelectionNamespaces", "xmlns:f='http://www.gribuser.ru/xml/fictionbook/2.0'");
        var info = dom.selectSingleNode("/f:FictionBook/f:description/f:document-info");
        return {id: info.selectSingleNode("f:id").text, program: info.selectSingleNode("f:program-used").text,
                version: info.selectSingleNode("f:version").text};
    }
    function verifyNew(label) {
        check(!api.IsDocumentModified() && !api.GetDocumentFilePath(), label + " clean untitled");
        var info = metadata();
        check(/^[0-9a-f]{8}(-[0-9a-f]{4}){3}-[0-9a-f]{12}$/i.test(info.id) && !seen[info.id], label + " new UUID");
        seen[info.id] = true;
        check(info.version === "1.0" && info.program === data.program, label + " version and program");
        var source = api.GetXML().replace(/^(<\?xml[^?]*\bencoding\s*=\s*["'])[^"']+(["'])/i, "$1utf-8$2");
        check(api.WriteTextFileEx(api.CombinePath(data.output, label + ".fb2"), source, true, "utf-8"), label + " XML report");
    }
    verifyNew("startup");
    check(api.NewDocument(), "first API NewDocument");
    verifyNew("first");
    check(api.NewDocument(), "second API NewDocument");
    verifyNew("second");
    check(api.OpenDocument(data.template), "open template path as existing document");
    var info = metadata();
    check(info.id === "template-id" && info.program === "Other application" && !api.IsDocumentModified(), "existing metadata unchanged");
    var copy = api.CombinePath(data.output, "existing.fb2");
    check(api.SaveDocumentAs(copy) && api.OpenDocument(copy), "save and reopen existing document");
    info = metadata();
    check(info.id === "template-id" && info.program === "Other application", "existing metadata after save");
    check(api.NewDocument() && api.ExitApplication(), "finish on a clean new document");
}
'@
    [IO.File]::WriteAllText($env:FBE_NEXT_TEST_AUTOMATION_SCRIPT, $script.Replace('@@CASE@@', $data), [Text.UTF8Encoding]::new($true))
    $report = Join-Path $iso.Root 'metadata.txt'
    $process = Start-Process $iso.Exe -WorkingDirectory $iso.Root -WindowStyle Hidden -PassThru `
        -ArgumentList ('--portable -b "{0}"' -f $report)
    $code = Wait-IsolatedFbeProcess -Process $process -Isolation $iso -Scenario $env:FBE_NEXT_TEST_SCENARIO -Report $report -TimeoutSeconds 30
    if ($code -ne 0) { throw "Metadata scenario failed (exit $code): $(Get-Content -Raw -LiteralPath $report)" }
    $readerSettings = [Xml.XmlReaderSettings]::new()
    $readerSettings.ValidationType = [Xml.ValidationType]::Schema
    $readerSettings.Schemas.XmlResolver = [Xml.XmlUrlResolver]::new()
    $schema = (Resolve-Path (Join-Path $PSScriptRoot '../../runtime/FictionBook.xsd')).Path
    $null = $readerSettings.Schemas.Add('http://www.gribuser.ru/xml/fictionbook/2.0', $schema)
    foreach ($path in @((Join-Path $PSScriptRoot '../../runtime/blank.fb2')) + @('startup','first','second','existing' | ForEach-Object {Join-Path $scripts "$_.fb2"})) {
        $reader = [Xml.XmlReader]::Create((Resolve-Path -LiteralPath $path).Path, $readerSettings)
        try { while ($reader.Read()) {} } finally { $reader.Dispose() }
    }
    $env:FBE_NEXT_TEST_SCENARIO = 'new-document-metadata-ui'
    foreach ($profile in 'default','legacy') {
        if ($profile -eq 'legacy') {
            $legacy = '<FBE><HkGroups><HkGroup><GroupName>Edit</GroupName><Hotkeys><Hotkey><Name>AddEpigraph</Name><Accel>9;78</Accel></Hotkey></Hotkeys></HkGroup></HkGroups></FBE>'
            [IO.File]::WriteAllText((Join-Path $iso.DataPath 'Settings/Hotkeys.xml'), $legacy, [Text.UTF8Encoding]::new($false))
        }
        $report = Join-Path $iso.Root "metadata-$profile.txt"
        $process = Start-Process $iso.Exe -WorkingDirectory $iso.Root -WindowStyle Hidden -PassThru `
            -ArgumentList ('--portable -b "{0}"' -f $report)
        $code = Wait-IsolatedFbeProcess -Process $process -Isolation $iso -Scenario $env:FBE_NEXT_TEST_SCENARIO -Report $report -TimeoutSeconds 30
        $result = Get-Content -Raw -LiteralPath $report
        if ($code -ne 0 -or $result -cne 'startup=1 menu=1 hotkey=1 description=1 source=1 clean=1') {
            throw "New metadata UI scenario ($profile) failed (exit $code): $result"
        }
    }
    $passed = $true
} finally {
    foreach ($key in $old.Keys) { [Environment]::SetEnvironmentVariable($key, $old[$key]) }
    Complete-IsolatedFbeRuntime -Isolation $iso -Passed $passed
}
Write-Host 'New FB2 metadata and independent XSD validation passed.'
