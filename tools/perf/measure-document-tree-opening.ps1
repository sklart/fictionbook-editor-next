<#
.SYNOPSIS
Measures paired Win32 FBE builds carrying the document-tree-opening-metrics runtime probe.
.DESCRIPTION
For a pre-feature baseline, use the same probe with GetDocumentStructure(view)
and the legacy WM_CHAR '*' expansion. Both builds use the same runtime payload.
Sample 0 warms the file cache and is excluded from reported medians.
#>
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$BaselineExe,
    [Parameter(Mandatory)][string]$CandidateExe,
    [string]$RuntimeExe = (Join-Path $PSScriptRoot '../../out/Release/FBE.exe'),
    [string]$OutputDirectory = (Join-Path $PSScriptRoot '../../out/document-tree-opening/comparison'),
    [ValidateSet(1, 5, 10)][int[]]$SizesMiB = @(1, 5, 10),
    [ValidateRange(1, 10)][int]$Samples = 3
)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '../tests/RuntimeTestIsolation.ps1')
$builds = @{
    baseline = (Resolve-Path -LiteralPath $BaselineExe).Path
    candidate = (Resolve-Path -LiteralPath $CandidateExe).Path
}
New-Item -ItemType Directory -Force -Path $OutputDirectory | Out-Null
$OutputDirectory = (Resolve-Path -LiteralPath $OutputDirectory).Path
$rows = [Collections.Generic.List[object]]::new()
$environment = @{}
foreach ($name in 'FBE_NEXT_TEST_MODE', 'FBE_NEXT_TEST_SCENARIO', 'FBE_NEXT_TEST_SETTINGS_DIRECTORY', 'FBE_NEXT_TRACE') {
    $environment[$name] = [Environment]::GetEnvironmentVariable($name, 'Process')
}

$iso = New-IsolatedFbeRuntime -FbeExe $RuntimeExe -Name 'tree-comparison'
$passed = $false
try {
    $env:FBE_NEXT_TEST_MODE = '1'
    $env:FBE_NEXT_TEST_SCENARIO = 'document-tree-opening-metrics'
    $env:FBE_NEXT_TEST_SETTINGS_DIRECTORY = $null
    $env:FBE_NEXT_TRACE = '0'
    $settings = New-IsolatedFbeSettingsSeed -Isolation $iso -StartupScriptsDirectory (Join-Path $iso.Root 'probe-scripts')
    $seed = [IO.File]::ReadAllText($settings).Replace('</Settings>',
        '<ViewDocumentTree>true</ViewDocumentTree><UseSpellChecker>false</UseSpellChecker></Settings>')

    $header = '<?xml version="1.0" encoding="utf-8"?><FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0"><description><title-info><genre>prose</genre><author><nickname>Test</nickname></author><book-title>Tree benchmark</book-title><lang>en</lang></title-info><document-info><author><nickname>Test</nickname></author><program-used>FBE test</program-used><date value="2026-12-03">2026-12-03</date><id>tree-benchmark</id><version>1.0</version></document-info></description><body>'
    $footer = '</body></FictionBook>'
    $paragraph = '<p>' + ('A paragraph of ordinary text. ' * 35) + '</p>'
    $chapter = '<section id="chapter-NNNN"><title><p>Chapter NNNN</p></title>' +
        '<section id="branch-NNNN"><title><p>Branch</p></title><section id="leaf-NNNN">' +
        ($paragraph * 10) + '</section></section></section>'
    $sha = [Security.Cryptography.SHA256]::Create()
    foreach ($size in $SizesMiB) {
        $fixture = Join-Path $OutputDirectory "$size-MiB.fb2"
        $available = $size * 1MB - $header.Length - $footer.Length
        $count = [int][Math]::Floor($available / $chapter.Length)
        $padding = ' ' * ($available - $count * $chapter.Length)
        $chapters = for ($index = 1; $index -le $count; ++$index) {
            $chapter.Replace('NNNN', $index.ToString('D4'))
        }
        [IO.File]::WriteAllText($fixture, $header + ($chapters -join '') + $padding + $footer)
        $expectedHash = $null
        for ($sample = 0; $sample -le $Samples; ++$sample) {
            $order = if ($sample % 2 -eq 0) { 'baseline', 'candidate' } else { 'candidate', 'baseline' }
            foreach ($build in $order) {
                Copy-Item -LiteralPath $builds[$build] -Destination $iso.Exe -Force
                [IO.File]::WriteAllText($settings, $seed)
                $report = Join-Path $OutputDirectory "$size-$sample-$build.log"
                Set-IsolatedRuntimeStage $iso "$size MiB / sample $sample / $build"
                $start = @{
                    FilePath = $iso.Exe; WorkingDirectory = $iso.Root; WindowStyle = 'Hidden'; PassThru = $true
                    ArgumentList = @('--portable', '-b', ('"' + $report + '"'), ('"' + $fixture + '"'))
                }
                $process = Start-Process @start
                $wait = @{
                    Process = $process; Isolation = $iso; Scenario = $env:FBE_NEXT_TEST_SCENARIO
                    Report = $report; TimeoutSeconds = 90
                }
                $exitCode = Wait-IsolatedFbeProcess @wait
                if (!(Test-Path -LiteralPath $report -PathType Leaf)) { throw "Missing tree report $report (exit $exitCode)" }
                $lines = @(Get-Content -LiteralPath $report -Encoding UTF8)
                if ($exitCode -ne 0 -or $lines[-1] -ne 'result=pass') {
                    throw "Tree comparison failed. See $report"
                }
                $shape = @($lines | Where-Object { $_.StartsWith('node=') })
                $fields = ConvertFrom-StringData -StringData ($lines[0..3] -join [Environment]::NewLine)
                if (!$shape.Count -or $shape.Count -ne [int]$fields.nodes) { throw "Incomplete tree in $report" }
                $hash = [BitConverter]::ToString($sha.ComputeHash([Text.Encoding]::UTF8.GetBytes($shape -join [char]10))).Replace('-', '')
                if (!$expectedHash) { $expectedHash = $hash }
                if ($hash -ne $expectedHash) { throw "Tree composition or hierarchy changed. See $report" }
                $rows.Add([pscustomobject]@{
                    MiB = $size; Sample = $sample; Build = $build; Nodes = $shape.Count
                    OpenUs = [long]$fields.open_us; BuildUs = [long]$fields.build_us; ExpandUs = [long]$fields.expand_us
                    TreeSha256 = $hash
                })
                $rows | Export-Csv -NoTypeInformation -LiteralPath (Join-Path $OutputDirectory 'samples.csv')
                Write-Host "$build $size MiB sample $sample, $($shape.Count) nodes"
            }
        }
    }
    $passed = $true
} finally {
    if ($sha) { $sha.Dispose() }
    foreach ($entry in $environment.GetEnumerator()) {
        [Environment]::SetEnvironmentVariable($entry.Key, $entry.Value, 'Process')
    }
    Complete-IsolatedFbeRuntime -Isolation $iso -Passed $passed
}
