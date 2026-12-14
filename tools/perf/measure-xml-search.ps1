[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$BaselineExe,
    [string]$FbeExe = (Join-Path $PSScriptRoot '../../out/Release/FBE.exe'),
    [string]$EvidenceDirectory = (Join-Path $PSScriptRoot '../../build/xml-search-engine-2.0'),
    [int[]]$Sizes = @(100KB, 1MB, 5MB, 10MB, 25MB, 50MB),
    [ValidateRange(1,10)][int]$Starts = 3,
    [ValidateRange(1,10)][int]$FirstStart = 1,
    [ValidateSet('baseline','scintilla','pcre2')][string[]]$Modes = @('baseline','scintilla','pcre2'),
    [ValidateSet('Base64','Text')][string]$FixtureKind = 'Base64',
    [switch]$NoWrap,
    [switch]$MeasureEdits,
    [switch]$CaptureTrace
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '../tests/RuntimeTestIsolation.ps1')
if (-not ('FbeHiddenWindowsDesktop' -as [type])) { Add-Type -Path (Join-Path $PSScriptRoot '../tests/HiddenWindowsDesktop.cs') }
if (-not ('FbeXmlSearchWindows' -as [type])) { Add-Type -Path (Join-Path $PSScriptRoot 'XmlSearchBenchmarkWindows.cs') }
$evidence = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($EvidenceDirectory)
$null = New-Item -ItemType Directory -Force $evidence
$baseline = (Resolve-Path -LiteralPath $BaselineExe).Path
$candidate = (Resolve-Path -LiteralPath $FbeExe).Path
$desktop = [FbeHiddenWindowsDesktop]::new()
[ordered]@{
    baseline = (Get-FileHash $baseline).Hash
    candidate = (Get-FileHash $candidate).Hash
    windows = [Environment]::OSVersion.VersionString
    cpu = (Get-CimInstance Win32_Processor).Name
    starts = $Starts
    firstStart = $FirstStart
    modes = $Modes
    warmSamples = 5
    fixtureKind = $FixtureKind
    wrapsSource = !$NoWrap
    basis = 'Cross-process synchronous commands to real search dialogs. Cold means first search in process, not cold OS disk cache.'
} | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $evidence 'search-perf-environment.json') -Encoding utf8
$active = [FbeHiddenWindowsDesktop]::InputDesktopName()
$rows = [Collections.Generic.List[object]]::new()
function Send($window,$message,$word = 0,$long = 0) { [FbeXmlSearchWindows]::Send($window,$message,$word,$long) }
function WaitWindow($process,$class,$control = 0,$delay = 50) {
    $clock = [Diagnostics.Stopwatch]::StartNew()
    do {
        foreach ($candidateClass in $class) {
            $window = [FbeXmlSearchWindows]::Find($desktop.Name, $process.Id, $candidateClass, $control)
            if ($window -ne [IntPtr]::Zero) { return $window }
        }
        if ($process.HasExited) { throw "Editor exited ($($process.ExitCode))" }
        Start-Sleep -Milliseconds $delay
    } while ($clock.Elapsed.TotalSeconds -lt 180)
    throw "Window $class with control $control not found"
}
try {
    foreach ($bytes in $Sizes) {
      foreach ($start in $FirstStart..($FirstStart + $Starts - 1)) {
        foreach ($mode in $Modes) {
            $iso = New-IsolatedFbeRuntime -FbeExe $candidate -Name xml-search-perf
            $process = $null
            $passed = $false
            try {
                if ($mode -eq 'baseline') { Copy-Item -LiteralPath $baseline $iso.Exe -Force }
                $seed = New-IsolatedFbeSettingsSeed $iso -StartupScriptsDirectory (Join-Path $iso.Root empty-scripts)
                $wrap = (!$NoWrap).ToString().ToLowerInvariant()
                $settings = [IO.File]::ReadAllText($seed).Replace('</Settings>','<SearchOptions>12</SearchOptions><XmlSearchOptions>' + $(if($mode -eq 'pcre2') {'11'} else {'3'}) + "</XmlSearchOptions><XMLSrcWrap>$wrap</XMLSrcWrap></Settings>")
                [IO.File]::WriteAllText($seed,$settings,[Text.UTF8Encoding]::new($false))
                $fixture = Join-Path $iso.Root book.fb2
                $prefix = '<?xml version="1.0" encoding="utf-8"?><FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0"><description><title-info><genre>prose</genre><author><nickname>Fixture</nickname></author><book-title>XML search benchmark</book-title><lang>en</lang></title-info><document-info><id>xml-search-baseline</id><version>1.0</version></document-info></description><body><section>'
                $suffix = '</section></body></FictionBook>'
                if ($FixtureKind -eq 'Base64') {
                    $prefix += '<p>XML search fixture</p></section></body><binary id="fixture.png" content-type="image/png">'
                    $suffix = '</binary></FictionBook>'
                }
                $encoding = [Text.UTF8Encoding]::new($false)
                $writer = [IO.StreamWriter]::new($fixture, $false, $encoding)
                try {
                    $writer.Write($prefix)
                    $padding = $bytes - $prefix.Length - $suffix.Length
                    if ($FixtureKind -eq 'Base64') {
                        $padding -= $padding % 4
                        $block = 'A' * 65536
                        while ($padding -ge $block.Length) { $writer.Write($block); $padding -= $block.Length }
                        $writer.Write($block.Substring(0,$padding))
                    } else {
                        $block = '<p>' + ('Repeated synthetic text. ' * 128) + '</p>'
                        while ($padding -ge $block.Length) { $writer.Write($block); $padding -= $block.Length }
                        if ($padding -gt 7) { $writer.Write('<p>' + ('x' * ($padding - 7)) + '</p>') }
                    }
                    $writer.Write($suffix)
                } finally { $writer.Dispose() }
                $process = $desktop.Start($iso.Exe, $iso.Runtime, [string[]]@('--portable',$fixture), @{FBE_NEXT_TEST_MODE='1'; FBE_NEXT_TRACE='1'})
                $frame = WaitWindow $process FictionBookEditorFrame
                $null = Send $frame 273 127
                $source = WaitWindow $process Scintilla
                $length = Send $source 2006
                if ($length -lt $bytes - 32) { throw "Wrong source buffer $length for $bytes" }
                $null = Send $frame 273 0xE124
                $dialog = WaitWindow $process '#32770' 1017
                $field = [FbeXmlSearchWindows]::GetDlgItem($dialog,1017)
                if ($mode -ne 'baseline') {
                    $selector = [FbeXmlSearchWindows]::GetDlgItem($dialog,6623)
                    $expected = if ($mode -eq 'pcre2') { 2 } else { 3 }
                    if ($selector -eq [IntPtr]::Zero -or (Send $selector 0x147) -ne $expected) {
                        throw "Wrong XML search engine for $mode."
                    }
                }
                [FbeXmlSearchWindows]::SetText($field,'</FictionBook>')
                $process.Refresh()
                $privateBefore = $process.PrivateMemorySize64
                try {
                    for ($repeat=0; $repeat -lt 6; ++$repeat) {
                        $null = Send $source 2160
                        $timer = [Diagnostics.Stopwatch]::StartNew()
                        $null = Send $dialog 273 1104
                        $elapsed = $timer.Elapsed.TotalMilliseconds
                        $first = Send $source 2143
                        $last = Send $source 2145
                        if ($last - $first -ne 14 -or $length - $last -gt 3) { throw "Incorrect match at $first..$last of $length" }
                        $process.Refresh()
                        $rows.Add([pscustomobject]@{
                            bytes=$bytes; xmlBytes=$length; mode=$mode; start=$start; repeat=$repeat; operation='find_next'
                            milliseconds=[Math]::Round($elapsed,4); privateBefore=$privateBefore
                            privateBytes=$process.PrivateMemorySize64; peakWorkingSet=$process.PeakWorkingSet64
                        })
                    }
                    if ($mode -eq 'pcre2') {
                        for ($repeat=0; $repeat -lt 6; ++$repeat) {
                            $timer = [Diagnostics.Stopwatch]::StartNew()
                            $null = Send $dialog 273 1129
                            $elapsed = $timer.Elapsed.TotalMilliseconds
                            $pane = WaitWindow $process FBEFindResultsPane 1166
                            $results = [FbeXmlSearchWindows]::GetDlgItem($pane,1166)
                            if ((Send $results 0x1004) -ne 1) { throw 'Expected a single XML search result.' }
                            $process.Refresh()
                            $rows.Add([pscustomobject]@{
                                bytes=$bytes; xmlBytes=$length; mode=$mode; start=$start; repeat=$repeat; operation='find_all'
                                milliseconds=[Math]::Round($elapsed,4); privateBefore=$privateBefore
                                privateBytes=$process.PrivateMemorySize64; peakWorkingSet=$process.PeakWorkingSet64
                            })
                        }
                    }
                    if (!$MeasureEdits) {
                        Write-Host "$bytes $mode start=$start PASS"
                        $passed = $true
                        continue
                    }
                    $null = Send $dialog 16
                    $null = Send $frame 273 0xE129
                    $replace = WaitWindow $process '#32770' 1018
                    [FbeXmlSearchWindows]::SetText([FbeXmlSearchWindows]::GetDlgItem($replace,1017),'</FictionBook>')
                    [FbeXmlSearchWindows]::SetText([FbeXmlSearchWindows]::GetDlgItem($replace,1018),'</FictionBook >')
                    for ($repeat=0; $repeat -lt 6; ++$repeat) {
                        $timer = [Diagnostics.Stopwatch]::StartNew()
                        if ($mode -eq 'pcre2') {
                            $null = Send $replace 273 1005
                            $elapsed = $timer.Elapsed.TotalMilliseconds
                        } else {
                            if (![FbeXmlSearchWindows]::PostMessage($replace, 273, [IntPtr]1005, [IntPtr]::Zero)) {
                                throw 'Could not start Replace All.'
                            }
                            do {
                                $bytesAfter = Send $source 2006
                                if ($bytesAfter -ne $length) { break }
                                Start-Sleep -Milliseconds 1
                            } while ($timer.Elapsed.TotalSeconds -lt 30)
                            $elapsed = $timer.Elapsed.TotalMilliseconds
                            foreach ($messageClass in @('FBEThemedMessageDialog','#32770')) {
                                $completed = [FbeXmlSearchWindows]::Find($desktop.Name, $process.Id, $messageClass, 1)
                                if ($completed -ne [IntPtr]::Zero) {
                                    $null = Send $completed 273 1
                                    break
                                }
                            }
                        }
                        if ((Send $source 2006) -ne ($length + 1)) { throw 'Replace All did not change exactly one match.' }
                        $process.Refresh()
                        $rows.Add([pscustomobject]@{
                            bytes=$bytes; xmlBytes=$length; mode=$mode; start=$start; repeat=$repeat; operation='replace_all_ui'
                            milliseconds=[Math]::Round($elapsed,4); privateBefore=$privateBefore
                            privateBytes=$process.PrivateMemorySize64; peakWorkingSet=$process.PeakWorkingSet64
                        })
                        foreach ($command in @(@('undo',2176,$length),@('redo',2011,($length + 1)))) {
                            $timer = [Diagnostics.Stopwatch]::StartNew()
                            $null = Send $source $command[1]
                            $elapsed = $timer.Elapsed.TotalMilliseconds
                            if ((Send $source 2006) -ne $command[2]) { throw "Incorrect $($command[0]) result." }
                            $process.Refresh()
                            $rows.Add([pscustomobject]@{
                                bytes=$bytes; xmlBytes=$length; mode=$mode; start=$start; repeat=$repeat; operation=$command[0]
                                milliseconds=[Math]::Round($elapsed,4); privateBefore=$privateBefore
                                privateBytes=$process.PrivateMemorySize64; peakWorkingSet=$process.PeakWorkingSet64
                            })
                        }
                        $null = Send $source 2176
                    }
                    $null = Send $replace 16
                    $timer = [Diagnostics.Stopwatch]::StartNew()
                    $null = Send $frame 273 0xE102
                    $elapsed = $timer.Elapsed.TotalMilliseconds
                    if ([FbeXmlSearchWindows]::IsWindowVisible($source)) { throw 'Closing the book did not return to the empty editor.' }
                    $process.Refresh()
                    $rows.Add([pscustomobject]@{
                        bytes=$bytes; xmlBytes=$length; mode=$mode; start=$start; repeat=0; operation='document_close'
                        milliseconds=[Math]::Round($elapsed,4); privateBefore=$privateBefore
                        privateBytes=$process.PrivateMemorySize64; peakWorkingSet=$process.PeakWorkingSet64
                    })
                    Write-Host "$bytes $mode start=$start PASS"
                    $passed = $true
                } finally { $rows | Export-Csv (Join-Path $evidence search-perf.csv) }
            } catch {
                Write-Warning "$bytes $mode start=$start failed: $($_.Exception.Message)"
                throw
            } finally {
                if ($process -and !$process.HasExited) {
                    if ($passed) { $null = Send $frame 16 }
                    if (!$process.WaitForExit(3000)) { $process.Kill(); $process.WaitForExit() }
                }
                if ($CaptureTrace) {
                    $trace = Get-ChildItem -LiteralPath $iso.DataPath -Recurse -File -Filter 'fbe-trace-*.log' -ErrorAction SilentlyContinue |
                        Select-Object -First 1
                    if ($trace) {
                        Get-Content -LiteralPath $trace.FullName | Select-String 'category=xml-search;' |
                            ForEach-Object Line | Set-Content -LiteralPath (Join-Path $evidence "$bytes-$mode-$start-trace.txt") -Encoding utf8
                    }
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
