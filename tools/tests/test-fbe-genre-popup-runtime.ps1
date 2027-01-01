<# Exercises the real Description genre popup on a hidden Windows desktop. #>
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$FbeExe,
    [ValidateSet('en-US','ru-RU','uk-UA','de-DE','fr-FR','es-ES','it-IT','pl-PL','pt-PT','nl-NL','cs-CZ','bg-BG')][string[]]$Locales = @(),
    [string]$EvidenceDirectory
)

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
if (-not ('FbeHiddenWindowsDesktop' -as [type])) {
    Add-Type -Path (Join-Path $PSScriptRoot 'HiddenWindowsDesktop.cs')
}
$settingsByLocale = @{
    'en-US' = @{ Id = 0xFBE001; Group = 'SF, Fantasy'; Standard = 'Fantasy'; Librusec = 'Space Opera' }
    'ru-RU' = @{ Id = 0xFBE002; Group = 'Фантастика, фэнтези'; Standard = 'Фэнтези'; Librusec = 'Космоопера' }
    'uk-UA' = @{ Id = 0xFBE003; Group = 'Фантастика й фентезі'; Standard = 'Фентезі'; Librusec = 'Космічна опера' }
}
$fallbackLocales = @('de-DE','fr-FR','es-ES','it-IT','pl-PL','pt-PT','nl-NL','cs-CZ','bg-BG')
for ($index = 0; $index -lt $fallbackLocales.Count; $index++) {
    $settingsByLocale[$fallbackLocales[$index]] = $settingsByLocale['en-US'].Clone()
    $settingsByLocale[$fallbackLocales[$index]].Id = 0xFBE004 + $index
}
if (-not $Locales) { $Locales = @('en-US','ru-RU','uk-UA') + $fallbackLocales }
$ns = 'http://www.gribuser.ru/xml/fictionbook/2.0'
$readerSettings = [Xml.XmlReaderSettings]::new()
$readerSettings.ValidationType = [Xml.ValidationType]::Schema
$readerSettings.Schemas.XmlResolver = [Xml.XmlUrlResolver]::new()
$null = $readerSettings.Schemas.Add($ns, (Join-Path $root 'runtime/FictionBook.xsd'))
$readerSettings.Schemas.Compile()
$iso = New-IsolatedFbeRuntime -FbeExe $FbeExe -Name 'genre-popup'
$passed = $false
$desktop = $null
try {
    $settingsPath = New-IsolatedFbeSettingsSeed $iso
    $settingsTemplate = [IO.File]::ReadAllText($settingsPath)
    if (-not (Test-Path -LiteralPath (Join-Path $iso.Runtime 'Lang/uk-UA/genres.librusec.txt'))) {
        & (Join-Path $root 'tools/localization/export-runtime-lang.ps1') -OutputDirectory (Join-Path $iso.Runtime 'Lang')
    }
    $source = Join-Path $iso.Root 'genre-source.fb2'
    $fixture = [IO.File]::ReadAllText((Join-Path $PSScriptRoot 'fb2-validate-valid-smoke.fb2')).Replace('match="100"', 'match="75"')
    [IO.File]::WriteAllText($source, $fixture, [Text.UTF8Encoding]::new($false))
    $previous = 'prose_history'
    $desktop = [FbeHiddenWindowsDesktop]::new()
    foreach ($locale in $Locales) {
        foreach ($catalog in @('Standard','Librusec')) {
            $case = "$locale-$catalog"
            $spec = $settingsByLocale[$locale]
            $expected = if ($catalog -eq 'Standard') {'sf_fantasy'} else {'sf_space_opera'}
            $settings = $settingsTemplate.Replace('</Settings>', "<IntefaceLangID>$($spec.Id)</IntefaceLangID><GenreCatalog>$catalog</GenreCatalog></Settings>")
            [IO.File]::WriteAllText($settingsPath, $settings, [Text.UTF8Encoding]::new($false))
            $report = Join-Path $iso.Root "$case.txt"
            $saved = Join-Path $iso.Root "$case.fb2"
            $environment = @{
                FBE_NEXT_TEST_MODE = '1'
                FBE_NEXT_TEST_SCENARIO = 'genre-popup-runtime'
                FBE_NEXT_TEST_SETTINGS_DIRECTORY = (Split-Path $settingsPath)
                FBE_TEST_GENRE_GROUP = $spec.Group
                FBE_TEST_GENRE_LABEL = $spec[$catalog]
                FBE_TEST_GENRE_ID = $expected
                FBE_TEST_GENRE_BEFORE = $previous
                FBE_TEST_GENRE_SAVE = $saved
            }
            Set-IsolatedRuntimeStage $iso $case
            $process = $desktop.Start($iso.Exe, $iso.Runtime, [string[]]@('--portable','-b',$report,$source), $environment)
            $exitCode = Wait-IsolatedFbeProcess -Process $process -Isolation $iso -Scenario $case -Report $report -TimeoutSeconds 35
            $observed = if (Test-Path $report) { Get-Content -LiteralPath $report -Raw } else { 'missing report' }
            if ($exitCode -ne 0 -or $observed -notmatch '(?m)^result=PASS\r?$') { throw "$case popup failed: $observed" }
            $reader = [Xml.XmlReader]::Create($saved, $readerSettings)
            $book = [Xml.XmlDocument]::new()
            try { $book.Load($reader) } finally { $reader.Dispose() }
            $namespaces = [Xml.XmlNamespaceManager]::new($book.NameTable)
            $namespaces.AddNamespace('f', $ns)
            $genre = $book.SelectSingleNode('/f:FictionBook/f:description/f:title-info/f:genre', $namespaces)
            $title = $book.SelectSingleNode('/f:FictionBook/f:description/f:title-info/f:book-title', $namespaces)
            if ($genre.InnerText -cne $expected -or $genre.GetAttribute('match') -cne '75' -or $title.InnerText -cne 'FBV Validate Smoke Test') {
                throw "$case changed the genre ID, match or title: $($genre.OuterXml)"
            }
            if ($EvidenceDirectory) {
                New-Item -ItemType Directory -Force -Path $EvidenceDirectory | Out-Null
                Copy-Item -LiteralPath $report,$saved -Destination $EvidenceDirectory
            }
            $source = $saved
            $previous = $expected
            Write-Host "$case PASS: localized popup label verified. Description saved $expected in valid FB2 with match=75."
        }
    }
    $passed = $true
} finally {
    if ($desktop) { $desktop.Dispose() }
    Complete-IsolatedFbeRuntime -Isolation $iso -Passed $passed
}
