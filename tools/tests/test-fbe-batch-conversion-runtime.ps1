[CmdletBinding()]
param(
    [string]$FbeExe = (Join-Path $PSScriptRoot '../../out/Release/FBE.exe'),
    [string]$FbeConvertExe = (Join-Path (Split-Path $FbeExe) 'FBEConvertCLI.exe'),
    [ValidateSet('portable', 'installed')][string]$Mode = 'portable',
    [string]$EvidenceDirectory
)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
$iso = New-IsolatedFbeRuntime -FbeExe $FbeExe -Name "batch-conversion-$Mode"
$passed = $false
$desktop = $null
try {
    $worker = Join-Path $iso.Runtime 'FBEConvertCLI.exe'
    if (!(Test-Path -LiteralPath $worker -PathType Leaf)) {
        Copy-Item -LiteralPath (Resolve-Path -LiteralPath $FbeConvertExe) -Destination $worker
    }
    $fixture = Join-Path $iso.Root 'fixture.fb2'
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'fb2-validate-valid-smoke.fb2') -Destination $fixture
    $hash = (Get-FileHash -LiteralPath $fixture).Hash
    $imports = Join-Path $iso.Root 'imports'
    & $worker export $fixture --format epub,fb3 --output $imports --no-report
    if ($LASTEXITCODE -notin 0,1) { throw 'Could not produce both input formats.' }
    $fb3 = Join-Path $imports 'вторая.fb3'
    $epub = Join-Path $imports 'fixture.epub'
    Move-Item -LiteralPath (Join-Path $imports 'fixture.fb3') -Destination $fb3
    Set-Content -LiteralPath (Join-Path $imports 'damaged.epub') -Value 'not an EPUB' -Encoding Ascii
    $sourceHashes = @(Get-FileHash -LiteralPath $epub,$fb3 | ForEach-Object Hash)
    $settingsFile = New-IsolatedFbeSettingsSeed $iso
    # FBE publishes the configured language on startup, overriding the inherited locale.
    # The persisted key is spelled IntefaceLangID, and 0xFBE002 is Russian.
    [xml]$settings = Get-Content -LiteralPath $settingsFile -Raw
    $language = $settings.CreateElement('IntefaceLangID')
    $language.InnerText = [string]0xFBE002
    [void]$settings.SelectSingleNode('/FBE/Settings[@ID="0"]').AppendChild($language)
    $settings.Save($settingsFile)
    if ($Mode -eq 'installed') {
        # The isolation helper seeds Portable for fixture generation. From
        # here on the editor and its child converter need the installed mode.
        Remove-Item -LiteralPath (Join-Path $iso.Runtime 'portable.ini')
    }
    $report = Join-Path $iso.Root 'result.txt'
    Set-IsolatedRuntimeStage $iso 'batch-conversion'
    $environment = @{
        FBE_NEXT_TEST_MODE = '1'
        FBE_NEXT_TEST_SCENARIO = 'batch-conversion-runtime'
        FBE_NEXT_TEST_SETTINGS_DIRECTORY = (Join-Path $iso.DataPath 'Settings')
        FBE_NEXT_TEST_CONVERSION_ROOT = $iso.Root
        FBE_NEXT_UI_LOCALE = 'ru-RU'
    }
    if (-not ('FbeHiddenWindowsDesktop' -as [type])) {
        Add-Type -Path (Join-Path $PSScriptRoot 'HiddenWindowsDesktop.cs')
    }
    $desktop = [FbeHiddenWindowsDesktop]::new()
    $inputBefore = [FbeHiddenWindowsDesktop]::InputDesktopName()
    $process = $desktop.Start($iso.Exe, $iso.Runtime, [string[]]@("--$Mode", '-b', $report, $fixture), $environment)
    $code = Wait-IsolatedFbeProcess -Process $process -Isolation $iso -Scenario 'batch-conversion' -Report $report -TimeoutSeconds 55
    if ($code -ne 0 -or (Get-Content -LiteralPath $report -Raw) -notmatch 'result=PASS') {
        throw "Batch conversion dialog test failed. Artifacts: $($iso.Root)"
    }
    $inputAfter = [FbeHiddenWindowsDesktop]::InputDesktopName()
    if ($desktop.Name -in $inputBefore,$inputAfter) { throw 'The test desktop became visible.' }
    Write-Host "GUI desktop: $($desktop.Name). Input desktop: $inputBefore / $inputAfter."
    foreach ($extension in 'epub', 'docx', 'html', 'fb3') {
        if (!(Test-Path -LiteralPath (Join-Path $iso.Root "exported/fixture.$extension") -PathType Leaf)) {
            throw "GUI did not create its $extension output."
        }
    }
    foreach ($relative in 'imported/fixture.fb2', 'imported/вторая.fb2',
        'export-light-batch-conversion.png', 'import-dark-batch-conversion.png') {
        if (!(Test-Path -LiteralPath (Join-Path $iso.Root $relative) -PathType Leaf)) { throw "Missing $relative." }
    }
    if (Test-Path -LiteralPath (Join-Path $iso.Root 'imported/damaged.fb2')) {
        throw 'The refused EPUB produced an FB2 file.'
    }
    $cliImport = Join-Path $iso.Root 'cli-imported'
    $settingNames = @('FBE_NEXT_TEST_MODE', 'FBE_NEXT_TEST_SETTINGS_DIRECTORY', 'FBE_NEXT_UI_LOCALE')
    $previousSettings = @{}
    try {
        foreach ($name in $settingNames) {
            $previousSettings[$name] = [Environment]::GetEnvironmentVariable($name)
            [Environment]::SetEnvironmentVariable($name, $environment[$name])
        }
        & $worker import $epub $fb3 --output $cliImport --no-report
        if ($LASTEXITCODE -notin 0,1) { throw 'CLI could not import the same books as the GUI.' }
    } finally {
        foreach ($name in $settingNames) {
            [Environment]::SetEnvironmentVariable($name, $previousSettings[$name])
        }
    }

    function Get-Fb2Content([string]$Path) {
        $document = [Xml.XmlDocument]::new()
        $document.Load($Path)
        $namespaces = [Xml.XmlNamespaceManager]::new($document.NameTable)
        $namespaces.AddNamespace('fb', 'http://www.gribuser.ru/xml/fictionbook/2.0')
        # A fresh import may assign a new document ID or conversion date.
        foreach ($node in $document.SelectNodes('/fb:FictionBook/fb:description/fb:document-info/fb:id | /fb:FictionBook/fb:description/fb:document-info/fb:date', $namespaces)) {
            $null = $node.ParentNode.RemoveChild($node)
        }
        $document.DocumentElement.OuterXml
    }
    foreach ($name in 'fixture.fb2', 'вторая.fb2') {
        $guiPath = Join-Path (Join-Path $iso.Root 'imported') $name
        if ((Get-Fb2Content $guiPath) -cne (Get-Fb2Content (Join-Path $cliImport $name))) {
            throw "GUI and CLI produced different FB2 content for $name."
        }
    }
    Write-Host 'GUI and CLI EPUB/FB3 import content matched.'
    if ((Get-FileHash -LiteralPath $fixture).Hash -cne $hash -or
        (Compare-Object $sourceHashes @(Get-FileHash -LiteralPath $epub,$fb3 | ForEach-Object Hash))) {
        throw 'GUI modified an input file.'
    }
    if ($EvidenceDirectory) {
        New-Item -ItemType Directory -Force -Path $EvidenceDirectory | Out-Null
        $evidence = @($report, (Join-Path $iso.Root 'export-light-batch-conversion.png'),
            (Join-Path $iso.Root 'import-dark-batch-conversion.png'))
        Copy-Item -LiteralPath $evidence -Destination $EvidenceDirectory
        Write-Host "GUI evidence: $EvidenceDirectory"
    }
    Write-Host "Batch conversion GUI passed."
    $passed = $true
} finally {
    try { Complete-IsolatedFbeRuntime -Isolation $iso -Passed $passed -PreserveContents }
    finally { if ($desktop) { $desktop.Dispose() } }
}
# The CLI round trip already checked the expected warning exit code.
$global:LASTEXITCODE = 0
