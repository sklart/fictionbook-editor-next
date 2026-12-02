#Requires -Version 7.0
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$FbeExe,
    [Parameter(Mandatory)][string]$ArtifactDirectory,
    [switch]$Bundled
)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
$names = 'FBE_NEXT_TEST_MODE', 'FBE_NEXT_TEST_SCENARIO', 'FBE_NEXT_TEST_NBSP_OUTPUT',
    'FBE_NEXT_TEST_NBSP_BUILTIN', 'FBE_NEXT_TEST_NBSP_BUILTIN_KIND'
$previous = @{}
foreach ($key in $names) { $previous[$key] = [Environment]::GetEnvironmentVariable($key) }
$failures = [System.Collections.Generic.List[string]]::new()
$null = New-Item -ItemType Directory -Force $ArtifactDirectory
$fixture = Get-Content -Raw -Encoding utf8 -LiteralPath (Join-Path $PSScriptRoot 'fixtures/search-typographic-spaces.fb2')
$fixture = $fixture.Replace('<p>Pair x</p>', @'
      <p>Pair x</p>
      <p id="script-create">before</p>
      <p id="script-html">before</p>
      <p id="script-inner">before</p>
      <p id="script-paste">Pastesuffix</p>
      <p id="script-regexp">Regex&#160;<strong>old</strong></p>
      <p>Symbols &#x25A1;&#x25AA;&#x25AB;&#x25E6;</p>
'@)
if ($Bundled) {
    $cases = [ordered]@{
        name = @('06_Чистка/04_Фамилия И. О..js', '<p id="script-builtin">И. О. Иванов</p>')
        number = @('06_Чистка/07_10.000.000.000.js', '<p id="script-builtin">Сумма 10.000.000.000 рублей.</p>')
        cleanup = @('06_Чистка/01_Генеральная уборка.js', '<p id="script-builtin">1. Пункт</p>')
        poem = @('09_Стихи/04_Стихи лесенкой_stokber.js', '<poem><stanza><v id="script-builtin">Line</v><v id="script-poem-end">Next</v></stanza></poem>')
    }
} else {
    $cases = [ordered]@{ default = 0xA0; square = 0x25A1; smallSquare = 0x25AB; circle = 0x25E6 }
}
try {
    foreach ($mode in $cases.GetEnumerator()) {
        $iso = New-IsolatedFbeRuntime -FbeExe $FbeExe -Name "nbsp-script-$($mode.Key)"
        $passed = $false
        try {
            $settingsFile = New-IsolatedFbeSettingsSeed -Isolation $iso -StartupScriptsDirectory (Join-Path $iso.Root 'empty-scripts')
            $glyph = [char]$(if ($Bundled) { 0x25A1 } else { $mode.Value })
            $settings = [IO.File]::ReadAllText($settingsFile).Replace('</Settings>', "<NBSPChar>$glyph</NBSPChar></Settings>")
            [IO.File]::WriteAllText($settingsFile, $settings)
            $inputBook = Join-Path $iso.DataPath 'input.fb2'
            $contents = $fixture
            if ($Bundled) { $contents = $contents.Replace('<p>Pair x</p>', $mode.Value[1]) }
            [IO.File]::WriteAllText($inputBook, $contents)
            $report = Join-Path $iso.DataPath 'report.txt'
            $saved = Join-Path $iso.DataPath 'saved.fb2'
            $env:FBE_NEXT_TEST_MODE = '1'
            $env:FBE_NEXT_TEST_SCENARIO = 'nbsp-script-compatibility'
            $env:FBE_NEXT_TEST_NBSP_OUTPUT = $saved
            $env:FBE_NEXT_TEST_NBSP_BUILTIN_KIND = if ($Bundled) { $mode.Key } else { $null }
            $env:FBE_NEXT_TEST_NBSP_BUILTIN = if ($Bundled) {
                (Resolve-Path -LiteralPath (Join-Path $iso.Runtime ('Scripts/' + $mode.Value[0]))).Path
            } else { $null }
            $process = Start-Process -FilePath $iso.Exe -WorkingDirectory $iso.Runtime -WindowStyle Hidden -PassThru `
                -ArgumentList @('--portable', '-b', ('"' + $report + '"'), ('"' + $inputBook + '"'))
            $code = Wait-IsolatedFbeProcess -Process $process -Isolation $iso -Scenario $env:FBE_NEXT_TEST_SCENARIO -Report $report -TimeoutSeconds 90
            $result = Get-Content -Raw -LiteralPath $report
            Copy-Item -LiteralPath $report -Destination (Join-Path $ArtifactDirectory "$($mode.Key).txt")
            if (Test-Path -LiteralPath $saved) { Copy-Item -LiteralPath $saved -Destination (Join-Path $ArtifactDirectory "$($mode.Key).fb2") }
            if ($code -ne 0 -or $result -notmatch '(?m)^result=PASS\r?$') { throw $result }
            $schema = [Xml.XmlReaderSettings]::new()
            $schema.ValidationType = [Xml.ValidationType]::Schema
            $schema.Schemas.XmlResolver = [Xml.XmlUrlResolver]::new()
            $null = $schema.Schemas.Add('http://www.gribuser.ru/xml/fictionbook/2.0',
                (Resolve-Path (Join-Path $PSScriptRoot '../../runtime/FictionBook.xsd')).Path)
            $reader = [Xml.XmlReader]::Create($saved, $schema)
            try { while ($reader.Read()) {} } finally { $reader.Dispose() }
            Write-Output "NBSP script compatibility ($($mode.Key)): PASS"
            $passed = $true
        } catch {
            $failures.Add("$($mode.Key): $($_.ToString())")
        } finally {
            Complete-IsolatedFbeRuntime -Isolation $iso -Passed $passed
        }
    }
} finally {
    foreach ($key in $names) { [Environment]::SetEnvironmentVariable($key, $previous[$key]) }
}
if ($failures.Count) { throw ($failures -join "`n") }
