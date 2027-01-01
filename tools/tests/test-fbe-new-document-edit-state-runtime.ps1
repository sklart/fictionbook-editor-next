[CmdletBinding()]
param([string]$FbeExe = (Join-Path $PSScriptRoot '../../out/Release/FBE.exe'), [switch]$BaselineDisabledForDiagnostic,
    [ValidateSet('modern','classic')][string]$DescriptionLayout = 'modern', [switch]$FirstInput,
    [string]$MetadataSnapshotXml)
$ErrorActionPreference = 'Stop'
if ($MetadataSnapshotXml -and -not $FirstInput) { throw 'MetadataSnapshotXml requires FirstInput.' }
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
if (-not ('FbeHiddenWindowsDesktop' -as [type])) {
    Add-Type -Path (Join-Path $PSScriptRoot 'HiddenWindowsDesktop.cs')
}
$isolation = New-IsolatedFbeRuntime -FbeExe $FbeExe -Name 'new-edit-state'
$desktop = $null
$passed = $false
$names = @('FBE_NEXT_TEST_MODE','FBE_NEXT_TEST_SCENARIO','FBE_NEXT_TEST_NEW_EDIT_OUTPUT','FBE_NEXT_TEST_NEW_EDIT_SCRIPT','FBE_NEXT_TEST_DISABLE_NEW_BASELINE','FBE_NEXT_TEST_DESCRIPTION_LAYOUT')
$saved = @{}; foreach ($name in $names) { $saved[$name] = [Environment]::GetEnvironmentVariable($name) }
try {
    $settings = New-IsolatedFbeSettingsSeed -Isolation $isolation -StartupScriptsDirectory (Join-Path $isolation.Root 'empty-scripts')
    $settingsXml = [IO.File]::ReadAllText($settings, [Text.Encoding]::UTF8).Replace('</Settings>', "<DescriptionLayout>$DescriptionLayout</DescriptionLayout></Settings>")
    if ($MetadataSnapshotXml) {
        $bytes = [IO.File]::ReadAllBytes((Resolve-Path -LiteralPath $MetadataSnapshotXml).Path)
        $encoded = [Convert]::ToBase64String($bytes)
        $settingsXml = $settingsXml.Replace('</Settings>', "<UseNewDocumentMetadata>true</UseNewDocumentMetadata><NewDocumentMetadata>$encoded</NewDocumentMetadata></Settings>")
        [xml]$snapshot = [Text.Encoding]::UTF8.GetString($bytes)
    }
    [IO.File]::WriteAllText($settings, $settingsXml, [Text.UTF8Encoding]::new($false))
    if ($FirstInput) {
        $directory = (New-Item -ItemType Directory -Path (Join-Path $isolation.Root 'first-input')).FullName
        [IO.File]::WriteAllText((Join-Path $directory 'first-input.batch.js'),
            'function Run() { if (!window.external.NewDocument()) throw new Error("NewDocument failed"); }')
        $environment = @{
            FBE_NEXT_TEST_MODE = '1'
            FBE_NEXT_TEST_SCENARIO = 'new-document-first-input-runtime'
            FBE_NEXT_TEST_FIRST_INPUT_DIR = $directory
            FBE_NEXT_TEST_DESCRIPTION_LAYOUT = $DescriptionLayout
        }
        $desktop = [FbeHiddenWindowsDesktop]::new()
        foreach ($startup in 'body', 'description') {
            $report = Join-Path $directory "$startup.txt"
            $arguments = @('--portable', '-b', $report)
            if ($startup -eq 'description') { $arguments += '-d' }
            $process = $desktop.Start($isolation.Exe, $isolation.Root, [string[]]$arguments, $environment)
            $code = Wait-IsolatedFbeProcess -Process $process -Isolation $isolation -Scenario "first-input/$startup" -Report $report -TimeoutSeconds 90
            $result = Get-Content -LiteralPath $report -Raw
            $expected = if ($startup -eq 'body') { 'startup', 'menu', 'Ctrl+N', 'after-close', 'script' } else { 'startup-description' }
            if ($code -ne 0 -or $result -notmatch '(?m)^result=PASS\r?$') { throw "First input failed ($code): $result" }
            if ($result -notmatch '(?m)^legacy-profile-metadata-reset=PASS\r?$') { throw 'Legacy profile reload did not reset the metadata setting.' }
            foreach ($entry in $expected) {
                if ($result -notmatch "(?m)^$([regex]::Escape($entry))=PASS\r?$") { throw "First input is missing evidence for $entry." }
            }
            Write-Host $result
        }
        $readerSettings = [Xml.XmlReaderSettings]::new()
        $readerSettings.ValidationType = [Xml.ValidationType]::Schema
        $readerSettings.Schemas.XmlResolver = [Xml.XmlUrlResolver]::new()
        $schema = (Resolve-Path (Join-Path $PSScriptRoot '../../runtime/FictionBook.xsd')).Path
        $null = $readerSettings.Schemas.Add('http://www.gribuser.ru/xml/fictionbook/2.0', $schema)
        foreach ($entry in 'startup', 'menu', 'ctrl-n', 'after-close', 'script') {
            $reader = [Xml.XmlReader]::Create((Join-Path $directory "$entry.fb2"), $readerSettings)
            try {
                if ($MetadataSnapshotXml) {
                    $created = [Xml.XmlDocument]::new()
                    $created.Load($reader)
                    $namespace = [Xml.XmlNamespaceManager]::new($created.NameTable)
                    $namespace.AddNamespace('fb', 'http://www.gribuser.ru/xml/fictionbook/2.0')
                    $info = $created.SelectSingleNode('/fb:FictionBook/fb:description/fb:document-info', $namespace)
                    $expected = @($snapshot.description.'document-info'.author | ForEach-Object InnerText)
                    $actual = @($info.SelectNodes('fb:author', $namespace) | ForEach-Object InnerText)
                    if ($expected.Count -ne $actual.Count -or ($expected -join "`n") -cne ($actual -join "`n")) {
                        throw "Custom author metadata differs for $entry."
                    }
                } else {
                    while ($reader.Read()) {}
                }
            } finally { $reader.Dispose() }
        }
        Write-Host "First input ($DescriptionLayout): synthetic WM_CHAR with natural editor focus, undo/redo, save/reopen and independent XSD PASS."
        $passed = $true
        return
    }
    $fixture = Join-Path $isolation.Root 'original.fb2'
    $report = Join-Path $isolation.Root 'edit-state.txt'
    $output = Join-Path $isolation.Root 'new-saved.fb2'
    $image = Join-Path $isolation.Root 'new-test.png'
    Add-Type -AssemblyName System.Drawing
    $bitmap = [Drawing.Bitmap]::new(3, 2)
    try { $bitmap.Save($image, [Drawing.Imaging.ImageFormat]::Png) } finally { $bitmap.Dispose() }
    $script = Join-Path $isolation.Root 'add-new-binary.js'
    $jsImage = ConvertTo-Json -InputObject $image -Compress
    [IO.File]::WriteAllText($script, "function Run(){} function addNewBinary(){try{return String(window.external.AddBinaryFromFile($jsImage,'new-test.png'));}catch(e){return 'ERROR: '+String(e.number)+' '+String(e.description||e.message||e)+' '+String(window.external.GetLastScriptingError());}}", [Text.UTF8Encoding]::new($false))
    $content = '<?xml version="1.0" encoding="utf-8"?><FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0"><description><title-info><genre>prose</genre><author><nickname>Test</nickname></author><book-title>Fixture</book-title><lang>en</lang></title-info><document-info><id>fixture</id><version>1.0</version></document-info></description><body><section><p>Original fixture</p></section></body></FictionBook>'
    [IO.File]::WriteAllText($fixture, $content, [Text.UTF8Encoding]::new($false))
    $hash = (Get-FileHash -LiteralPath $fixture -Algorithm SHA256).Hash
    $env:FBE_NEXT_TEST_MODE = '1'; $env:FBE_NEXT_TEST_SCENARIO = 'new-document-edit-state-runtime'; $env:FBE_NEXT_TEST_NEW_EDIT_OUTPUT = $output; $env:FBE_NEXT_TEST_NEW_EDIT_SCRIPT = $script
    $env:FBE_NEXT_TEST_DISABLE_NEW_BASELINE = if ($BaselineDisabledForDiagnostic) { '1' } else { $null }
    $env:FBE_NEXT_TEST_DESCRIPTION_LAYOUT = $DescriptionLayout
    $desktop = [FbeHiddenWindowsDesktop]::new()
    $process = $desktop.Start($isolation.Exe, $isolation.Root, [string[]]@('--portable','-b',$report,$fixture), @{})
    $code = Wait-IsolatedFbeProcess -Process $process -Isolation $isolation -Scenario $env:FBE_NEXT_TEST_SCENARIO -Report $report -TimeoutSeconds 90
    $result = if (Test-Path -LiteralPath $report) { Get-Content -LiteralPath $report -Raw } else { '<missing report>' }
    if ($code -ne 0 -or $result -notmatch 'result=PASS') { throw "New document edit-state test failed ($code): $result" }
    if ((Get-FileHash -LiteralPath $fixture -Algorithm SHA256).Hash -ne $hash) { throw 'Original fixture was modified.' }
    if (!(Test-Path -LiteralPath $output)) { throw 'Saved new document is missing.' }
    Write-Host $result
    $passed = $true
} finally {
    if ($desktop) { $desktop.Dispose() }
    foreach ($name in $names) { [Environment]::SetEnvironmentVariable($name, $saved[$name]) }
    Complete-IsolatedFbeRuntime -Isolation $isolation -Passed $passed
}
