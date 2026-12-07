[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$InputPackage,
    [string]$ConvertExecutable
)

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
if (!$ConvertExecutable) { $ConvertExecutable = Join-Path $root 'out/Release/FBEConvertCLI.exe' }
$source = (Resolve-Path -LiteralPath $InputPackage).Path
$exe = (Resolve-Path -LiteralPath $ConvertExecutable).Path
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
$scratch = New-IsolatedFbeScratchDirectory -Name 'fb3-import-batch'
$passed = $false
try {
    $inputRoot = Join-Path $scratch.Root 'input'
    $nested = New-Item -ItemType Directory -Path (Join-Path $inputRoot 'Подкаталог') -Force
    $inputFile = Join-Path $inputRoot 'Книга.FB3'
    $nestedFile = Join-Path $nested.FullName 'Книга.fb3'
    Copy-Item -LiteralPath $source -Destination $inputFile
    Copy-Item -LiteralPath $source -Destination $nestedFile
    [IO.File]::WriteAllBytes((Join-Path $inputRoot 'bad.fb3'), [byte[]]@(0x50,0x4b,3,4))
    $original = (Get-FileHash -LiteralPath $inputFile).Hash
    $nestedHash = (Get-FileHash -LiteralPath $nestedFile).Hash
    $single = Join-Path $scratch.Root 'single'
    & $exe import $inputFile --output $single --no-report
    if ($LASTEXITCODE -notin 0,1 -or !(Test-Path -LiteralPath (Join-Path $single 'Книга.fb2'))) { throw 'Single-file batch import failed.' }
    $output = Join-Path $scratch.Root 'output'
    $report = Join-Path $scratch.Root 'report'
    & $exe import $inputRoot --output $output --recursive --preserve-tree --report "$report.json"
    if ($LASTEXITCODE -ne 2) { throw 'Mixed batch must return partial failure.' }
    $summary = Get-Content -LiteralPath "$report.json" -Raw -Encoding UTF8 | ConvertFrom-Json
    $converted = @($summary.jobs | Where-Object status -in 'success','warning')
    $failed = @($summary.jobs | Where-Object status -eq 'error')
    $warnings = @($summary.jobs | Where-Object status -eq 'warning')
    if ($converted.Count -ne 2 -or $failed.Count -ne 1 -or !$warnings.Count -or
        $failed[0].message -notlike '*Invalid FB3 package*') {
        throw 'Mixed conversion counts or diagnostics are incorrect.'
    }
    if ($failed[0].message -cnotmatch '(?m)^ERROR \[[^\]]+\] .+' -or
        !($warnings | Where-Object message -cmatch '(?m)^WARNING \[[^\]]+\] .+')) {
        throw 'The report lost the converter diagnostic codes or severity.'
    }
    & $exe import (Join-Path $inputRoot 'bad.fb3') --output $output --report "$report.csv"
    if ($LASTEXITCODE -ne 5) { throw 'Damaged FB3 must fail when exporting a CSV report.' }
    $csv = Import-Csv -LiteralPath "$report.csv" -Encoding utf8
    if ($csv.status -cne 'error' -or $csv.message -cnotmatch '(?m)^ERROR \[[^\]]+\] .+') {
        throw 'CSV report lost the FB3 error code.'
    }
    & $exe import $inputRoot --output $output --recursive --preserve-tree --overwrite --report "$report.html"
    if ($LASTEXITCODE -ne 2) { throw 'Mixed batch with an HTML report must return partial failure.' }
    $reportText = Get-Content -LiteralPath "$report.html" -Raw -Encoding UTF8
    if ($reportText -notmatch 'data-status="error"' -or $reportText -notmatch 'data-status="warning"' -or
        $reportText -notmatch 'Invalid FB3 package' -or $reportText -match '\b(?:ERROR|WARNING) \[') {
        throw 'HTML report must show readable diagnostics and classified rows without technical tags.'
    }
    if (Test-Path -LiteralPath (Join-Path $output 'bad.fb2')) {
        throw 'Invalid input produced an FB2 file.'
    }
    $rootBook = Join-Path $output 'Книга.fb2'
    $nestedBook = Join-Path $output 'Подкаталог/Книга.fb2'
    if ((Get-FileHash -LiteralPath $rootBook).Hash -ne (Get-FileHash -LiteralPath $nestedBook).Hash) {
        throw 'Matching source files produced different FB2 results.'
    }
    [IO.File]::WriteAllText($rootBook, 'KEEP THIS FILE')
    $report2 = Join-Path $scratch.Root 'rerun'
    & $exe import $inputRoot --output $output --report "$report2.json"
    if ($LASTEXITCODE -ne 5 -or [IO.File]::ReadAllText($rootBook) -ne 'KEEP THIS FILE') { throw 'Batch overwrote an existing destination or lost the invalid input.' }
    $rerun = Get-Content -LiteralPath "$report2.json" -Raw | ConvertFrom-Json
    if ($rerun.jobs.Count -ne 2 -or @($rerun.jobs | Where-Object status -eq 'error').Count -ne 1 -or
        @($rerun.jobs | Where-Object status -eq 'skipped').Count -ne 1) {
        throw 'Collision policy or non-recursive scope is incorrect.'
    }
    & $exe import $inputFile --output
    if ($LASTEXITCODE -ne 64) { throw 'Invalid batch arguments must return exit code 64.' }
    if ((Get-FileHash -LiteralPath $inputFile).Hash -ne $original -or (Get-FileHash -LiteralPath $nestedFile).Hash -ne $nestedHash -or
        @(Get-ChildItem -LiteralPath $output -Recurse -Force -Filter '*.tmp').Count) { throw 'Batch modified its input or leaked a temporary file.' }
    $passed = $true
    'FB3 batch import tests passed.'
} finally {
    Complete-IsolatedFbeRuntime -Isolation $scratch -Passed $passed -PreserveContents
}
