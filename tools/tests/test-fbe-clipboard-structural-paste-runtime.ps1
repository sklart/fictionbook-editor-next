<# Runs native MSHTML Copy/Paste between FB2 structural containers. #>
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$FbeExe,
    [Parameter(Mandatory)][string]$EvidenceDirectory,
    [ValidateSet('title', 'epigraph', 'cite', 'annotation', 'poem', 'stanza', 'history', 'section', 'cite-image', 'poem-multistanza', 'cite-anchor')]
    [string[]]$Kinds = @('title', 'epigraph', 'cite', 'annotation', 'poem', 'stanza', 'history', 'section', 'cite-image', 'poem-multistanza', 'cite-anchor'),
    [ValidateSet('empty', 'populated')][string[]]$Recipients = @('empty', 'populated'),
    [ValidateRange(1, 100)][int]$Repeat = 1,
    [switch]$MeasureBaseline,
    [switch]$ReplayDom
)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
. (Join-Path $PSScriptRoot 'RuntimeClipboardSnapshot.ps1')
$evidence = (New-Item -ItemType Directory -Force -Path $EvidenceDirectory).FullName
$runtime = New-IsolatedFbeRuntime -FbeExe $FbeExe -Name 'clipboard-structural-paste' -AbandonedRuntimeSweepDone
$passed = $false
$desktop = $null
$pixelPng = 'iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mP8/x8AAwMCAO+/p9sAAAAASUVORK5CYII='

function New-StructuralBook([string]$Kind, [string]$Role) {
    $leaf = if ($Kind -in 'poem', 'stanza', 'poem-multistanza') { 'v' } else { 'p' }
    $content = switch ($Role) {
        'source' { "<$leaf id=""copied-anchor"">Copy first <strong>bold</strong> <emphasis>italic</emphasis> <a l:href=""https://example.com/structural-paste"">link</a></$leaf><$leaf>Copy second</$leaf>" }
        'populated' { "<$leaf>Target existing</$leaf>" }
        'empty' { "<$leaf/>" }
    }
    $container = "<$Kind>$content</$Kind>"
    $annotation = $history = ''
    $binary = ''
    $peer = $Role -ne 'source'
    $section = switch ($Kind) {
        'annotation' { $annotation = $container; '<section><p>Main book text.</p></section>' }
        'history' { $history = $container; '<section><p>Main book text.</p></section>' }
        'section' { $container }
        'title' { "<section>$container<p>Main book text.</p></section>" }
        'epigraph' {
            $sibling = if ($peer) { '<epigraph><p>Legal peer</p></epigraph>' } else { '' }
            "<section>$container$sibling<p>Main book text.</p></section>"
        }
        'stanza' {
            $sibling = if ($peer) { '<stanza><v>Legal peer</v></stanza>' } else { '' }
            "<section><poem>$container$sibling</poem><p>Main book text.</p></section>"
        }
        'poem' {
            $sibling = if ($peer) { '<poem><stanza><v>Legal peer</v></stanza></poem>' } else { '' }
            "<section><poem><stanza>$content</stanza></poem>$sibling<p>Main book text.</p></section>"
        }
        'poem-multistanza' {
            if ($peer) {
                "<section><poem><stanza>$content</stanza></poem><poem><stanza><v>Legal peer</v></stanza></poem><p>Main book text.</p></section>"
            } else {
                $stanzas = $content.Replace('</v><v>', '</v></stanza><stanza><v>')
                "<section><poem><stanza>$stanzas</stanza></poem><p>Main book text.</p></section>"
            }
        }
        'cite' {
            $sibling = if ($peer) { '<cite><p>Legal peer</p></cite>' } else { '' }
            "<section>$container$sibling<p>Main book text.</p></section>"
        }
        'cite-image' {
            $binary = '<binary id="pixel.png" content-type="image/png">' + $pixelPng + '</binary>'
            $rich = '<p>Copy first <strong>bold</strong> <emphasis>italic</emphasis> <a l:href="https://example.com/structural-paste">link</a><image l:href="#pixel.png"/></p><p>Copy second</p>'
            "<section><cite>$rich</cite><cite id=""paste-target"">$content</cite><cite><p>Legal peer</p></cite></section>"
        }
        'cite-anchor' {
            if ($peer) {
                "<section><cite id=""paste-target"" xml:lang=""de"">$content</cite><cite xml:lang=""es""><p>Legal peer <a l:href=""#paste-target"">target</a></p></cite></section>"
            } else {
                $content = $content.Replace('</a></p>', '</a> <a l:href="#copied-wrapper">wrapper</a></p>')
                $content = $content.Replace('<p>Copy second', '<p xml:lang="it">Copy second').Replace('<strong>bold', '<strong xml:lang="nl">bold')
                "<section><cite id=""copied-wrapper"" xml:lang=""fr"">$content</cite></section>"
            }
        }
    }
    @"
<?xml version="1.0" encoding="utf-8"?>
<FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0" xmlns:l="http://www.w3.org/1999/xlink">
  <description>
    <title-info><genre>prose</genre><author><nickname>Test</nickname></author><book-title>Structural Copy/Paste</book-title>$annotation<lang>en</lang></title-info>
    <document-info><author><nickname>Test</nickname></author><program-used>test</program-used><date value="2026-09-28">28 September 2026</date><id>structural-paste-$Role</id><version>1.0</version>$history</document-info>
  </description>
  <body>$section<section id="paste-neighbor"><section><p>Legal nested section</p></section></section></body>$binary
</FictionBook>
"@
}

function Read-ValidatedBook([string]$Path) {
    $reader = [Xml.XmlReader]::Create($Path, $validation)
    try { $book = [Xml.XmlDocument]::new(); $book.Load($reader); $book }
    finally { $reader.Dispose() }
}

function Restore-TestClipboard($Snapshot) {
    # Keep the captured data alive while COM and Windows release a busy clipboard.
    for ($retry = 0; $retry -lt 6; ++$retry) {
        try { Restore-FbeRuntimeClipboard $Snapshot; return }
        catch [Management.Automation.MethodInvocationException] {
            if ($retry -eq 5) { throw }
            Start-Sleep -Milliseconds 250
        }
    }
}

try {
    $null = New-IsolatedFbeSettingsSeed $runtime
    if (-not ('FbeHiddenWindowsDesktop' -as [type])) {
        Add-Type -Path (Join-Path $PSScriptRoot 'HiddenWindowsDesktop.cs')
    }
    $desktop = [FbeHiddenWindowsDesktop]::new()
    $validation = [Xml.XmlReaderSettings]::new()
    $validation.ValidationType = [Xml.ValidationType]::Schema
    $validation.Schemas.XmlResolver = [Xml.XmlUrlResolver]::new()
    $null = $validation.Schemas.Add('http://www.gribuser.ru/xml/fictionbook/2.0', (Join-Path $runtime.Runtime 'FictionBook.xsd'))
    $cases = foreach ($kind in $Kinds) {
        foreach ($role in $Recipients) { @{ Kind = $kind; Role = $role } }
    }
    $results = foreach ($run in 1..$Repeat) {
        foreach ($selection in $cases) {
            $kind = $selection.Kind
            $role = $selection.Role
            $case = if ($Repeat -eq 1) { "$kind-$role" } else { '{0:D2}-{1}-{2}' -f $run, $kind, $role }
            $containerKind = switch ($kind) { { $_ -in 'cite-image', 'cite-anchor' } { 'cite' }; 'poem-multistanza' { 'poem' }; default { $kind } }
            $source = Join-Path $runtime.Root "$case-source.fb2"
            $target = Join-Path $runtime.Root "$case-target.fb2"
            $report = Join-Path $runtime.Root "$case.txt"
            $raw = "$report.raw.html"
            Set-Content -LiteralPath $target -Encoding utf8 -Value (New-StructuralBook $kind $role)
            if ($kind -eq 'cite-image') { $source = $target }
            else {
                Set-Content -LiteralPath $source -Encoding utf8 -Value (New-StructuralBook $kind 'source')
                $null = Read-ValidatedBook $source
            }
            $null = Read-ValidatedBook $target
            $environment = @{
                FBE_NEXT_TEST_MODE = '1'
                FBE_NEXT_TEST_SCENARIO = 'clipboard-title-paste'
                FBE_NEXT_TEST_SETTINGS_DIRECTORY = (Join-Path $runtime.DataPath 'Settings')
                FBE_NEXT_TEST_STRUCTURAL_PASTE_KIND = $containerKind
                FBE_NEXT_TEST_STRUCTURAL_PASTE_TARGET = $target
                FBE_NEXT_TEST_PASTE_TRACE = $raw
                FBE_NEXT_TEST_STRUCTURAL_PASTE_REPLAY = if ($ReplayDom) { '1' } else { $null }
            }
            $testError = $null
            $clipboard = if (!$ReplayDom) { Save-FbeRuntimeClipboard }
            try {
                $process = $desktop.Start($runtime.Exe, $runtime.Runtime, [string[]]@('--portable', '-b', $report, $source), $environment)
                $code = Wait-IsolatedFbeProcess -Process $process -Isolation $runtime -Scenario $case -Report $report -TimeoutSeconds 35
            } catch {
                $testError = $_.Exception.Message
                $code = -1
            } finally { if ($clipboard) { Restore-TestClipboard $clipboard } }
            $reportText = if (Test-Path -LiteralPath $report) { Get-Content -LiteralPath $report -Raw }
            $fields = if ($reportText) { ConvertFrom-StringData $reportText } else { @{} }
            $files = @($source, $target, $report, $raw, "$report.clipboard.html", "$report.before.html", "$report.normalized.html", "$report.replay-raw.html") | Select-Object -Unique
            foreach ($file in $files) {
                if (Test-Path -LiteralPath $file) { Copy-Item -LiteralPath $file -Destination $evidence }
            }
            $content = $false
            if ($fields['paste'] -eq '1' -and $fields['save'] -eq '1') {
                $book = Read-ValidatedBook $target
                $ns = [Xml.XmlNamespaceManager]::new($book.NameTable)
                $ns.AddNamespace('f', 'http://www.gribuser.ru/xml/fictionbook/2.0')
                $ns.AddNamespace('l', 'http://www.w3.org/1999/xlink')
                $container = if ($kind -in 'cite-image', 'cite-anchor') { $book.SelectSingleNode('//f:cite[@id="paste-target"]', $ns) }
                    else { $book.SelectSingleNode("//f:$containerKind", $ns) }
                $copied = $container.SelectNodes('.//f:p[starts-with(., "Copy ")] | .//f:v[starts-with(., "Copy ")]', $ns)
                $first = if ($kind -eq 'cite-image') { $copied[0] } else { $container.SelectSingleNode('.//*[@id="copied-anchor"]', $ns) }
                $content = $copied.Count -eq 2 -and $copied[0].InnerText -like 'Copy first*' -and
                    $copied[1].InnerText -ceq 'Copy second' -and $first -eq $copied[0] -and
                    $null -ne $first.SelectSingleNode('f:strong[text()="bold"]', $ns) -and
                    $null -ne $first.SelectSingleNode('f:emphasis[text()="italic"]', $ns) -and
                    $null -ne $first.SelectSingleNode('f:a[@l:href="https://example.com/structural-paste" and text()="link"]', $ns) -and
                    ($container.InnerText.Contains('Target existing') -eq ($role -eq 'populated'))
                if ($kind -in 'epigraph', 'cite', 'poem', 'stanza', 'poem-multistanza') {
                    $peer = $container.SelectSingleNode("following-sibling::f:$containerKind[normalize-space(.)='Legal peer']", $ns)
                    $content = $content -and $null -ne $peer
                }
                if ($kind -eq 'poem-multistanza' -and $content) {
                    $firstStanza = $copied[0].SelectSingleNode('parent::f:stanza', $ns)
                    $secondStanza = $copied[1].SelectSingleNode('parent::f:stanza', $ns)
                    $content = $null -ne $firstStanza -and $null -ne $secondStanza -and $firstStanza -ne $secondStanza
                }
                if ($kind -eq 'cite-image' -and $content) {
                    $image = $first.SelectSingleNode('f:image[@l:href="#pixel.png"]', $ns)
                    $binary = $book.SelectSingleNode('/f:FictionBook/f:binary[@id="pixel.png"]', $ns)
                    $content = $content -and $null -ne $image -and $null -ne $binary -and
                        ($binary.InnerText -replace '\s') -ceq $pixelPng
                }
                if ($kind -eq 'cite-anchor' -and $content) {
                    $anchor = $container.SelectSingleNode('./f:p[@id="copied-wrapper"]', $ns)
                    $wrapperLink = $first.SelectSingleNode('f:a[@l:href="#copied-wrapper" and text()="wrapper"]', $ns)
                    $peer = $container.SelectSingleNode('following-sibling::f:cite[1]', $ns)
                    $targetLink = $peer.SelectSingleNode('f:p/f:a[@l:href="#paste-target"]', $ns)
                    $ids = @($book.SelectNodes('//*[@id]') | ForEach-Object { $_.GetAttribute('id') })
                    $duplicateIds = @($ids | Group-Object -CaseSensitive | Where-Object Count -gt 1)
                    $content = $null -ne $anchor -and $null -ne $wrapperLink -and $null -ne $targetLink -and
                        $duplicateIds.Count -eq 0 -and
                        $first.GetAttribute('xml:lang') -ceq 'fr' -and $copied[1].GetAttribute('xml:lang') -ceq 'it' -and
                        $first.SelectSingleNode('f:strong', $ns).GetAttribute('xml:lang') -ceq 'nl' -and
                        $container.GetAttribute('xml:lang') -ceq 'de' -and $peer.GetAttribute('xml:lang') -ceq 'es'
                    if ($role -eq 'populated') {
                        $existing = $container.SelectSingleNode("f:p[.='Target existing']", $ns)
                        $content = $content -and $null -ne $existing -and !$existing.HasAttribute('xml:lang')
                    }
                }
            }
            $entry = [pscustomobject]@{
                case = $case; run = $run; replay = [bool]$ReplayDom; exit = $code; stage = $fields['stage']
                copy = $fields['copy']; paste = $fields['paste']; neighbor = $fields['neighbor']
                undo = $fields['undo']; redo = $fields['redo']; validate = $fields['validate']; save = $fields['save']
                reopen = $fields['reopen']; hresult = $fields['hresult']; test_error = $testError; content = $content
                passed = $code -eq 0 -and $fields['result'] -eq 'pass' -and $content
            }
            Write-Host ($entry | ConvertTo-Json -Compress)
            $entry
        }
    }
    $results | Export-Csv -NoTypeInformation -Encoding utf8 -LiteralPath (Join-Path $evidence 'matrix.csv')
    $passed = $results.Count -eq $Repeat * $Kinds.Count * $Recipients.Count -and @($results | Where-Object { !$_.passed }).Count -eq 0
    if (!$passed -and !$MeasureBaseline) { throw "Structural clipboard cases failed. See $evidence." }
} finally {
    try { Complete-IsolatedFbeRuntime -Isolation $runtime -Passed $passed -PreserveContents }
    finally { if ($desktop) { $desktop.Dispose() } }
}
