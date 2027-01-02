[CmdletBinding()]
param([Parameter(Mandatory)][string]$FbeExe,
      [ValidateSet('square', 'small-square', 'circle', 'none')][string[]]$Modes = @('square', 'small-square', 'circle', 'none'),
      [ValidateSet('plain', 'emphasis', 'strong', 'link')][string]$Context = 'plain',
      [string]$ArtifactDirectory,
      [switch]$CheckDisplayToggle,
      [switch]$CheckSingleDisplayToggle,
      [switch]$CheckSingleEmptyRedo,
      [switch]$EmptyRedoControl,
      [switch]$CheckOtherNode,
      [switch]$OtherNodeControl,
      [switch]$ToggleControl,
      [switch]$CheckRepeatedApply,
      [switch]$CheckSourceRoundTrip,
      [switch]$CheckDirectInput,
      [switch]$CheckDirectSelection,
      [switch]$CheckCrossSelection,
      [switch]$CheckMarkerGeometry,
      [switch]$CheckRedoAfterDisplayChange,
      [switch]$RedoAfterDisplayControl,
      [switch]$CheckHistoryGuard,
      [ValidateSet('none','small-square')][string]$RepeatDisplay = 'none')
$ErrorActionPreference = 'Stop'
# These historical probes deliberately changed the display while history was
# live. The production guard now rejects that operation with a modal warning;
# fail immediately instead of hanging or presenting the guard as a full fix.
if($CheckDisplayToggle -or $CheckSingleDisplayToggle -or $CheckSingleEmptyRedo -or $CheckOtherNode -or $CheckRepeatedApply -or $CheckRedoAfterDisplayChange) {
    throw 'This diagnostic requires an unsafe display change with live history, now blocked by production. Use -CheckHistoryGuard to verify the protection; history-preserving switching remains unresolved.'
}
if(@(@($CheckRedoAfterDisplayChange, $RedoAfterDisplayControl, $CheckHistoryGuard) | Where-Object { $_ }).Count -gt 1) { throw 'Choose only one redo display diagnostic.' }
if(($CheckRedoAfterDisplayChange -or $RedoAfterDisplayControl -or $CheckHistoryGuard) -and (@($Modes).Count -ne 1 -or $Modes[0] -ne 'square' -or $Context -ne 'plain' -or $CheckDirectInput -or $CheckCrossSelection -or $CheckMarkerGeometry -or $CheckSourceRoundTrip -or $CheckDisplayToggle -or $CheckSingleDisplayToggle -or $CheckSingleEmptyRedo -or $EmptyRedoControl -or $CheckOtherNode -or $OtherNodeControl -or $ToggleControl -or $CheckRepeatedApply)) { throw 'Redo display diagnostic requires only -Modes square -Context plain.' }
if($CheckCrossSelection -and ($CheckDirectInput -or $CheckSourceRoundTrip -or $CheckDisplayToggle -or $CheckSingleDisplayToggle -or $CheckSingleEmptyRedo -or $EmptyRedoControl -or $CheckOtherNode -or $OtherNodeControl -or $ToggleControl -or $CheckRepeatedApply)) { throw 'Cross selection must run as its own diagnostic.' }
if($CheckMarkerGeometry -and ('none' -in $Modes)) { throw 'Marker geometry requires a visible marker mode.' }
if($CheckDirectSelection -and -not $CheckDirectInput) { throw 'Direct selection requires -CheckDirectInput.' }
if(@(@($CheckDisplayToggle, $CheckSingleDisplayToggle, $CheckSingleEmptyRedo, $EmptyRedoControl, $CheckOtherNode, $OtherNodeControl, $ToggleControl, $CheckRepeatedApply) | Where-Object { $_ }).Count -gt 1) { throw 'Choose only one NBSP diagnostic mode.' }
if($CheckDirectInput -and ($CheckDisplayToggle -or $CheckSingleDisplayToggle -or $CheckSingleEmptyRedo -or $EmptyRedoControl -or $CheckOtherNode -or $OtherNodeControl -or $ToggleControl -or $CheckRepeatedApply)) { throw 'Direct input cannot be combined with display-change diagnostics.' }
if($CheckRepeatedApply -and (@($Modes).Count -ne 1 -or $Modes[0] -ne 'square')) { throw 'Repeated-apply regression requires -Modes square.' }
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
if (-not $ArtifactDirectory) { $ArtifactDirectory = Join-Path $root 'build\community-feedback-nbsp' }
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
$ArtifactDirectory = [IO.Path]::GetFullPath($ArtifactDirectory)
New-Item -ItemType Directory -Force -Path $ArtifactDirectory | Out-Null
$names = @('FBE_NEXT_TEST_MODE', 'FBE_NEXT_TEST_SCENARIO', 'FBE_NEXT_TEST_NBSP_OUTPUT', 'FBE_NEXT_TEST_NBSP_TOGGLE', 'FBE_NEXT_TEST_NBSP_SOURCE', 'FBE_NEXT_TEST_NBSP_DIRECT', 'FBE_NEXT_TEST_NBSP_DIRECT_SELECTION', 'FBE_NEXT_TEST_NBSP_CROSS', 'FBE_NEXT_TEST_NBSP_GEOMETRY', 'FBE_NEXT_TEST_NBSP_REDO_DISPLAY', 'FBE_NEXT_TEST_NBSP_GUARD')
$old = @{}; foreach ($name in $names) { $old[$name] = [Environment]::GetEnvironmentVariable($name) }
$failures = @()
try {
    foreach ($mode in @(@('square', 0x25A1), @('small-square', 0x25AB), @('circle', 0x25E6), @('none', 0x00A0))) {
        $name = $mode[0]; $marker = [char]$mode[1]
        if ($name -notin $Modes) { continue }
        $iso = New-IsolatedFbeRuntime -FbeExe $FbeExe -Name "nbsp-$name"
        $passed = $false
        try {
            $settingsFile = New-IsolatedFbeSettingsSeed -Isolation $iso
            $settings = [IO.File]::ReadAllText($settingsFile).Replace('</Settings>', "<NBSPChar>$marker</NBSPChar></Settings>")
            [IO.File]::WriteAllText($settingsFile, $settings, [Text.UTF8Encoding]::new($false))
            $fixture = Join-Path $iso.DataPath 'input.fb2'
            $markup = switch ($Context) { 'plain' { 'word1word2' } 'emphasis' { '<emphasis>word1word2</emphasis>' } 'strong' { '<strong>word1word2</strong>' } 'link' { '<a l:href="#nbsp-probe">word1word2</a>' } }
            $fb2 = '<?xml version="1.0" encoding="utf-8"?><FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0" xmlns:l="http://www.w3.org/1999/xlink"><description><title-info><genre>prose</genre><author><first-name>Test</first-name><last-name>Author</last-name></author><book-title>NBSP test</book-title><lang>en</lang></title-info><document-info><author><first-name>Test</first-name><last-name>Author</last-name></author><date>2026</date><id>nbsp-test</id><version>1.0</version></document-info></description><body><section><p id="nbsp-prior">prior</p><p id="nbsp-probe">' + $markup + '</p></section></body></FictionBook>'
            if($CheckCrossSelection) { $fb2 = $fb2.Replace('</section></body>', '<p id="nbsp-cross"><emphasis>left</emphasis><strong>right</strong></p></section></body>') }
            if($CheckDirectInput) { $fb2 = $fb2.Replace('</section></body>', '<p>standalone tail</p></section></body>') }
            [IO.File]::WriteAllText($fixture, $fb2, [Text.UTF8Encoding]::new($false))
            $saved = Join-Path $iso.DataPath 'saved.fb2'
            $report = Join-Path $iso.DataPath 'report.txt'
            $env:FBE_NEXT_TEST_MODE = '1'; $env:FBE_NEXT_TEST_SCENARIO = 'nbsp-input-runtime'
            $env:FBE_NEXT_TEST_NBSP_TOGGLE = if($CheckDisplayToggle) { '1' } elseif($CheckSingleDisplayToggle) { '5' } elseif($CheckSingleEmptyRedo) { '6' } elseif($EmptyRedoControl) { '7' } elseif($CheckOtherNode) { '8' } elseif($OtherNodeControl) { '9' } elseif($ToggleControl) { '2' } elseif($CheckRepeatedApply -and $RepeatDisplay -eq 'small-square') { '4' } elseif($CheckRepeatedApply) { '3' } else { $null }
            $env:FBE_NEXT_TEST_NBSP_OUTPUT = $saved
            $env:FBE_NEXT_TEST_NBSP_SOURCE = if($CheckSourceRoundTrip) { '1' } else { $null }
            $env:FBE_NEXT_TEST_NBSP_DIRECT = if($CheckDirectInput) { '1' } else { $null }
            $env:FBE_NEXT_TEST_NBSP_DIRECT_SELECTION = if($CheckDirectSelection) { '1' } else { $null }
            $env:FBE_NEXT_TEST_NBSP_CROSS = if($CheckCrossSelection) { '1' } else { $null }
            $env:FBE_NEXT_TEST_NBSP_GEOMETRY = if($CheckMarkerGeometry) { '1' } else { $null }
            $env:FBE_NEXT_TEST_NBSP_REDO_DISPLAY = if($CheckRedoAfterDisplayChange) { '1' } elseif($RedoAfterDisplayControl) { '2' } elseif($CheckHistoryGuard) { '3' } else { $null }
            $env:FBE_NEXT_TEST_NBSP_GUARD = if($CheckHistoryGuard) { '1' } else { $null }
            $process = Start-Process -FilePath $iso.Exe -WorkingDirectory $iso.Runtime `
                -ArgumentList @('--portable', '-b', ('"' + $report + '"'), ('"' + $fixture + '"')) -PassThru
            $code = Wait-IsolatedFbeProcess -Process $process -Isolation $iso -Scenario 'nbsp-input-runtime' -Report $report -TimeoutSeconds 120
            $text = if (Test-Path -LiteralPath $report) { Get-Content -Raw -LiteralPath $report } else { '<missing>' }
            if (Test-Path -LiteralPath $report) { Copy-Item -LiteralPath $report -Destination (Join-Path $ArtifactDirectory "$Context-$name.txt") -Force }
            if (Test-Path -LiteralPath $saved) { Copy-Item -LiteralPath $saved -Destination (Join-Path $ArtifactDirectory "$Context-$name.fb2") -Force }
            if ($CheckCrossSelection -and (Test-Path -LiteralPath "$saved.cross.fb2")) { Copy-Item -LiteralPath "$saved.cross.fb2" -Destination (Join-Path $ArtifactDirectory "$Context-$name-cross.fb2") -Force }
            if ($CheckRepeatedApply -and (Test-Path -LiteralPath "$saved.repeat.fb2")) { Copy-Item -LiteralPath "$saved.repeat.fb2" -Destination (Join-Path $ArtifactDirectory "$Context-$name-repeat.fb2") -Force }
            $expectedMode = '{0:X4}' -f [int]$marker
            if (-not (Test-Path -LiteralPath $saved)) { throw "$name failed before save: $text" }
            $xml = [Xml.XmlDocument]::new(); $xml.Load($saved)
            $ns = [Xml.XmlNamespaceManager]::new($xml.NameTable); $ns.AddNamespace('fb', 'http://www.gribuser.ru/xml/fictionbook/2.0')
            $value = $xml.SelectSingleNode('//fb:p[@id="nbsp-probe"]', $ns).InnerText
            if ($Context -eq 'emphasis' -and -not $xml.SelectSingleNode('//fb:p[@id="nbsp-probe"]/fb:emphasis', $ns)) { throw 'Emphasis was lost.' }
            if ($Context -eq 'strong') {
                $strong = $xml.SelectSingleNode('//fb:p[@id="nbsp-probe"]/fb:strong', $ns)
                if (-not $strong -or $strong.InnerText -cne $value) { throw 'Strong formatting did not retain the complete text.' }
            }
            if ($Context -eq 'link') {
                $link = $xml.SelectSingleNode('//fb:p[@id="nbsp-probe"]/fb:a', $ns)
                if (-not $link -or $link.GetAttribute('href', 'http://www.w3.org/1999/xlink') -cne '#nbsp-probe') { throw 'Link or target was lost.' }
            }
            if($CheckRedoAfterDisplayChange -or $RedoAfterDisplayControl -or $CheckHistoryGuard) {
                $redoReaderSettings = [Xml.XmlReaderSettings]::new(); $redoReaderSettings.ValidationType = [Xml.ValidationType]::Schema
                $redoReaderSettings.XmlResolver = [Xml.XmlUrlResolver]::new(); $redoReaderSettings.Schemas.XmlResolver = [Xml.XmlUrlResolver]::new()
                [void]$redoReaderSettings.Schemas.Add('http://www.gribuser.ru/xml/fictionbook/2.0', (Join-Path $root 'runtime\FictionBook.xsd'))
                $redoReader = [Xml.XmlReader]::Create($saved, $redoReaderSettings)
                try { while($redoReader.Read()) {} } finally { $redoReader.Dispose() }
                $expectedApplied = if($CheckRedoAfterDisplayChange) { '1' } else { '0' }
                $validValue = $value.Length -eq 12 -and $value.Substring(0,5) -ceq 'word1' -and $value.Substring(7) -ceq 'word2' -and
                    @($value.Substring(5,2).ToCharArray() | Where-Object { $_ -eq [char]0x00A0 }).Count -eq 1 -and
                    @($value.Substring(5,2).ToCharArray() | Where-Object { $_ -eq ' ' }).Count -eq 1
                if(-not $validValue -or $code -ne 0 -or $text -notmatch '(?m)^redo-display-tested=1\r?$' -or $text -notmatch "(?m)^redo-display-applied=$expectedApplied\r?$" -or $text -notmatch '(?m)^result=pass\r?$') {
                    $codepoints = ($value.ToCharArray() | ForEach-Object { '{0:X4}' -f [int]$_ }) -join ','
                    throw "$name redo display diagnostic failed; saved codepoints=$codepoints; XSD passed: $text"
                }
                if($CheckHistoryGuard) {
                    foreach($flag in @('guard-tested','guard-empty','guard-undo','guard-redo','guard-page','guard-preserved','guard-tooltip','guard-other','guard-dialog','guard-no-change','guard-late','guard-late-warning','guard-reopened','guard-switch','guard-edit')) { if($text -notmatch ("(?m)^" + $flag + "=1\r?$")) { throw "History guard failed ($flag): $text" } }
                    $savedSettings = [Xml.XmlDocument]::new(); $savedSettings.Load($settingsFile)
                    $savedMarker = $savedSettings.SelectSingleNode('/FBE/Settings[@ID="0"]/NBSPChar')
                    if(-not $savedMarker -or $savedMarker.InnerText -cne [string]$marker) { throw 'The rejected display change was not rolled back in saved settings.' }
                }
                $passed = $true
                Write-Host "NBSP redo after display, saved XML and independent XSD: PASS ($name; applied=$expectedApplied)."
                continue
            }
            $expectedSuffix = if($CheckSingleEmptyRedo -or $EmptyRedoControl) { 'wOrd2' } else { 'word2' }
            if($CheckDirectInput) {
                $expectedLength = if($CheckDirectSelection) { 12 } else { 13 }
                if($value.Length -ne $expectedLength -or $value[8] -ne [char]0x00A0) { throw "$name did not save the directly entered NBSP at the expected position" }
                $value = $value.Remove(8, 1)
                if($CheckDirectSelection) { $value = $value.Insert(8, 'o') }
            }
            if ($value.Length -ne 12 -or $value.Substring(0,5) -cne 'word1' -or $value.Substring(7) -cne $expectedSuffix -or
                @($value.Substring(5,2).ToCharArray() | Where-Object { $_ -ne ' ' -and $_ -ne [char]0x00A0 }).Count -ne 0) { throw "$name saved unexpected characters" }
            if (@($value.Substring(5,2).ToCharArray() | Where-Object { $_ -eq [char]0x00A0 }).Count -ne 1) { throw "$name did not save exactly one real NBSP" }
            if ($marker -ne [char]0x00A0 -and $value.Contains([string]$marker)) { throw "$name saved its display marker" }
            $readerSettings = [Xml.XmlReaderSettings]::new()
            $readerSettings.ValidationType = [Xml.ValidationType]::Schema
            $readerSettings.XmlResolver = [Xml.XmlUrlResolver]::new()
            $readerSettings.Schemas.XmlResolver = [Xml.XmlUrlResolver]::new()
            [void]$readerSettings.Schemas.Add('http://www.gribuser.ru/xml/fictionbook/2.0', (Join-Path $root 'runtime\FictionBook.xsd'))
            $reader = [Xml.XmlReader]::Create($saved, $readerSettings)
            try { while ($reader.Read()) {} } finally { $reader.Dispose() }
            if($CheckCrossSelection -and (Test-Path -LiteralPath "$saved.cross.fb2")) {
                $crossXml = [Xml.XmlDocument]::new(); $crossXml.Load("$saved.cross.fb2")
                $crossNs = [Xml.XmlNamespaceManager]::new($crossXml.NameTable); $crossNs.AddNamespace('fb', 'http://www.gribuser.ru/xml/fictionbook/2.0')
                $cross = $crossXml.SelectSingleNode('//fb:p[@id="nbsp-cross"]', $crossNs)
                if(-not $cross) { throw 'Cross-selection paragraph is missing.' }
                $emphasis = $cross.SelectSingleNode('fb:emphasis', $crossNs); $strong = $cross.SelectSingleNode('fb:strong', $crossNs)
                if(-not $cross -or $cross.InnerText -cne ('le' + [char]0x00A0 + 'ht') -or -not $emphasis -or -not $strong -or -not $emphasis.InnerText.StartsWith('le') -or -not $strong.InnerText.EndsWith('ht')) { throw 'Cross-selection saved unexpected content or lost formatting.' }
                $crossReader = [Xml.XmlReader]::Create("$saved.cross.fb2", $readerSettings)
                try { while($crossReader.Read()) {} } finally { $crossReader.Dispose() }
            }
            if($CheckRepeatedApply) {
                $repeatPath = "$saved.repeat.fb2"
                $repeatXml = [Xml.XmlDocument]::new(); $repeatXml.Load($repeatPath)
                $repeatNs = [Xml.XmlNamespaceManager]::new($repeatXml.NameTable); $repeatNs.AddNamespace('fb', 'http://www.gribuser.ru/xml/fictionbook/2.0')
                $repeatText = $repeatXml.SelectSingleNode('//fb:p[@id="nbsp-probe"]', $repeatNs).InnerText
                if(-not $repeatText.EndsWith([string][char]0x25A1)) { throw 'The typed square was not preserved in the saved FB2.' }
                $repeatReader = [Xml.XmlReader]::Create($repeatPath, $readerSettings)
                try { while($repeatReader.Read()) {} } finally { $repeatReader.Dispose() }
            }
            Write-Host "NBSP saved XML and independent XSD: PASS ($Context/$name)."
            $toggleExpected = if($CheckDisplayToggle -or $CheckSingleDisplayToggle -or $CheckSingleEmptyRedo -or $EmptyRedoControl -or $CheckOtherNode -or $OtherNodeControl -or $ToggleControl) { '1' } else { '0' }
            if($text -notmatch "(?m)^toggle-tested=$toggleExpected\r?$") { throw "$name did not report the requested display-toggle mode: $text" }
            $appliedExpected = if($CheckDisplayToggle -or $CheckSingleDisplayToggle -or $CheckSingleEmptyRedo -or $CheckOtherNode) { '1' } else { '0' }
            if($text -notmatch "(?m)^toggle-applied=$appliedExpected\r?$") { throw "$name did not report the requested display change: $text" }
            if(($CheckSingleEmptyRedo -or $EmptyRedoControl) -and ($text -notmatch '(?m)^empty-redo-tested=1\r?$' -or $text -notmatch '(?m)^empty-redo-ready=1\r?$')) { throw "$name did not establish an empty Redo stack: $text" }
            if($CheckRepeatedApply -and $text -notmatch '(?m)^repeat-applied=1\r?$') { throw "$name did not run the repeated-settings diagnostic: $text" }
            if($CheckSourceRoundTrip -and ($text -notmatch '(?m)^source-tested=1\r?$' -or $text -notmatch '(?m)^source-roundtrip=1\r?$')) { throw "$name did not preserve the document through Body/Source: $text" }
            if($CheckDirectInput -and $text -notmatch '(?m)^direct-tested=1\r?$') { throw "$name did not run the direct NBSP input diagnostic: $text" }
            if($CheckDirectInput -and $text -notmatch '(?m)^standalone-nbsp=1\r?$') { throw "$name lost a standalone NBSP: $text" }
            if($CheckDirectSelection -and $text -notmatch '(?m)^direct-selection-tested=1\r?$') { throw "$name did not run the direct NBSP selection diagnostic: $text" }
            if($CheckCrossSelection -and ($text -notmatch '(?m)^cross-tested=1\r?$' -or -not (Test-Path -LiteralPath "$saved.cross.fb2"))) { throw "$name did not complete the cross-selection diagnostic: $text" }
            if($CheckMarkerGeometry -and ($text -notmatch '(?m)^geometry-tested=1\r?$' -or $text -notmatch '(?m)^geometry-found=1\r?$' -or $text -notmatch '(?m)^geometry-unchanged=1\r?$')) { throw "$name did not preserve the document while measuring its marker: $text" }
            if ($code -ne 0 -or $text -notmatch "(?m)^mode=$expectedMode\r?$" -or $text -notmatch '(?m)^result=pass\r?$') { throw "$name failed: $text" }
            $passed = $true
            if($CheckRepeatedApply) { Write-Host "Repeated settings preserve typed marker and save/reopen: PASS ($Context/$name/$RepeatDisplay)." }
            else { Write-Host "NBSP input/Undo/Redo: PASS ($Context/$name)." }
        } catch {
            $failures += "$name`: $($_.Exception.Message)"
            Write-Warning $failures[-1]
        } finally { Complete-IsolatedFbeRuntime -Isolation $iso -Passed $passed }
    }
    if ($failures.Count) { throw "NBSP runtime failures: $($failures.Count) of $($Modes.Count); see saved reports." }
} finally { foreach ($name in $names) { [Environment]::SetEnvironmentVariable($name, $old[$name]) } }
