[CmdletBinding()]
param(
    [Parameter(Mandatory)][string[]]$Package,
    [Parameter(Mandatory)][string]$FbeExe,
    [string]$BaselineFbeExe,
    [Parameter(Mandatory)][string]$EvidenceDirectory,
    [ValidateRange(1, 10)][int]$Repetitions = 3,
    [switch]$Faults
)

$ErrorActionPreference = 'Stop'
if ($Faults -and $BaselineFbeExe) { throw 'Run fault injection separately from performance comparison.' }
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
if (-not ('FbeHiddenWindowsDesktop' -as [type])) {
    Add-Type -Path (Join-Path $PSScriptRoot 'HiddenWindowsDesktop.cs')
}
$evidence = (New-Item -ItemType Directory -Path $EvidenceDirectory -Force).FullName
$schema = (Resolve-Path (Join-Path $PSScriptRoot '../../runtime/FictionBook.xsd')).Path
$readerSettings = [Xml.XmlReaderSettings]::new()
$readerSettings.ValidationType = [Xml.ValidationType]::Schema
$readerSettings.Schemas.XmlResolver = [Xml.XmlUrlResolver]::new()
$null = $readerSettings.Schemas.Add('http://www.gribuser.ru/xml/fictionbook/2.0', $schema)
$original = Join-Path $PSScriptRoot 'fixtures/existing-book.fb2'
$executables = [ordered]@{}
if ($BaselineFbeExe) { $executables.baseline = (Resolve-Path -LiteralPath $BaselineFbeExe).Path }
$executables.candidate = (Resolve-Path -LiteralPath $FbeExe).Path

function Read-Book([string]$Path) {
    $document = [Xml.XmlDocument]::new()
    $document.Load($Path)
    return ,$document
}

function Get-BookText([Xml.XmlDocument]$Document) {
    # Formatting-only whitespace and the serialization declaration are not book data.
    # XML text, element ordering, and attributes are retained.
    $Document.DocumentElement.OuterXml
}

function Get-BinaryEvidence([Xml.XmlDocument]$Document) {
    $binaries = $Document.SelectNodes('/*[local-name()="FictionBook"]/*[local-name()="binary"]')
    $rows = foreach ($binary in $binaries) {
        $bytes = [Convert]::FromBase64String($binary.InnerText)
        [pscustomobject]@{
            Id = $binary.GetAttribute('id')
            MediaType = $binary.GetAttribute('content-type')
            Bytes = $bytes.Length
            SHA256 = [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($bytes))
        }
    }
    return $rows
}

function Invoke-EditorImport([string]$InputPath, $Isolation, [string]$Prefix, [bool]$InjectFaults) {
    $iso = $Isolation
    $desktop = $null
    try {
        $profile = 'import-' + [Guid]::NewGuid().ToString('N')
        $iso.DataPath = Join-Path $iso.Root $profile
        [IO.File]::WriteAllText((Join-Path $iso.Root 'portable.ini'), "[Portable]`r`nDataPath=$profile`r`n")
        $null = New-IsolatedFbeSettingsSeed $iso
        $previousBook = Join-Path $iso.Root 'original.fb2'
        Copy-Item -LiteralPath $original -Destination $previousBook
        $saved = Join-Path $evidence "$Prefix.fb2"
        $report = Join-Path $evidence "$Prefix.txt"
        if (Test-Path -LiteralPath $saved) { throw "Evidence already exists: $saved" }
        $options = @{
            FBE_NEXT_TEST_MODE = '1'
            FBE_NEXT_TEST_SCENARIO = 'editor-import-comparison'
            FBE_NEXT_TEST_IMPORT_PACKAGE = $InputPath
            FBE_NEXT_TEST_SAVE_PATH = $saved
            FBE_NEXT_TRACE = $(if ($InjectFaults) { '1' } else { '0' })
            FBE_NEXT_TEST_IMPORT_FAULTS = $(if ($InjectFaults) { '1' } else { '0' })
        }
        $desktop = [FbeHiddenWindowsDesktop]::new()
        $process = $desktop.Start($iso.Exe, $iso.Root, @('--portable', '-b', $report, $previousBook), $options)
        $code = Wait-IsolatedFbeProcess -Process $process -Isolation $iso -Scenario $Prefix -Report $report -TimeoutSeconds 180
        $result = Get-Content -LiteralPath $report -Raw
        if ($code -ne 0 -or $result -notmatch '(?m)^result=PASS\r?$') { throw "Editor import $Prefix failed (exit $code): $result" }
        $reader = [Xml.XmlReader]::Create($saved, $readerSettings)
        try { while ($reader.Read()) {} } finally { $reader.Dispose() }
        $output = Read-Book $saved
        $before = Read-Book "$saved.import.xml"
        $after = Read-Book "$saved.reopen.xml"
        if ((Get-BookText $before) -cne (Get-BookText $after)) {
            throw "Import XML changed after save and reopen: $Prefix"
        }
        $binaries = @(Get-BinaryEvidence $output)
        ConvertTo-Json -InputObject $binaries | Set-Content -LiteralPath "$saved.binaries.json" -Encoding utf8NoBOM
        [long]$binaryBytes = 0
        foreach ($binary in $binaries) { $binaryBytes += $binary.Bytes }
        Write-Host "$Prefix XSD and import/reopen agreement PASS, $($binaries.Count) binaries"
        $metrics = ConvertFrom-StringData $result
        return [pscustomobject]@{
            Path = $saved
            ImportMicroseconds = [long]$metrics.import_us
            PrivateBefore = [long]$metrics.private_before
            PrivatePeakSampled = [long]$metrics.private_peak_sampled
            WorkingPeak = [long]$metrics.working_peak
            PrivateClosed = [long]$metrics.private_closed
            WorkingClosed = [long]$metrics.working_closed
            BinaryCount = $binaries.Count
            BinaryBytes = $binaryBytes
            Encoding = $metrics.encoding
        }
    } finally {
        if ($desktop) { $desktop.Dispose() }
    }
}

$measurements = [Collections.Generic.List[object]]::new()
$runtimes = @{}
$passed = $false
try {
    foreach ($kind in $executables.Keys) {
        $runtimes[$kind] = New-IsolatedFbeRuntime -FbeExe $executables[$kind] -Name "import-$kind"
    }
    foreach ($source in $Package) {
        $inputPath = (Resolve-Path -LiteralPath $source).Path
        $inputHash = (Get-FileHash -LiteralPath $inputPath).Hash
        $file = Get-Item -LiteralPath $inputPath
        for ($iteration = 1; $iteration -le $Repetitions; $iteration++) {
            $paired = @{}
            foreach ($kind in $executables.Keys) {
                $prefix = "$($file.BaseName)-$($file.Extension.TrimStart('.'))-$kind-$iteration"
                $measurement = Invoke-EditorImport $inputPath $runtimes[$kind] $prefix $Faults.IsPresent
                $measurement | Add-Member -NotePropertyMembers @{ Package = $file.Name; PackageSHA256 = $inputHash; Build = $kind; Iteration = $iteration }
                $measurements.Add($measurement)
                $measurements | Export-Csv -LiteralPath (Join-Path $evidence 'measurements.csv')
                $paired[$kind] = $measurement
            }
            if ($BaselineFbeExe) {
                $left = Read-Book $paired.baseline.Path
                $right = Read-Book $paired.candidate.Path
                if ($file.Extension -ieq '.epub') {
                    # ImportEPUB generates a fresh document UUID on each import; element IDs remain comparable.
                    $idPath = '/*[local-name()="FictionBook"]/*[local-name()="description"]/*[local-name()="document-info"]/*[local-name()="id"]'
                    $leftId = $left.SelectSingleNode($idPath)
                    $rightId = $right.SelectSingleNode($idPath)
                    if (!$leftId -or !$rightId -or $leftId.InnerText -notmatch '^[0-9a-f]{8}(-[0-9a-f]{4}){3}-[0-9a-f]{12}$' -or
                        $rightId.InnerText -notmatch '^[0-9a-f]{8}(-[0-9a-f]{4}){3}-[0-9a-f]{12}$' -or $leftId.InnerText -eq $rightId.InnerText) {
                        throw "Expected an independently generated EPUB document UUID: $($file.Name)"
                    }
                    $leftId.InnerText = $rightId.InnerText
                }
                if ($paired.baseline.Encoding -cne $paired.candidate.Encoding -or (Get-BookText $left) -cne (Get-BookText $right)) {
                    throw "Saved FB2 differs between baseline and candidate: $($file.Name), iteration $iteration"
                }
                Write-Host "$($file.Name) baseline and candidate XML PASS"
            }
        }
        if ((Get-FileHash -LiteralPath $inputPath).Hash -cne $inputHash) { throw "Import changed its input: $inputPath" }
    }
    $passed = $true
} finally {
    foreach ($runtime in $runtimes.Values) { Complete-IsolatedFbeRuntime -Isolation $runtime -Passed $passed }
}
