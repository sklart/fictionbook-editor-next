[CmdletBinding()]
param([string]$FbeExe = (Join-Path $PSScriptRoot '../../out/Release/FBE.exe'), [string]$ReportPath)
$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
. (Join-Path $repo 'tools/tests/RuntimeTestIsolation.ps1')
. (Join-Path $PSScriptRoot 'RuntimeReportChecks.ps1')
. (Join-Path $PSScriptRoot '../build/PeBinaryMetrics.ps1')
Add-Type -Path (Join-Path $repo 'tools/tests/HiddenWindowsDesktop.cs')
Add-Type -Path (Join-Path $repo 'tools/perf/XmlSearchBenchmarkWindows.cs')
$exe = (Resolve-Path -LiteralPath $FbeExe).Path
$iso = New-IsolatedFbeRuntime -FbeExe $exe -Name 'xml-auto-count'
$desktop = [FbeHiddenWindowsDesktop]::new()
$active = [FbeHiddenWindowsDesktop]::InputDesktopName()
$passed = $false
$p = $null
$identity=[ordered]@{runId=[guid]::NewGuid().ToString('N'); sourceSha=$env:GITHUB_SHA; machine=$null; executableSha256=$null; fixtureSha256=$null; startedUtc=[DateTime]::UtcNow.ToString('o'); exitCodes=@(); status='RUNNING'; ids=@()}
$checks = [Collections.Generic.List[string]]::new()
function Write-CountCheck([string]$Id) {
    $result = "$Id=PASS"
    $checks.Add($result)
    Write-Output $result
}
function Send($window, $message, $word = 0, $long = 0) {
    [FbeXmlSearchWindows]::Send($window, $message, $word, $long)
}
function WaitWindow($class, $control = 0) {
    $clock = [Diagnostics.Stopwatch]::StartNew()
    do {
        $window = [FbeXmlSearchWindows]::Find($desktop.Name, $p.Id, $class, $control)
        if ($window -ne [IntPtr]::Zero) { return $window }
        if ($p.HasExited) { throw "Editor exited ($($p.ExitCode))." }
        Start-Sleep -Milliseconds 50
    } while ($clock.Elapsed.TotalSeconds -lt 30)
    throw "Window $class with control $control not found."
}
function StartEditor() {
    $desktop.Start($iso.Exe, $iso.Runtime, [string[]]@('--portable', $fixture), @{FBE_NEXT_TEST_MODE='1'; FBE_NEXT_TRACE='1'})
}
function WaitStatus($dialog, [string]$expected) {
    $clock = [Diagnostics.Stopwatch]::StartNew()
    $control = [FbeXmlSearchWindows]::GetDlgItem($dialog,1128)
    $text = [Runtime.InteropServices.Marshal]::AllocHGlobal(512)
    try {
        do {
            $count = Send $control 13 256 $text.ToInt64()
            $caption = [Runtime.InteropServices.Marshal]::PtrToStringUni($text,[int]$count)
            if ($caption -eq $expected) { return }
            Start-Sleep -Milliseconds 40
        } while ($clock.Elapsed.TotalSeconds -lt 12)
        throw "Expected status '$expected', got '$caption'."
    } finally { [Runtime.InteropServices.Marshal]::FreeHGlobal($text) }
}
try {
    $identity.machine=(Get-FbePeMetrics -Path $iso.Exe).machine
    $identity.executableSha256=(Get-FileHash -LiteralPath $iso.Exe).Hash
    if ($identity.executableSha256 -ine (Get-FileHash -LiteralPath $exe).Hash) { throw 'Isolated XML Count binary mismatch.' }
    $seed = New-IsolatedFbeSettingsSeed $iso -StartupScriptsDirectory (Join-Path $iso.Root 'empty-scripts')
    $settings = [IO.File]::ReadAllText($seed).Replace('</Settings>','<SearchOptions>12</SearchOptions></Settings>')
    [IO.File]::WriteAllText($seed, $settings, [Text.UTF8Encoding]::new($false))
    $fixture = Join-Path $iso.Root 'book.fb2'
    $base = [IO.File]::ReadAllText((Join-Path $repo 'tools/tests/fixtures/search-typographic-spaces.fb2'))
    $fixtureXml = $base.Replace('<p>Pair x</p>', '<p>countproof</p><p>countproof</p><p>countproof</p>')
    [IO.File]::WriteAllText($fixture, $fixtureXml, [Text.UTF8Encoding]::new($false))
    $identity.fixtureSha256=(Get-FileHash -LiteralPath $fixture).Hash
    $p = StartEditor
    $frame = WaitWindow FictionBookEditorFrame
    $null = Send $frame 273 127
    $source = WaitWindow Scintilla
    $null = Send $frame 273 0xE124
    $dialog = WaitWindow '#32770' 1017
    $picker = [FbeXmlSearchWindows]::GetDlgItem($dialog,6623)
    foreach ($mode in 0..3) {
        $null = Send $picker 0x14e $mode
        $null = Send $dialog 273 ((1 -shl 16) -bor 6623) $picker.ToInt64()
        [FbeXmlSearchWindows]::SetText([FbeXmlSearchWindows]::GetDlgItem($dialog,1017), 'countproof')
        $null = Send $dialog 273 ((5 -shl 16) -bor 1017)
        $saved = [IO.File]::ReadAllText($seed)
        $modeValue = [regex]::Match($saved, '<XmlSearchOptions>([0-9]+)</XmlSearchOptions>')
        $expectedBits = @(1, 5, 11, 3)[$mode]
        if (!$modeValue.Success -or (([int]$modeValue.Groups[1].Value -band 15) -ne $expectedBits) -or
            $saved -notmatch '<SearchOptions>12</SearchOptions>') { throw "Mode $mode changed the visual search or was not saved." }
        $null = Send $source 2160
        $null = Send $dialog 273 1104
        WaitStatus $dialog '1/3'
        $null = Send $dialog 273 1104
        WaitStatus $dialog '2/3'
        $null = Send $dialog 273 1104
        WaitStatus $dialog '3/3'
        $null = Send $dialog 273 1104
        WaitStatus $dialog '1/3'
        Write-CountCheck "mode-$mode-saved-and-automatic-rank-and-wrap"
    }
    [FbeXmlSearchWindows]::SetText([FbeXmlSearchWindows]::GetDlgItem($dialog,1017), 'absentproof')
    $null = Send $dialog 273 ((5 -shl 16) -bor 1017)
    WaitStatus $dialog '0/0'
    $null = Send $dialog 273 1104
    WaitStatus $dialog '0/0'
    Write-CountCheck 'no-matches'
    $null = Send $dialog 16
    $null = Send $frame 273 0xE129
    $replace = WaitWindow '#32770' 1018
    $picker = [FbeXmlSearchWindows]::GetDlgItem($replace,6623)
    if ((Send $picker 0x147) -ne 3) { throw 'Opening Replace changed the mode.' }
    $null = Send $picker 0x14e 2
    $null = Send $replace 273 ((1 -shl 16) -bor 6623) $picker.ToInt64()
    [FbeXmlSearchWindows]::SetText([FbeXmlSearchWindows]::GetDlgItem($replace,1017), 'countproof')
    [FbeXmlSearchWindows]::SetText([FbeXmlSearchWindows]::GetDlgItem($replace,1018), 'changedproof')
    $null = Send $replace 273 1005
    WaitStatus $replace '0/0'
    $null = Send $source 2176
    $null = Send $source 2160
    $null = Send $replace 273 1104
    WaitStatus $replace '1/3'
    $null = Send $source 2011
    WaitStatus $replace '0/0'
    $null = Send $source 2176
    Write-CountCheck 'replace-undo-redo-recount'
    $null = Send $replace 16
    $null = Send $frame 16
    if (!$p.WaitForExit(10000)) { throw 'Editor did not exit after saving the mode.' }
    $firstExitCode = $p.ExitCode
    $identity.exitCodes += $firstExitCode
    if ($null -eq $firstExitCode) { throw 'First XML Count editor exit code was unavailable.' }
    if ($firstExitCode -ne 0) { throw "First XML Count editor exited $firstExitCode." }
    $p.Dispose()
    $p = $null
    $p = StartEditor
    $frame = WaitWindow FictionBookEditorFrame
    $null = Send $frame 273 127
    $source = WaitWindow Scintilla
    $null = Send $frame 273 0xE124
    $dialog = WaitWindow '#32770' 1017
    if ((Send ([FbeXmlSearchWindows]::GetDlgItem($dialog,6623)) 0x147) -ne 2) {
        throw 'Editor did not restore PCRE2 after restarting.'
    }
    Write-CountCheck 'mode-after-restart'
    $null = Send $dialog 16
    foreach ($view in 32810, 32809, 127) { $null = Send $frame 273 $view }
    $null = Send $frame 273 0xE124
    $dialog = WaitWindow '#32770' 1017
    if ((Send ([FbeXmlSearchWindows]::GetDlgItem($dialog,6623)) 0x147) -ne 2) {
        throw 'Editor lost the XML mode after switching views.'
    }
    Write-CountCheck 'mode-after-view-switch'
    $null = Send $dialog 16
    $null = Send $frame 273 0xE129
    $replace = WaitWindow '#32770' 1018
    $null = Send $replace 16
    $null = Send $frame 273 0xE100
    $null = Send $frame 273 127
    $null = Send $frame 273 0xE124
    $dialog = WaitWindow '#32770' 1017
    $picker = [FbeXmlSearchWindows]::GetDlgItem($dialog,6623)
    if ((Send $picker 0x147) -ne 2) {
        throw 'Editor lost the XML mode for the new document.'
    }
    [FbeXmlSearchWindows]::SetText([FbeXmlSearchWindows]::GetDlgItem($dialog,1017), 'countproof')
    $null = Send $dialog 273 ((5 -shl 16) -bor 1017)
    WaitStatus $dialog '0/0'
    $null = Send $dialog 16
    $null = Send $frame 273 0xE129
    $replace = WaitWindow '#32770' 1018
    if ((Send ([FbeXmlSearchWindows]::GetDlgItem($replace,6623)) 0x147) -ne 2) {
        throw 'Replace lost the XML mode for the new document.'
    }
    Write-CountCheck 'mode-in-new-document'
    $null = Send $replace 16
    $null = Send $frame 273 0xE110
    $null = Send $frame 273 127
    $source = WaitWindow Scintilla
    $null = Send $frame 273 0xE124
    $dialog = WaitWindow '#32770' 1017
    if ((Send ([FbeXmlSearchWindows]::GetDlgItem($dialog,6623)) 0x147) -ne 2) {
        throw 'Editor lost the XML mode after opening a different book.'
    }
    [FbeXmlSearchWindows]::SetText([FbeXmlSearchWindows]::GetDlgItem($dialog,1017), 'countproof')
    $null = Send $dialog 273 ((5 -shl 16) -bor 1017)
    $null = Send $source 2160
    $null = Send $dialog 273 1104
    WaitStatus $dialog '1/3'
    Write-CountCheck 'mode-after-opening-book'
    if ([FbeHiddenWindowsDesktop]::InputDesktopName() -ne $active) { throw 'Input desktop changed.' }
    $null = Send $dialog 16
    $null = Send $frame 16
    if (!$p.WaitForExit(10000)) { throw 'Final XML Count editor did not exit.' }
    $finalExitCode = $p.ExitCode
    $identity.exitCodes += $finalExitCode
    if ($null -eq $finalExitCode) { throw 'Final XML Count editor exit code was unavailable.' }
    if ($finalExitCode -ne 0) { throw "Final XML Count editor exited $finalExitCode." }
    if ((Get-FileHash -LiteralPath $fixture).Hash -ine $identity.fixtureSha256) { throw 'XML Count fixture changed.' }
    Assert-FbeRuntimeCheckLines -Suite xmlCount -Lines $checks.ToArray() -PassingValue 'PASS' -ExitCode $finalExitCode
    $passed = $true
} finally {
    $identity.status=if($passed){'PASS'}else{'FAIL'}; $identity.finishedUtc=[DateTime]::UtcNow.ToString('o'); $identity.ids=@($checks | ForEach-Object { ($_ -split '=',2)[0] })
    if ($ReportPath) { $null=New-Item -ItemType Directory -Force (Split-Path -Parent $ReportPath); $identity | ConvertTo-Json -Depth 5 | Set-Content -LiteralPath $ReportPath -Encoding utf8 }
    if ($p) {
        try {
            if (!$p.HasExited) {
                if ($passed) { $null = Send $frame 16 }
                if (!$p.WaitForExit(3000)) { $p.Kill(); $p.WaitForExit() }
            }
        } finally { $p.Dispose() }
    }
    $desktop.Dispose()
    Complete-IsolatedFbeRuntime -Isolation $iso -Passed $passed
}
