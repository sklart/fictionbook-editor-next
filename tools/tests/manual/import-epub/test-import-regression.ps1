<# Validates the FB2 results and diagnostics of an FBEConvertCLI EPUB corpus run. #>
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$ReportPath,
    [string]$OutputPath = '',
    [switch]$RequireLunaSvg
)

$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..\..\..\..')).Path
if (-not $OutputPath) { $OutputPath = Join-Path $repoRoot 'out\manual\import-epub\regression-report.txt' }
if (-not (Test-Path -LiteralPath $ReportPath -PathType Leaf)) { throw "CSV report not found: $ReportPath" }
New-Item -ItemType Directory -Force -Path (Split-Path -Parent $OutputPath) | Out-Null

$lines = [Collections.Generic.List[string]]::new()
$errors = [Collections.Generic.List[string]]::new()
function Add-Line([string]$Text) { $lines.Add($Text); Write-Host $Text }
function Add-Error([string]$Text) { $errors.Add($Text); Add-Line "ERROR: $Text" }
function Add-Warning([string]$Text) { Add-Line "WARNING: $Text" }
function Find-Rows([object[]]$Rows, [string]$Pattern, [switch]$ConvertedOnly) {
    return @($Rows | Where-Object { ($_.Source -like $Pattern -or $_.Output -like $Pattern) -and (-not $ConvertedOnly -or $_.Status -in 'success','warning') })
}

$rows = @(Import-Csv -LiteralPath $ReportPath | Where-Object sourceFormat -eq 'epub' | ForEach-Object {
    $job = $_
    $summary = [ordered]@{
        Source = $job.source; Output = $job.destination; Status = $job.status; Message = $job.message
        Images = 0; Binaries = 0; MissingImageBinaries = 0; NoteLinks = 0; Tables = 0; DuplicateIds = 0
        SvgImages = 0; SvgConverted = 0; SvgPlaceholders = 0
    }
    if ($job.status -in 'success','warning') {
        [xml]$fb2 = Get-Content -LiteralPath $job.destination -Raw -Encoding UTF8
        $ns = [Xml.XmlNamespaceManager]::new($fb2.NameTable)
        $ns.AddNamespace('f', 'http://www.gribuser.ru/xml/fictionbook/2.0')
        $ns.AddNamespace('l', 'http://www.w3.org/1999/xlink')
        $images = $fb2.SelectNodes('//f:image', $ns)
        $binaries = $fb2.SelectNodes('/f:FictionBook/f:binary', $ns)
        $binaryIds = @($binaries | ForEach-Object { '#' + $_.GetAttribute('id') })
        $summary.Images = $images.Count
        $summary.Binaries = $binaries.Count
        $summary.MissingImageBinaries = @($images | Where-Object { $binaryIds -cnotcontains $_.GetAttribute('href', 'http://www.w3.org/1999/xlink') }).Count
        $summary.NoteLinks = $fb2.SelectNodes('//f:a[@type="note" and starts-with(@l:href, "#")]', $ns).Count
        $summary.Tables = $fb2.SelectNodes('//f:table', $ns).Count
        $summary.DuplicateIds = @($fb2.SelectNodes('//*[@id]') | Group-Object -Property { $_.GetAttribute('id') } -CaseSensitive | Where-Object Count -gt 1).Count
        if ($job.message -match '(?m)^SVG: (\d+) found, (\d+) converted, (\d+) placeholders') {
            $summary.SvgImages = [int]$Matches[1]
            $summary.SvgConverted = [int]$Matches[2]
            $summary.SvgPlaceholders = [int]$Matches[3]
        }
    }
    [pscustomobject]$summary
})
Add-Line 'ImportEPUB regression test report'
Add-Line "Report: $ReportPath"
Add-Line "Rows: $($rows.Count)"

$failed = @($rows | Where-Object Status -eq 'error')
if ($failed.Count) { Add-Error "FAILED rows found: $($failed.Count)"; $failed | Select-Object -First 10 | ForEach-Object { Add-Line "  FAILED: $($_.Source) -> $($_.Message)" } } else { Add-Line 'OK: no FAILED rows' }

$missingImages = @($rows | Where-Object MissingImageBinaries -gt 0)
if ($missingImages.Count) { Add-Error "MissingImageBinaries is non-zero in $($missingImages.Count) row(s)" } else { Add-Line 'OK: MissingImageBinaries = 0' }

$noteRows = Find-Rows $rows '*friedrich-engels*working-class*' -ConvertedOnly
if ($noteRows.Count) {
    $maxNoteLinks = ($noteRows | Measure-Object -Property NoteLinks -Maximum).Maximum
    if ($maxNoteLinks -le 0) { Add-Error 'friedrich-engels: NoteLinks must be greater than 0' } else { Add-Line "OK: friedrich-engels NoteLinks = $maxNoteLinks" }
} elseif ((Find-Rows $rows '*friedrich-engels*working-class*').Count) { Add-Warning 'friedrich-engels was skipped; NoteLinks was not rechecked' } else { Add-Warning 'friedrich-engels row was not present' }

$tableRows = Find-Rows $rows '*linear-algebra*' -ConvertedOnly
if ($tableRows.Count) {
    $maxTables = ($tableRows | Measure-Object -Property Tables -Maximum).Maximum
    if ($maxTables -le 0) { Add-Error 'linear-algebra: Tables must be greater than 0' } else { Add-Line "OK: linear-algebra Tables = $maxTables" }
} elseif ((Find-Rows $rows '*linear-algebra*').Count) { Add-Warning 'linear-algebra was skipped; Tables was not rechecked' } else { Add-Warning 'linear-algebra row was not present' }

$duplicateRows = @($rows | Where-Object DuplicateIds -gt 0)
if ($duplicateRows.Count) { Add-Warning "DuplicateIds is non-zero in $($duplicateRows.Count) row(s)" } else { Add-Line 'OK: DuplicateIds = 0' }

$svgRows = Find-Rows $rows '*svg-in-spine*' -ConvertedOnly
if ($svgRows.Count) {
    foreach ($row in $svgRows) {
        if ($row.Images -ne $row.Binaries) { Add-Error "SVG: Images != Binaries for $($row.Source)" }
        if ($RequireLunaSvg) {
            if ($row.SvgImages -le 0 -or $row.SvgConverted -le 0) { Add-Error "SVG: LunaSVG did not convert $($row.Source)" }
            if ($row.SvgPlaceholders -gt 0) { Add-Error "SVG: LunaSVG used a placeholder for $($row.Source)" }
        }
    }
    Add-Line "OK: SVG rows checked: $($svgRows.Count)"
} else { Add-Warning 'SVG rows were not present' }

Add-Line "Errors: $($errors.Count)"
$lines | Set-Content -LiteralPath $OutputPath -Encoding utf8
if ($errors.Count) { throw ($errors -join '; ') }
