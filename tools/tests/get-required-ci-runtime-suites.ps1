<# The existing workflow is the single source for these required runtime matrices. #>
[CmdletBinding()]
param(
    [string]$WorkflowPath=(Join-Path $PSScriptRoot '../../.github/workflows/build.yml'),
    [switch]$IncludeCommunity
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$workflow = Get-Content -LiteralPath $WorkflowPath -Raw
$required = [ordered]@{
    'file-close' = 'Run File Close lifecycle regression in isolated profiles'
    'scripting14' = 'Run scripting API 1.4 dialogs, clipboard and status regression'
    'scripting15' = 'Run scripting API 1.5 save and snapshot regression'
    'clipboard-ole' = 'Run real OLE Clipboard in a disposable user logon'
}
if ($IncludeCommunity) {
    $required['community-xml-search'] = 'Multiline XML search and replace'
    $required['community-xml-search-x64'] = 'Multiline XML search and replace x64'
    $required['package-docx-architecture'] = 'Verify DOCX cross-architecture matrix'
    $required['community-pvs-mshtml'] = 'Run PVS JavaScript regressions in MSHTML'
}
foreach ($id in $required.Keys) {
    $pattern = '(?ms)^      - name: ' + [regex]::Escape($required[$id]) + '\r?\n(?<step>.*?)(?=^      - |^  \w|\z)'
    $match = [regex]::Match($workflow, $pattern)
    $run = [regex]::Match($match.Groups['step'].Value, '(?ms)^        run: \|\r?\n(?<body>(?:          .*\r?\n|\r?\n)+)')
    if (!$match.Success -or !$run.Success) { throw "Missing required CI runtime matrix: $id" }
    $body = [regex]::Replace($run.Groups['body'].Value, '(?m)^          ', '').Replace("`r`n", "`n").TrimEnd() + "`n"
    $bodyOffset = $match.Groups['step'].Index + $run.Groups['body'].Index
    $sourceLine = [regex]::Matches($workflow.Substring(0, $bodyOffset), '\n').Count + 1
    [pscustomobject]@{ Id=$id; Name=$required[$id]; Command=$body; SourceLine=$sourceLine; RequiresGitHubHosted=($id -eq 'clipboard-ole'); CommunityRuntime=($id.StartsWith('community-')); PackageRuntime=($id.StartsWith('package-')) }
}
