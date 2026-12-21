#Requires -Version 7.0
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$BaselineExe,
    [Parameter(Mandatory)][string]$CandidateExe,
    [Parameter(Mandatory)][string]$ArtifactDirectory,
    [ValidateRange(1, 200)][int]$SizeMiB = 50,
    [ValidateSet('sparse','dense')][string[]]$Densities = @('sparse','dense'),
    [ValidateSet('baseline','off','on')][string[]]$Modes = @('baseline','off','on')
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
if (-not ('FbeHiddenWindowsDesktop' -as [type])) { Add-Type -Path (Join-Path $PSScriptRoot 'HiddenWindowsDesktop.cs') }
$directory = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($ArtifactDirectory)
$null = New-Item -ItemType Directory -Force $directory
$utf8 = [Text.UTF8Encoding]::new($false)
$names = 'FBE_NEXT_TEST_MODE', 'FBE_NEXT_TEST_SCENARIO'
$old = @{}
foreach ($name in $names) { $old[$name] = [Environment]::GetEnvironmentVariable($name) }
$header = '<?xml version="1.0" encoding="utf-8"?><FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0"><description><title-info><genre>prose</genre><author><nickname>Test</nickname></author><book-title>SHY benchmark</book-title><lang>ru</lang></title-info><document-info><author><nickname>Test</nickname></author><date>2026-12-21</date><id>shy-performance</id><version>1.0</version></document-info></description><body><section><p id="benchmark-first">пони' + [char]0xAD + 'манию</p>'
$tail = '</section></body></FictionBook>'
$normal = '<p>' + ('Ordinary repeated text in a paragraph. ' * 45) + '</p>'
$sparse = '<p>пони' + [char]0xAD + 'манию ' + ('Ordinary repeated text in a paragraph. ' * 45) + '</p>'
$dense = '<p>' + (('Repeated dis' + [char]0xAD + 'cretionary hy' + [char]0xAD + 'phen text. ') * 45) + '</p>'
$summary = [Collections.Generic.List[object]]::new()
$failures = [Collections.Generic.List[string]]::new()
try {
    $env:FBE_NEXT_TEST_MODE = '1'
    $env:FBE_NEXT_TEST_SCENARIO = 'soft-hyphens-benchmark'
    foreach ($density in $Densities) {
        $fixture = Join-Path $directory "$density-$SizeMiB.fb2"
        if (-not (Test-Path -LiteralPath $fixture)) {
            $writer = [IO.StreamWriter]::new($fixture, $false, $utf8)
            try {
                $bytes = $utf8.GetByteCount($header) + $utf8.GetByteCount($tail)
                $writer.Write($header)
                for ($index = 0; $bytes -lt $SizeMiB * 1MB; $index++) {
                    $paragraph = if ($density -eq 'dense') { $dense } elseif ($index % 32 -eq 0) { $sparse } else { $normal }
                    $writer.Write($paragraph)
                    $bytes += $utf8.GetByteCount($paragraph)
                }
                $writer.Write($tail)
            } finally { $writer.Dispose() }
        }
        foreach ($mode in $Modes) {
            $exe = if ($mode -eq 'baseline') { $BaselineExe } else { $CandidateExe }
            $exeHash = (Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash
            $isolation = New-IsolatedFbeRuntime -FbeExe $exe -Name "shy-$density-$mode"
            $desktop = $null; $passed = $false
            try {
                $desktop = [FbeHiddenWindowsDesktop]::new()
                $seed = New-IsolatedFbeSettingsSeed -Isolation $isolation -StartupScriptsDirectory (Join-Path $isolation.Root 'empty-scripts')
                $option = if ($mode -eq 'on') { 'true' } else { 'false' }
                $settings = [IO.File]::ReadAllText($seed).Replace('</Settings>', "<UseSpellChecker>false</UseSpellChecker><ShowSoftHyphens>$option</ShowSoftHyphens></Settings>")
                [IO.File]::WriteAllText($seed, $settings, $utf8)
                $report = Join-Path $directory "$density-$mode.tsv"
                $timer = [Diagnostics.Stopwatch]::StartNew()
                $process = $desktop.Start($isolation.Exe, $isolation.Runtime, @('--portable', '-b', $report, $fixture), $null)
                $code = Wait-IsolatedFbeProcess -Process $process -Isolation $isolation -Scenario "soft-hyphens-benchmark/$density/$mode" -Report $report -TimeoutSeconds 600
                $timer.Stop()
                $result = Get-Content -LiteralPath $report -Raw
                if ($code -ne 0 -or $result -notmatch '(?m)^result=PASS\r?$') { throw $result }
                $rows = @(Import-Csv -LiteralPath $report -Delimiter "`t" | Where-Object { $_.operation -in @('ready','scroll20','edit_undo5') })
                if ($rows.Count -ne 7) { throw "Expected seven samples in $report" }
                foreach ($row in $rows) {
                    $summary.Add([pscustomobject]@{Density=$density;Mode=$mode;Bytes=(Get-Item $fixture).Length;Operation=$row.operation;Milliseconds=$row.ms;PrivateBytes=$row.private_bytes;WorkingSet=$row.working_set;Gdi=$row.gdi;User=$row.user;WallSeconds=$timer.Elapsed.TotalSeconds;ExeSHA256=$exeHash})
                }
                $passed = $true
                Write-Host "PASS $density $mode $($timer.Elapsed.TotalSeconds)s"
            } catch {
                $failures.Add("$density/$mode`: $_")
                Write-Warning "$density/$mode failed: $_"
            } finally {
                if ($desktop) { $desktop.Dispose() }
                Complete-IsolatedFbeRuntime -Isolation $isolation -Passed $passed
                $summary | Export-Csv -LiteralPath (Join-Path $directory 'summary.csv')
            }
        }
    }
} finally { foreach ($name in $names) { [Environment]::SetEnvironmentVariable($name, $old[$name]) } }
if ($failures.Count) { throw ($failures -join "`n") }
