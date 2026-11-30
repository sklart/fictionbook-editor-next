[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$sourceViewSession = Get-Content -Raw -LiteralPath (Join-Path $repoRoot 'src\fbe\source\SourceViewSession.cpp')
$smoke = Get-Content -Raw -LiteralPath (Join-Path $repoRoot 'tools\tests\scintilla-smoke.cpp')

$clear = $sourceViewSession.IndexOf('SendMessage(SCI_CLEARALL)')
$lines = $sourceViewSession.IndexOf('SendMessage(SCI_ALLOCATELINES, lineCount)')
$append = $sourceViewSession.IndexOf('SendMessage(SCI_APPENDTEXT')
if ($clear -lt 0 -or $lines -le $clear -or $append -le $lines) {
    throw 'SCI_ALLOCATELINES должен вызываться после очистки и до bulk append Source.'
}
if ($smoke -notmatch 'allocate-lines-benchmark' -or $smoke -notmatch 'SCI_ALLOCATELINES') {
    throw 'Scintilla smoke не содержит benchmark SCI_ALLOCATELINES.'
}

Write-Host 'Source line-index preallocation contract passed.'
