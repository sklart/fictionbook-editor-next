[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$FbeExe,
    [ValidateRange(1,50)][int]$SizeMiB = 1,
    [string]$EvidenceDirectory = (Join-Path $PSScriptRoot '../../out/tests/xml-count-lifecycle')
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
if (-not ('FbeHiddenWindowsDesktop' -as [type])) { Add-Type -Path (Join-Path $PSScriptRoot 'HiddenWindowsDesktop.cs') }
if (-not ('FbeXmlSearchWindows' -as [type])) { Add-Type -Path (Join-Path $PSScriptRoot '../perf/XmlSearchBenchmarkWindows.cs') }
if (-not ('XmlCountGuiResources' -as [type])) {
    Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class XmlCountGuiResources {
    [DllImport("user32.dll")] public static extern uint GetGuiResources(IntPtr process, uint flags);
}
'@
}
$evidence = (New-Item -ItemType Directory -Force $EvidenceDirectory).FullName
$report = Join-Path $evidence "lifecycle-$SizeMiB.txt"
[IO.File]::WriteAllText($report,'')
$iso = New-IsolatedFbeRuntime -FbeExe $FbeExe -Name "xml-count-lifecycle-$SizeMiB" -AbandonedRuntimeSweepDone
$desktop = [FbeHiddenWindowsDesktop]::new()
$inputDesktop = [FbeHiddenWindowsDesktop]::InputDesktopName()
$process = $null
$passed = $false

function Send($window, $message, $word = 0, $long = 0) {
    [FbeXmlSearchWindows]::Send($window,$message,$word,$long)
}

function Find-Window($class, $control = 0) {
    [FbeXmlSearchWindows]::Find($desktop.Name,$process.Id,$class,$control)
}

function Wait-Window($class, $control = 0) {
    $clock = [Diagnostics.Stopwatch]::StartNew()
    do {
        $window = Find-Window $class $control
        if ($window -ne [IntPtr]::Zero) { return $window }
        if ($process.HasExited) { throw "Editor exited ($($process.ExitCode))." }
        Start-Sleep -Milliseconds 25
    } while ($clock.Elapsed.TotalSeconds -lt 90)
    throw "Window $class with control $control did not appear."
}

function Open-Dialog([bool]$Replace = $false) {
    $command = if ($Replace) { 0xE129 } else { 0xE124 }
    $null = Send $frame 273 $command
    Wait-Window '#32770' $(if ($Replace) { 1018 } else { 1017 })
}

function Set-Query($dialog, [string]$query) {
    $field = [FbeXmlSearchWindows]::GetDlgItem($dialog,1017)
    [FbeXmlSearchWindows]::SetText($field,$query)
    $null = Send $dialog 273 ((5 -shl 16) -bor 1017) $field.ToInt64()
}

function Status($dialog) {
    [FbeXmlSearchWindows]::ReadText([FbeXmlSearchWindows]::GetDlgItem($dialog,1128))
}

function Wait-Status($dialog, [string]$pattern) {
    $clock = [Diagnostics.Stopwatch]::StartNew()
    do {
        $caption = Status $dialog
        if ($caption -match $pattern) { return }
        Start-Sleep -Milliseconds 5
    } while ($clock.Elapsed.TotalSeconds -lt 12)
    throw "Expected status '$pattern', received '$caption'."
}

function Start-Count($dialog, [string]$phase) {
    Set-Query $dialog "(*NO_START_OPT)(?:needle|(?=A{512})z)(?#$phase)"
    Wait-Status $dialog 'Counting|Подсчёт'
}

function Set-Mode($dialog, [int]$mode) {
    $picker = [FbeXmlSearchWindows]::GetDlgItem($dialog,6623)
    $null = Send $picker 0x14e $mode
    $null = Send $dialog 273 ((1 -shl 16) -bor 6623) $picker.ToInt64()
    if ((Send $picker 0x147) -ne $mode) { throw "Search mode $mode did not apply." }
}

function Expect-Total($dialog, [int]$matches) {
    if ($matches -eq 0) { Wait-Status $dialog '^0/0$' }
    else { Wait-Status $dialog ("^(?:\d+/$matches|$matches found|Найдено:\s*$matches)$") }
}

function Set-Flag($dialog, [int]$id, [bool]$enabled) {
    $control = [FbeXmlSearchWindows]::GetDlgItem($dialog,$id)
    if ($control -eq [IntPtr]::Zero) { throw "Flag control $id is missing." }
    $null = Send $control 0xF1 ([int]$enabled)
    $null = Send $dialog 273 $id $control.ToInt64()
}

function Record([string]$name) {
    Add-Content -LiteralPath $report -Value "$name=PASS"
    Write-Output "$name=PASS"
}

function Resources {
    $process.Refresh()
    [pscustomobject]@{
        threads=$process.Threads.Count; handles=$process.HandleCount; privateBytes=$process.PrivateMemorySize64
        gdi=[XmlCountGuiResources]::GetGuiResources($process.Handle,0)
        user=[XmlCountGuiResources]::GetGuiResources($process.Handle,1)
    }
}

try {
    $seed = New-IsolatedFbeSettingsSeed $iso -StartupScriptsDirectory (Join-Path $iso.Root 'empty-scripts')
    $settings = [IO.File]::ReadAllText($seed).Replace('</Settings>','<XmlSearchOptions>11</XmlSearchOptions><XMLSrcWrap>false</XMLSrcWrap></Settings>')
    [IO.File]::WriteAllText($seed,$settings,[Text.UTF8Encoding]::new($false))
    $book = Join-Path $iso.Root 'fixture.fb2'
    $small = Join-Path $iso.Root 'other.fb2'
    $prefix = '<?xml version="1.0" encoding="utf-8"?><FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0"><description><title-info><genre>prose</genre><author><nickname>Fixture</nickname></author><book-title>XML counter lifecycle</book-title><lang>en</lang></title-info><document-info><id>counter-lifecycle</id><version>1.0</version></document-info></description>'
    $body = '<body><section><p>needle Needle needle2</p><p>needle</p><p>unique</p></section></body>'
    [IO.File]::WriteAllText($book,$prefix+$body+'<binary id="fixture.png" content-type="image/png">'+('A' * ($SizeMiB * 1MB))+'</binary></FictionBook>',[Text.UTF8Encoding]::new($false))
    [IO.File]::WriteAllText($small,$prefix+'<body><section><p>altbooktoken</p></section></body></FictionBook>',[Text.UTF8Encoding]::new($false))
    # Seed Recent Files in a preceding isolated session. This lets the test
    # use the real Open command for the second book without a desktop picker.
    $options = @{FBE_NEXT_TEST_MODE='1'; FBE_NEXT_UI_LOCALE='en-US'}
    $process = $desktop.Start($iso.Exe,$iso.Runtime,[string[]]@('--portable',$small),$options)
    $frame = Wait-Window FictionBookEditorFrame
    $null = Send $frame 16
    if (!$process.WaitForExit(10000)) { throw 'Editor did not save its recent files.' }
    $process = $desktop.Start($iso.Exe,$iso.Runtime,[string[]]@('--portable',$book),$options)
    $frame = Wait-Window FictionBookEditorFrame
    $null = Send $frame 273 127
    $source = Wait-Window Scintilla
    $dialog = Open-Dialog
    Start-Count $dialog query
    foreach ($query in 'missing','needle','missing','unique') { Set-Query $dialog $query }
    Expect-Total $dialog 1
    Record 'latest-query'

    Start-Count $dialog modes
    foreach ($mode in 0..3) {
        Set-Mode $dialog $mode
        Set-Query $dialog 'unique'
        Expect-Total $dialog 1
    }
    Set-Mode $dialog 2
    Record 'four-engines'

    Start-Count $dialog flags
    Set-Flag $dialog 1019 $true
    Set-Flag $dialog 1023 $true
    Set-Flag $dialog 1148 $false
    Set-Query $dialog 'needle'
    Expect-Total $dialog 2
    Set-Flag $dialog 1019 $false
    Expect-Total $dialog 3
    Set-Flag $dialog 1023 $false
    Expect-Total $dialog 4
    Set-Flag $dialog 1148 $true
    Record 'match-case-whole-word-ucp-during-count'

    Start-Count $dialog close-dialog
    $null = Send $dialog 16
    $dialog = Open-Dialog
    Set-Query $dialog 'unique'
    Expect-Total $dialog 1
    Record 'close-and-reopen-find'
    Start-Count $dialog replace-dialog
    $null = Send $dialog 16
    $dialog = Open-Dialog $true
    Set-Query $dialog 'unique'
    Expect-Total $dialog 1
    Record 'switch-to-replace'

    Start-Count $dialog foreground
    $null = Send $source 2160
    $null = Send $dialog 273 1104
    if ((Send $source 2145) - (Send $source 2143) -ne 6) { throw 'Main PCRE2 search lost its first hit.' }
    Record 'foreground-pcre2-with-count'

    Start-Count $dialog find-all
    Set-Query $dialog 'unique'
    $null = Send $dialog 273 1129
    $pane = Wait-Window FBEFindResultsPane 1166
    if ((Send ([FbeXmlSearchWindows]::GetDlgItem($pane,1166)) 0x1004) -ne 1) {
        throw 'Interactive Find All published stale results.'
    }
    Record 'find-all-during-count'
    Start-Count $dialog replace-all
    Set-Query $dialog 'unique'
    [FbeXmlSearchWindows]::SetText([FbeXmlSearchWindows]::GetDlgItem($dialog,1018),'edited')
    $null = Send $dialog 273 1005
    Wait-Status $dialog '^0/0$'
    Record 'replace-during-count'

    Start-Count $dialog undo
    $null = Send $source 2176
    Set-Query $dialog 'unique'
    Expect-Total $dialog 1
    Start-Count $dialog redo
    $null = Send $source 2011
    Set-Query $dialog 'unique'
    Expect-Total $dialog 0
    $null = Send $source 2176
    Record 'undo-redo-during-count'

    Set-Query $dialog 'unique'
    $null = Send $source 2160
    $null = Send $dialog 273 1104
    if ((Send $source 2145) - (Send $source 2143) -ne 6) { throw 'XML edit fixture was not selected.' }
    Start-Count $dialog source-edit
    $null = Send $source 0x0102 ([int][char]'x')
    Set-Query $dialog 'unique'
    Expect-Total $dialog 0
    $null = Send $source 2176
    Expect-Total $dialog 1
    Record 'source-edit-during-count'

    Start-Count $dialog view-switch
    foreach ($view in 32810,32809,127) { $null = Send $frame 273 $view }
    $source = Wait-Window Scintilla
    $dialog = Open-Dialog
    Set-Query $dialog 'unique'
    Expect-Total $dialog 1
    Record 'switch-views-during-count'

    Set-Mode $dialog 0
    foreach ($warmup in 1..3) { Set-Query $dialog "unique$warmup"; Expect-Total $dialog 0 }
    $before = Resources
    foreach ($iteration in 1..24) {
        Set-Mode $dialog ($iteration % 4)
        Set-Query $dialog "unique$iteration"
        Expect-Total $dialog 0
    }
    $after = Resources
    @($before,$after) | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $evidence "resources-$SizeMiB.json") -Encoding utf8
    if ($after.threads -gt $before.threads + 2 -or $after.gdi -gt $before.gdi + 4 -or
        $after.user -gt $before.user + 4 -or $after.handles -gt $before.handles + 12) {
        throw 'Hidden worker cycling increased persistent process resources.'
    }
    Record 'hidden-editor-and-resource-cycling'

    Set-Mode $dialog 2
    Start-Count $dialog close-book
    $null = Send $frame 273 0xE102
    if ((Find-Window '#32770' 1017) -ne [IntPtr]::Zero) { throw 'Find survived File/Close.' }
    Record 'close-book-during-count'

    $null = Send $frame 273 0xE111
    $null = Send $frame 273 127
    $source = Wait-Window Scintilla
    $dialog = Open-Dialog
    Set-Query $dialog 'altbooktoken'
    Expect-Total $dialog 1
    Set-Query $dialog 'unique'
    Expect-Total $dialog 0
    Record 'open-other-book'

    # Close the second fixture explicitly before creating a document from the
    # empty shell. The earlier close step already covers a running worker.
    $null = Send $frame 273 0xE102
    $null = Send $frame 273 0xE100
    $null = Send $frame 273 127
    $source = Wait-Window Scintilla
    if ((Send $source 2006) -le 0) { throw 'File/New did not create an editable XML document.' }
    $dialog = Open-Dialog
    Set-Query $dialog 'altbooktoken'
    Expect-Total $dialog 0
    Record 'new-book'

    $null = Send $frame 273 0xE111
    $null = Send $frame 273 127
    $source = Wait-Window Scintilla
    $dialog = Open-Dialog
    Set-Mode $dialog 2
    Start-Count $dialog quit
    $null = Send $frame 16
    if (!$process.WaitForExit(10000) -or $process.ExitCode) { throw 'Editor did not end cleanly during an active count.' }
    Record 'exit-during-count'
    if ([FbeHiddenWindowsDesktop]::InputDesktopName() -ne $inputDesktop) { throw 'Input desktop changed.' }
    $passed = $true
} finally {
    if ($process -and !$process.HasExited) { $process.Kill(); $process.WaitForExit() }
    $desktop.Dispose()
    Complete-IsolatedFbeRuntime -Isolation $iso -Passed $passed
}
