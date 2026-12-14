[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$FbeExe,
    [string]$EvidenceDirectory = (Join-Path $PSScriptRoot '../../out/xml-search-engine-2.0/count-comparison'),
    [ValidateRange(1,5)][int]$Pairs = 2,
    [ValidateSet('ordinary','dense','text-10-mib','attachment-50-mib')]
    [string[]]$FixtureNames = @('ordinary','dense','text-10-mib','attachment-50-mib')
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '../tests/RuntimeTestIsolation.ps1')
if (-not ('FbeHiddenWindowsDesktop' -as [type])) { Add-Type -Path (Join-Path $PSScriptRoot '../tests/HiddenWindowsDesktop.cs') }
if (-not ('FbeXmlSearchWindows' -as [type])) { Add-Type -Path (Join-Path $PSScriptRoot 'XmlSearchBenchmarkWindows.cs') }

$exe = (Resolve-Path -LiteralPath $FbeExe).Path
$output = (New-Item -ItemType Directory -Force $EvidenceDirectory).FullName
$desktop = [FbeHiddenWindowsDesktop]::new()
$active = [FbeHiddenWindowsDesktop]::InputDesktopName()
$results = [Collections.Generic.List[object]]::new()
$fixtures = @(
    @{Name='ordinary'; Bytes=128KB; Hits=1; Binary=$false},
    @{Name='dense'; Bytes=1MB; Hits=20005; Binary=$false},
    @{Name='text-10-mib'; Bytes=10MB; Hits=1; Binary=$false},
    @{Name='attachment-50-mib'; Bytes=50MB; Hits=1; Binary=$true}
)
[ordered]@{
    exeSha256=(Get-FileHash $exe).Hash
    windows=[Environment]::OSVersion.VersionString
    cpu=(Get-CimInstance Win32_Processor).Name
    pairs=$Pairs
    sourceWrap=$false
} | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $output 'environment.json') -Encoding utf8

function Send($window, $message, $word = 0, $long = 0) {
    [FbeXmlSearchWindows]::Send($window, $message, $word, $long)
}

function Wait-Window($process, $class, $control = 0) {
    $clock = [Diagnostics.Stopwatch]::StartNew()
    do {
        $window = [FbeXmlSearchWindows]::Find($desktop.Name, $process.Id, $class, $control)
        if ($window -ne [IntPtr]::Zero) { return $window }
        if ($process.HasExited) { throw "Editor exited ($($process.ExitCode))." }
        Start-Sleep -Milliseconds 40
    } while ($clock.Elapsed.TotalSeconds -lt 90)
    throw "Window $class with control $control did not appear."
}

function Set-Query($dialog, [string]$value) {
    $field = [FbeXmlSearchWindows]::GetDlgItem($dialog,1017)
    [FbeXmlSearchWindows]::SetText($field,$value)
    $null = Send $dialog 273 ((5 -shl 16) -bor 1017) $field.ToInt64()
}

function Write-Fixture($path, $spec) {
    $prefix = '<?xml version="1.0" encoding="utf-8"?><FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0"><description><title-info><genre>prose</genre><author><nickname>Fixture</nickname></author><book-title>XML counter benchmark</book-title><lang>en</lang></title-info><document-info><id>counter-benchmark</id><version>1.0</version></document-info></description><body><section>'
    $suffix = '</section></body></FictionBook>'
    $writer = [IO.StreamWriter]::new($path, $false, [Text.UTF8Encoding]::new($false))
    try {
        $writer.Write($prefix)
        $remaining = $spec.Bytes - $prefix.Length - $suffix.Length
        $hitBlock = "<p>$('needle ' * 128)</p>"
        $denseBlocks = [int][Math]::Floor($spec.Hits / 128)
        for ($i=0; $i -lt $denseBlocks; ++$i) { $writer.Write($hitBlock); $remaining -= $hitBlock.Length }
        $lastHits = "<p>$('needle ' * ($spec.Hits % 128))</p>"
        $writer.Write($lastHits)
        $remaining -= $lastHits.Length
        if ($spec.Binary) {
            $open = '</section></body><binary id="fixture.png" content-type="image/png">'
            $suffix = '</binary></FictionBook>'
            $writer.Write($open)
            $remaining = $spec.Bytes - $prefix.Length - $lastHits.Length - $open.Length - $suffix.Length
            $remaining -= $remaining % 4
            $block = 'A' * 65536
        } else {
            $block = "<p>$('A searchable paragraph without a match. ' * 75)</p>"
        }
        while ($remaining -ge $block.Length) { $writer.Write($block); $remaining -= $block.Length }
        if ($spec.Binary) { $writer.Write($block.Substring(0,$remaining)) }
        elseif ($remaining -gt 7) { $writer.Write("<p>$('x' * ($remaining - 7))</p>") }
        $writer.Write($suffix)
    } finally { $writer.Dispose() }
}

try {
    foreach ($fixture in $fixtures | Where-Object Name -in $FixtureNames) {
        foreach ($pair in 1..$Pairs) {
            $order = if ($pair % 2) { 'on','off' } else { 'off','on' }
            foreach ($state in $order) {
                $iso = New-IsolatedFbeRuntime -FbeExe $exe -Name 'xml-count-perf' -AbandonedRuntimeSweepDone
                $process = $null
                $passed = $false
                try {
                    $seed = New-IsolatedFbeSettingsSeed $iso -StartupScriptsDirectory (Join-Path $iso.Root 'empty-scripts')
                    $settings = [IO.File]::ReadAllText($seed).Replace('</Settings>','<XmlSearchOptions>11</XmlSearchOptions><XMLSrcWrap>false</XMLSrcWrap></Settings>')
                    [IO.File]::WriteAllText($seed, $settings, [Text.UTF8Encoding]::new($false))
                    $book = Join-Path $iso.Root 'fixture.fb2'
                    Write-Fixture $book $fixture
                    $environment = @{FBE_NEXT_TEST_MODE='1'; FBE_NEXT_UI_LOCALE='en-US'}
                    if ($state -eq 'off') { $environment.FBE_NEXT_TEST_SCENARIO = 'xml-search-count-disabled' }
                    $process = $desktop.Start($iso.Exe,$iso.Runtime,[string[]]@('--portable',$book),$environment)
                    $frame = Wait-Window $process FictionBookEditorFrame
                    $null = Send $frame 273 127
                    $source = Wait-Window $process Scintilla
                    $null = Send $frame 273 0xE124
                    $dialog = Wait-Window $process '#32770' 1017
                    $status = [FbeXmlSearchWindows]::GetDlgItem($dialog,1128)
                    $process.Refresh()
                    $privateBefore = $process.PrivateMemorySize64
                    $length = Send $source 2006
                    $countTimer = [Diagnostics.Stopwatch]::StartNew()
                    Set-Query $dialog 'needle'
                    $findTimes = @(foreach ($repeat in 0..5) {
                        $null = Send $source 2160
                        $timer = [Diagnostics.Stopwatch]::StartNew()
                        $null = Send $dialog 273 1104
                        $ms = $timer.Elapsed.TotalMilliseconds
                        if ((Send $source 2145) - (Send $source 2143) -ne 6) { throw 'Incorrect search hit.' }
                        [Math]::Round($ms, 3)
                        if ($repeat -lt 5) { Start-Sleep -Milliseconds 35 }
                    })
                    $ready = $null
                    $pings = [Collections.Generic.List[double]]::new()
                    do {
                        $ping = [Diagnostics.Stopwatch]::StartNew()
                        $null = Send $frame 0
                        $pings.Add($ping.Elapsed.TotalMilliseconds)
                        $caption = [FbeXmlSearchWindows]::ReadText($status)
                        if ($caption -eq "1/$($fixture.Hits)" -and $null -eq $ready) {
                            $ready = $countTimer.Elapsed.TotalMilliseconds
                        }
                        if ($countTimer.Elapsed.TotalSeconds -gt 12) { throw "Counter did not finish: $caption" }
                        Start-Sleep -Milliseconds 12
                    } while ($countTimer.ElapsedMilliseconds -lt 450 -or ($state -eq 'on' -and $null -eq $ready))
                    if ($state -eq 'off' -and $null -ne $ready) { throw 'The benchmark-only switch did not disable counting.' }
                    $process.Refresh()
                    $privateAfter = $process.PrivateMemorySize64
                    $peak = $process.PeakWorkingSet64

                    # The lookahead forces work after debounce. Sample the
                    # pending status before issuing File/Close.
                    Set-Query $dialog '(*NO_START_OPT)(?=A{512})Z'
                    $clock = [Diagnostics.Stopwatch]::StartNew()
                    if ($state -eq 'on') {
                        do {
                            $caption = [FbeXmlSearchWindows]::ReadText($status)
                            if ($caption -match '^[Cc]ounting|^Подсчёт') { break }
                            if ($clock.Elapsed.TotalSeconds -gt 4) { throw "Pending count did not appear: $caption" }
                            Start-Sleep -Milliseconds 5
                        } while ($true)
                    } else { Start-Sleep -Milliseconds 190 }
                    $close = [Diagnostics.Stopwatch]::StartNew()
                    $null = Send $frame 273 0xE102
                    $closeMs = $close.Elapsed.TotalMilliseconds
                    if ([FbeXmlSearchWindows]::Find($desktop.Name,$process.Id,'#32770',1017) -ne [IntPtr]::Zero) {
                        throw 'XML search dialog survived File/Close.'
                    }
                    $results.Add([pscustomobject]@{
                        fixture=$fixture.Name; xmlBytes=$length; matches=$fixture.Hits; pair=$pair; counter=$state
                        firstMs=$findTimes[0]; repeatsMs=$findTimes[1..5] -join ';'
                        countReadyMs=$ready; maxUiPingMs=($pings | Measure-Object -Maximum).Maximum
                        privateBefore=$privateBefore; privateAfter=$privateAfter; peakWorkingSet=$peak
                        closePendingMs=$closeMs
                    })
                    $results | Export-Csv -LiteralPath (Join-Path $output 'comparison.csv')
                    $passed = $true
                    Write-Host "$($fixture.Name) pair=$pair counter=$state PASS"
                } finally {
                    if ($process -and !$process.HasExited) {
                        if ($passed) { $null = Send $frame 16 }
                        if (!$process.WaitForExit(3000)) { $process.Kill(); $process.WaitForExit() }
                    }
                    Complete-IsolatedFbeRuntime -Isolation $iso -Passed $passed
                }
            }
        }
    }
} finally {
    $desktop.Dispose()
    if ([FbeHiddenWindowsDesktop]::InputDesktopName() -ne $active) { throw 'Input desktop changed.' }
}
