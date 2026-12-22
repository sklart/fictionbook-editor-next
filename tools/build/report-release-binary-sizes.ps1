[CmdletBinding()]
param(
    [string]$Reference,
    [string]$BatchOutputDirectory = 'out\Release',
    [string]$ReleaseDirectory = 'out\Release',
    [string]$SharedMuiDirectory,
    [switch]$RequireAll,
    [string]$ShellBuildDirectory = 'out\package\shell-build',
    [string]$JsonPath,
    [string]$SummaryPath,
    [string]$DiaReader,
    [string]$DiaLibrary
)

$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
. (Join-Path $PSScriptRoot 'PeBinaryMetrics.ps1')

function Resolve-ReportPath([string]$Path) {
    if ([IO.Path]::IsPathRooted($Path)) { return $Path }
    return Join-Path $repoRoot $Path
}

$releaseRoot = Resolve-ReportPath $ReleaseDirectory
$batchRoot = Resolve-ReportPath $BatchOutputDirectory
$shellRoot = Resolve-ReportPath $ShellBuildDirectory
$languageRoot = if ($SharedMuiDirectory) { Resolve-ReportPath $SharedMuiDirectory } else { Join-Path $releaseRoot 'Lang/Shell' }
$paths = [ordered]@{}
foreach ($relative in @(
    'FBE.exe', 'FBV.exe', 'FBShell.dll',
    'Plugins\ExportHTML.dll', 'Plugins\ExportDOCX.dll', 'Plugins\ExportEPUB.dll',
    'Plugins\ImportEPUB.dll', 'Plugins\ImportEPUBLunaSVG.dll',
    'Plugins\ImportFB3.dll', 'Plugins\ExportFB3.dll',
    'Resources\easter_egg.dll', 'Lang\Shell\FBVVerbResources.dll'
)) {
    $paths[$relative] = Join-Path $releaseRoot $relative
}
$paths['FBEConvertCLI.exe'] = Join-Path $batchRoot 'FBEConvertCLI.exe'
$paths['Lang\Shell\FBVVerbResources.dll'] = Join-Path $languageRoot 'FBVVerbResources.dll'
$paths['Shell\FBShell.dll'] = Join-Path $shellRoot 'Win32\Release\FBShell.dll'
$paths['Shell\FBShell64.dll'] = Join-Path $shellRoot 'x64\Release\FBShell.dll'
if (Test-Path -LiteralPath $languageRoot -PathType Container) {
    foreach ($file in (Get-ChildItem -LiteralPath $languageRoot -Recurse -File -Filter 'FBVVerbResources.dll.mui' | Sort-Object FullName)) {
        $paths['Lang\Shell\' + [IO.Path]::GetRelativePath($languageRoot,$file.FullName)] = $file.FullName
    }
}

$referencePath = $null
$referenceByName = @{}
if ($Reference) {
    $referencePath = (Resolve-Path -LiteralPath $Reference).Path
    if (Test-Path -LiteralPath $referencePath -PathType Leaf) {
        $referenceReport = Get-Content -LiteralPath $referencePath -Raw | ConvertFrom-Json
        if ($referenceReport.schemaVersion -ne 1) { throw "Unsupported binary-size report: $referencePath" }
        foreach ($binary in $referenceReport.binaries) {
            $referenceByName[$binary.name] = $binary.current
        }
    }
}

$results = @(
    foreach ($name in $paths.Keys) {
        $path = $paths[$name]
        if (!(Test-Path -LiteralPath $path -PathType Leaf)) {
            if ($RequireAll) { throw "Missing required binary size input: $name" }
            Write-Verbose "Missing: $name"
            [pscustomobject]@{ name = $name; current = $null; reference = $null; deltaBytes = $null; deltaPercent = $null }
            continue
        }
        $current = Get-FbePeMetrics $path
        $before = $referenceByName[$name]
        if ($referencePath -and (Test-Path -LiteralPath $referencePath -PathType Container)) {
            $referenceBinary = Join-Path $referencePath $name
            if (Test-Path -LiteralPath $referenceBinary -PathType Leaf) {
                $before = Get-FbePeMetrics $referenceBinary
            }
        }
        $deltaBytes = if ($null -ne $before) { $current.bytes - $before.bytes } else { $null }
        $deltaPercent = if ($before.bytes) { [Math]::Round(100.0 * $deltaBytes / $before.bytes, 4) } else { $null }
        [pscustomobject]@{
            name = $name
            current = $current
            reference = $before
            deltaBytes = $deltaBytes
            deltaPercent = $deltaPercent
        }
    }
)

$attribution = $null
if ($DiaReader -or $DiaLibrary) {
    if (!$DiaReader -or !$DiaLibrary) { throw 'Specify both -DiaReader and -DiaLibrary.' }
    $editor = $results | Where-Object name -eq 'FBE.exe'
    if (!$editor.current) { throw 'FBE.exe is required for DIA attribution.' }
    $dump = New-TemporaryFile
    try {
        & (Resolve-ReportPath $DiaReader) (Resolve-ReportPath $DiaLibrary) $paths['FBE.exe'] $releaseRoot > $dump.FullName
        if ($LASTEXITCODE -ne 0) { throw 'DIA could not read the contributions from the matching FBE.pdb.' }
        $analyzer = Join-Path $repoRoot 'tools\perf\report-fbe-dia-contributions.py'
        $analysis = $editor.current | ConvertTo-Json -Depth 10 -Compress | & python $analyzer $dump.FullName
        if ($LASTEXITCODE -ne 0) { throw 'DIA contribution analysis failed.' }
        $attribution = $analysis | ConvertFrom-Json
    } finally {
        Remove-Item -LiteralPath $dump.FullName
    }
}

Write-Host 'Release binary sizes:'
foreach ($result in $results) {
    if (!$result.current) { continue }
    $line = '{0,-40} {1,12:N0} bytes' -f $result.name, $result.current.bytes
    if ($null -ne $result.deltaBytes) {
        $line += '  delta {0:+#,0;-#,0;0} bytes ({1:+0.00;-0.00;0.00}%)' -f $result.deltaBytes, $result.deltaPercent
    } elseif ($Reference) {
        $line += '  (not present in reference)'
    }
    $sectionSizes = ($result.current.sections | ForEach-Object { "$($_.name)=$($_.fileBytes)" }) -join ', '
    Write-Host "$line  [$sectionSizes]"
}
if ($attribution) {
    Write-Host 'FBE.exe file-backed bytes by owner (DIA):'
    foreach ($owner in $attribution.bytesByOwner.PSObject.Properties) {
        Write-Host ('  {0,-31} {1,12:N0} bytes' -f $owner.Name, $owner.Value)
    }
}

if ($JsonPath) {
    $report = [ordered]@{ schemaVersion = 1; binaries = $results; fbeAttribution = $attribution }
    $report | ConvertTo-Json -Depth 10 | Set-Content -LiteralPath (Resolve-ReportPath $JsonPath) -Encoding UTF8
}
if ($SummaryPath) {
    @(
        ''
        '### Release binary sizes'
        ''
        '| File | Bytes | Δ bytes | Δ % |'
        '| :--- | ---: | ---: | ---: |'
        foreach ($result in $results) {
            if (!$result.current -or $result.name -like '*.mui') { continue }
            $delta = if ($null -ne $result.deltaBytes) { '{0:+#,0;-#,0;0}' -f $result.deltaBytes } else { '—' }
            $percent = if ($null -ne $result.deltaPercent) { '{0:+0.00;-0.00;0.00}%' -f $result.deltaPercent } else { '—' }
            '| {0} | {1:N0} | {2} | {3} |' -f $result.name.Replace('\', '/'), $result.current.bytes, $delta, $percent
        }
    ) | Add-Content -LiteralPath (Resolve-ReportPath $SummaryPath) -Encoding UTF8
}
