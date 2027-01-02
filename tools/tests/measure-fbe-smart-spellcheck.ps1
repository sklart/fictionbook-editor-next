[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$FbeExe,
    [ValidateSet(1, 10, 50, 100)][int[]]$SizeMiB = @(1, 10, 50, 100),
    [string]$ResultDirectory = (Join-Path $PSScriptRoot '../../out/tests/smart-spellcheck/performance'),
    [int]$TimeoutSeconds = 240
)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
$destination = New-Item -ItemType Directory -Force $ResultDirectory
$isolation = New-IsolatedFbeRuntime -FbeExe $FbeExe -Name 'smart-spellcheck-performance'
$passed = $false
$failures = [Collections.Generic.List[int]]::new()
$oldMode, $oldScenario = $env:FBE_NEXT_TEST_MODE, $env:FBE_NEXT_TEST_SCENARIO
$encoding = [Text.UTF8Encoding]::new($false)
$header = '<FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0"><description><title-info><genre>prose</genre><author><first-name>T</first-name><last-name>T</last-name></author><book-title>Proofreading performance</book-title><lang>ru</lang></title-info><document-info><author><first-name>T</first-name><last-name>T</last-name></author><date value="2000-01-01">2000-01-01</date><id>proofreading-performance</id><version>1.0</version></document-info></description><body><section>'
$footer = '</section></body></FictionBook>'
$paragraph = '<p>' + ('Это обычный абзац с текстом для проверки. Превет. Карова. Кнгиа. Книгa. 0блако. ' * 8) + '</p>'
$bytesPerParagraph = $encoding.GetByteCount($paragraph)
try {
    $env:FBE_NEXT_TEST_MODE = '1'
    $env:FBE_NEXT_TEST_SCENARIO = 'smart-spellcheck-performance'
    foreach ($size in $SizeMiB) {
        $fixture = Join-Path $isolation.Root "proofreading-$size.fb2"
        $writer = [IO.StreamWriter]::new($fixture, $false, $encoding)
        try {
            $writer.Write($header)
            $count = [Math]::Floor(($size * 1MB - $encoding.GetByteCount($header + $footer)) / $bytesPerParagraph)
            for ($i = 0; $i -lt $count; $i++) { $writer.Write($paragraph) }
            $writer.Write($footer)
        }
        finally { $writer.Dispose() }

        $report = Join-Path $isolation.Root "proofreading-$size.csv"
        $arguments = @('--portable', '-b', ('"' + $report + '"'), ('"' + $fixture + '"'))
        try {
            $process = Start-Process -FilePath $isolation.Exe -WorkingDirectory $isolation.Runtime -ArgumentList $arguments -WindowStyle Hidden -PassThru
            $exitCode = Wait-IsolatedFbeProcess -Process $process -Isolation $isolation -Scenario $env:FBE_NEXT_TEST_SCENARIO -Report $report -TimeoutSeconds $TimeoutSeconds
            if ($exitCode -ne 0) { throw "Editor exit code $exitCode." }
            $rows = @(Import-Csv -LiteralPath $report)
            if ($rows.Count -ne 9) { throw "Expected nine samples, received $($rows.Count)." }
            if (@($rows | Where-Object { [int]$_.hunspell_suggest -ne 0 }).Count) { throw 'Background highlighting called Hunspell_suggest.' }
            if (@($rows | Where-Object { [int]$_.trial -gt 0 -and [int]$_.styles_created -ne 0 }).Count) { throw 'Warm highlighting recreated an MSHTML render style at the same appearance.' }
            $rows | Select-Object @{n='fixture_bytes';e={(Get-Item -LiteralPath $fixture).Length}}, * |
                Export-Csv -NoTypeInformation -LiteralPath (Join-Path $destination.FullName "$size-MiB.csv")
        }
        catch {
            $failures.Add($size)
            Write-Warning "Measurement failed for $size MiB. $_"
        }
    }
    if ($failures.Count) { throw "Measurements failed for $($failures -join ', ') MiB." }
    $passed = $true
}
finally {
    $env:FBE_NEXT_TEST_MODE, $env:FBE_NEXT_TEST_SCENARIO = $oldMode, $oldScenario
    Complete-IsolatedFbeRuntime -Isolation $isolation -Passed $passed
}
