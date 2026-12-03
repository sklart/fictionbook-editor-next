[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$FbeExe,
    [ValidateRange(15, 120)][int]$TimeoutSeconds = 30,
    [ValidateSet('code','bold','italic','strike','superscript','subscript','code-toggle','code-paragraphs','code-cell','code-boundaries')][string]$Style
)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
$isolation = New-IsolatedFbeRuntime -FbeExe $FbeExe -Name 'inline-style-undo'
$oldMode = $env:FBE_NEXT_TEST_MODE
$oldScenario = $env:FBE_NEXT_TEST_SCENARIO
$oldStyle = $env:FBE_NEXT_TEST_INLINE_STYLE
$oldBreadcrumb = $env:FBE_NEXT_TEST_STARTUP_BREADCRUMB
$passed = $false
try {
    $null = New-IsolatedFbeSettingsSeed -Isolation $isolation -StartupScriptsDirectory (Join-Path $isolation.Root 'empty-scripts')
    $fixture = Join-Path $isolation.Root 'styles.fb2'
    $report = Join-Path $isolation.Root 'styles.txt'
    @'
<?xml version="1.0" encoding="utf-8"?>
<FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0" xmlns:l="http://www.w3.org/1999/xlink">
  <description>
    <title-info><genre>prose</genre><author><nickname>Test</nickname></author><book-title>Inline styles</book-title><lang>en</lang></title-info>
    <document-info><author><nickname>Test</nickname></author><date>2026-12-03</date><id>91d26f86-83b0-4b6a-9b06-5a39d8b15c12</id><version>1.0</version></document-info>
  </description>
  <body><section><p>A prior edit is kept.</p><p>Some styled text to check.</p><p>A different paragraph for the caret.</p><table><tr><td>A cell sample.</td></tr></table>
    <p id="code-inside"><code>legacy partial fragment</code><strong> untouched</strong></p>
    <p id="code-crossing">leading <code>overlap marker</code> trailing</p>
    <p id="code-mixed-first">mixed-start <code>original inline</code><strong> bold tail</strong></p>
    <p id="code-mixed-last"><emphasis>italic lead</emphasis> mixed-end outside</p>
    <p id="code-link">link-start <strong>bold sample</strong> <emphasis>italic sample</emphasis> <a l:href="#code-inside">sample link</a> link-end</p>
    <p id="code-caret">Before caretword after.</p>
    <p id="code-nbsp">Outside nbstart&#160;nbend outside.</p>
  </section></body>
</FictionBook>
'@ | Set-Content -LiteralPath $fixture -Encoding UTF8
    $env:FBE_NEXT_TEST_MODE = '1'
    $env:FBE_NEXT_TEST_SCENARIO = 'inline-style-undo-runtime'
    $env:FBE_NEXT_TEST_INLINE_STYLE = $Style
    $env:FBE_NEXT_TEST_STARTUP_BREADCRUMB = $isolation.StagePath
    $process = Start-Process $isolation.Exe -WorkingDirectory $isolation.Root -WindowStyle Hidden -PassThru `
        -ArgumentList ('--portable -b "{0}" "{1}"' -f $report, $fixture)
    $code = Wait-IsolatedFbeProcess -Process $process -Isolation $isolation -Scenario $env:FBE_NEXT_TEST_SCENARIO `
        -Report $report -TimeoutSeconds $TimeoutSeconds
    $results = @(Get-Content -LiteralPath $report)
    $results | Write-Host
    $boundaries = @('inside','crossing','mixed','link','caret-word','nbsp')
    $styles = @(if ($Style -eq 'code-boundaries') { $boundaries } elseif ($Style) { $Style } else { 'code','bold','italic','strike','superscript','subscript','code-toggle','code-paragraphs','code-cell' })
    if ($code -ne 0 -or $results.Count -ne $styles.Count) {
        throw "Inline formatting Undo/Redo failed (exit $code)."
    }
    foreach ($caseName in $styles) {
        $expected = if ($Style -eq 'code-boundaries') { "$caseName changed=1 content=1 markup=1 valid=1 undo=1 redo=1 clean=1" } else { "$caseName applied=1 caret=1 undo=1 earlier=1 redo-earlier=1 redo=1 clean=1" }
        if ($results -cnotcontains $expected) {
            throw "Inline formatting Undo/Redo failed for $caseName."
        }
    }
    $passed = $true
} finally {
    $env:FBE_NEXT_TEST_MODE = $oldMode
    $env:FBE_NEXT_TEST_SCENARIO = $oldScenario
    $env:FBE_NEXT_TEST_INLINE_STYLE = $oldStyle
    $env:FBE_NEXT_TEST_STARTUP_BREADCRUMB = $oldBreadcrumb
    Complete-IsolatedFbeRuntime -Isolation $isolation -Passed $passed
}
