[CmdletBinding()]
param(
    [string]$FbeExe = (Join-Path $PSScriptRoot '../../out/Release/FBE.exe'),
    [string]$EvidenceDirectory = (Join-Path $PSScriptRoot '../../out/xml-search-engine-2.0/stabilization-density'),
    [int[]]$MatchCounts = @(100, 1000, 10000, 20000, 100000),
    [ValidateSet('text','extended','pcre2','scintilla')][string[]]$Modes = @('text','extended','pcre2','scintilla'),
    [ValidateRange(1,5)][int]$Starts = 1,
    [ValidateRange(1,3)][int]$EditCycles = 3,
    [switch]$CaptureTrace
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '../tests/RuntimeTestIsolation.ps1')
if (-not ('FbeHiddenWindowsDesktop' -as [type])) { Add-Type -Path (Join-Path $PSScriptRoot '../tests/HiddenWindowsDesktop.cs') }
if (-not ('FbeXmlSearchWindows' -as [type])) { Add-Type -Path (Join-Path $PSScriptRoot 'XmlSearchBenchmarkWindows.cs') }
$exe = (Resolve-Path -LiteralPath $FbeExe).Path
$out = (New-Item -ItemType Directory -Force $EvidenceDirectory).FullName
$desktop = [FbeHiddenWindowsDesktop]::new()
$active = [FbeHiddenWindowsDesktop]::InputDesktopName()
$rows = [Collections.Generic.List[object]]::new()
$modeIndex = @{ text = 0; extended = 1; pcre2 = 2; scintilla = 3 }
$bits = @{ text = 1; extended = 5; pcre2 = 11; scintilla = 3 }
$find = 'density_needle'
$replacement = 'applied'
$prefix = '<?xml version="1.0" encoding="utf-8"?><FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0"><description><title-info><genre>prose</genre><author><nickname>Fixture</nickname></author><book-title>XML density benchmark</book-title><lang>en</lang></title-info><document-info><id>xml-density</id><version>1.0</version></document-info></description><body><section>'
$encoding = [Text.UTF8Encoding]::new($false)
[ordered]@{
    exeHash = (Get-FileHash $exe).Hash
    windows = [Environment]::OSVersion.VersionString
    cpu = (Get-CimInstance Win32_Processor).Name
    starts = $Starts
    sourceWrap = $false
    warmFindRepeats = 5
    editRepeats = $EditCycles
} | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $out 'environment.json') -Encoding utf8
function Send($window,$message,$word = 0,$long = 0) { [FbeXmlSearchWindows]::Send($window,$message,$word,$long) }
function WaitWindow($process,$classes,$control = 0) {
    $clock = [Diagnostics.Stopwatch]::StartNew()
    do {
        foreach ($class in $classes) {
            $window = [FbeXmlSearchWindows]::Find($desktop.Name,$process.Id,$class,$control)
            if ($window -ne [IntPtr]::Zero) { return $window }
        }
        if ($process.HasExited) { throw "Editor exited ($($process.ExitCode))." }
        Start-Sleep -Milliseconds 40
    } while ($clock.Elapsed.TotalSeconds -lt 60)
    throw "Window $classes with control $control not found."
}
function Record($case, $operation, $repeat, $milliseconds) {
    $case.Process.Refresh()
    $rows.Add([pscustomobject]@{
        matches = $case.Matches; mode = $case.Mode; start = $case.Start; operation = $operation; repeat = $repeat
        milliseconds = [Math]::Round($milliseconds,4)
        privateBytes = $case.Process.PrivateMemorySize64; peakWorkingSet = $case.Process.PeakWorkingSet64
    })
}
function PutQuery($dialog, [string]$text) {
    $field = [FbeXmlSearchWindows]::GetDlgItem($dialog,1017)
    [FbeXmlSearchWindows]::SetText($field,$text)
    $null = Send $dialog 273 ((5 -shl 16) -bor 1017) $field.ToInt64()
}
function MeasureCase($process, $matches, $mode, $start) {
    $case = @{ Process=$process; Matches=$matches; Mode=$mode; Start=$start }
    $frame = WaitWindow $process FictionBookEditorFrame
    $null = Send $frame 273 127
    $source = WaitWindow $process Scintilla
    $length = Send $source 2006
    $changedLength = $length + $matches * ($replacement.Length - $find.Length)
    $null = Send $frame 273 0xE124
    $dialog = WaitWindow $process '#32770' 1017
    $picker = [FbeXmlSearchWindows]::GetDlgItem($dialog,6623)
    if ((Send $picker 0x147) -ne $modeIndex[$mode]) { throw "Incorrect search mode $mode" }
    $null = Send $source 2160
    $countTimer = [Diagnostics.Stopwatch]::StartNew()
    PutQuery $dialog $find
    $timer = [Diagnostics.Stopwatch]::StartNew()
    $null = Send $dialog 273 1104
    $first = $timer.Elapsed.TotalMilliseconds
    if ((Send $source 2145) - (Send $source 2143) -ne $find.Length) { throw 'Incorrect first match.' }
    Record $case find_first 0 $first
    $status = [FbeXmlSearchWindows]::GetDlgItem($dialog,1128)
    while ([FbeXmlSearchWindows]::ReadText($status) -ne "1/$matches") {
        if ($countTimer.Elapsed.TotalSeconds -gt 30) { throw 'The automatic total was not published.' }
        Start-Sleep -Milliseconds 10
    }
    Record $case count_ready 0 $countTimer.Elapsed.TotalMilliseconds
    for ($i=1; $i -le 5; ++$i) {
        $timer.Restart()
        $null = Send $dialog 273 1104
        $elapsed = $timer.Elapsed.TotalMilliseconds
        if ((Send $source 2145) - (Send $source 2143) -ne $find.Length) { throw 'Incorrect consecutive match.' }
        Record $case find_next $i $elapsed
    }
    $timer.Restart()
    $null = Send $dialog 273 1129
    $elapsed = $timer.Elapsed.TotalMilliseconds
    $pane = WaitWindow $process FBEFindResultsPane 1166
    $list = [FbeXmlSearchWindows]::GetDlgItem($pane,1166)
    if ((Send $list 0x1004) -ne [Math]::Min(20000,$matches)) { throw 'Incorrect number of panel rows.' }
    if ($matches -gt 20000 -and [FbeXmlSearchWindows]::ReadText($status) -notmatch "\b$matches\b") { throw 'The panel cap masked the total.' }
    Record $case find_all 0 $elapsed
    $null = Send $dialog 16
    $null = Send $frame 273 0xE129
    $dialog = WaitWindow $process '#32770' 1018
    PutQuery $dialog $find
    [FbeXmlSearchWindows]::SetText([FbeXmlSearchWindows]::GetDlgItem($dialog,1018),$replacement)
    for ($i=0; $i -lt $EditCycles; ++$i) {
        $timer.Restart()
        if ($mode -eq 'scintilla') {
            if (![FbeXmlSearchWindows]::PostMessage($dialog,273,[IntPtr]1005,[IntPtr]::Zero)) { throw 'Could not start Replace All.' }
            while ((Send $source 2006) -ne $changedLength) {
                if ($timer.Elapsed.TotalSeconds -gt 60) { throw 'Replace All did not finish.' }
                Start-Sleep -Milliseconds 5
            }
            $elapsed = $timer.Elapsed.TotalMilliseconds
            foreach ($class in @('FBEThemedMessageDialog','#32770')) {
                $notice = [FbeXmlSearchWindows]::Find($desktop.Name,$process.Id,$class,1)
                if ($notice -ne [IntPtr]::Zero) { $null = Send $notice 273 1; break }
            }
        } else {
            $null = Send $dialog 273 1005
            $elapsed = $timer.Elapsed.TotalMilliseconds
        }
        if ((Send $source 2006) -ne $changedLength) { throw 'Replace All did not replace every match.' }
        Record $case replace_all $i $elapsed
        foreach ($action in @(@('undo',2176,$length),@('redo',2011,$changedLength))) {
            $timer.Restart()
            $null = Send $source $action[1]
            $elapsed = $timer.Elapsed.TotalMilliseconds
            if ((Send $source 2006) -ne $action[2]) { throw "Incorrect $($action[0])." }
            Record $case $action[0] $i $elapsed
        }
        $null = Send $source 2176
    }
    $null = Send $dialog 16
    $null = Send $frame 16
    if (!$process.WaitForExit(5000)) { throw 'Editor did not exit after Undo.' }
}
try {
    foreach ($matches in $MatchCounts) {
        foreach ($start in 1..$Starts) {
            foreach ($mode in $Modes) {
                $iso = New-IsolatedFbeRuntime -FbeExe $exe -Name xml-density -AbandonedRuntimeSweepDone
                $process = $null
                $passed = $false
                try {
                    $seed = New-IsolatedFbeSettingsSeed $iso -StartupScriptsDirectory (Join-Path $iso.Root 'empty-scripts')
                    $settings = [IO.File]::ReadAllText($seed).Replace('</Settings>',"<XmlSearchOptions>$($bits[$mode])</XmlSearchOptions><XMLSrcWrap>false</XMLSrcWrap></Settings>")
                    [IO.File]::WriteAllText($seed,$settings,$encoding)
                    $book = Join-Path $iso.Root book.fb2
                    $paragraph = '<p>' + ("$find " * 64) + '</p>'
                    $xml = $prefix + ($paragraph * [int][Math]::Floor($matches / 64)) + '<p>' + ("$find " * ($matches % 64)) + '</p></section></body></FictionBook>'
                    [IO.File]::WriteAllText($book,$xml,$encoding)
                    $options = @{FBE_NEXT_TEST_MODE='1'}
                    if ($CaptureTrace) { $options.FBE_NEXT_TRACE = '1' }
                    $process = $desktop.Start($iso.Exe,$iso.Runtime,[string[]]@('--portable',$book),$options)
                    MeasureCase $process $matches $mode $start
                    if ($CaptureTrace) {
                        Get-ChildItem -LiteralPath $iso.DataPath -Recurse -Filter '*.log' |
                            Select-String -Pattern 'code=XS35[0-8]' | Select-Object -ExpandProperty Line |
                            Set-Content -LiteralPath (Join-Path $out "$matches-$mode-$start-replace-trace.txt")
                    }
                    $passed = $true
                    Write-Host "$matches $mode start=$start PASS"
                } catch {
                    Write-Warning "$matches $mode start=$start failed: $($_.Exception.Message)"
                    throw
                } finally {
                    if ($process -and !$process.HasExited) { $process.Kill(); $process.WaitForExit() }
                    $rows | Export-Csv -LiteralPath (Join-Path $out 'measurements.csv')
                    Complete-IsolatedFbeRuntime -Isolation $iso -Passed $passed
                }
            }
        }
    }
} finally {
    $desktop.Dispose()
    if ([FbeHiddenWindowsDesktop]::InputDesktopName() -ne $active) { throw 'Input desktop changed.' }
}
