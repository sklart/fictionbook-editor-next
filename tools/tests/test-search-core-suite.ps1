<# Post-build search and regular-expression regression suite. #>
[CmdletBinding()]
param(
    [ValidateSet('Debug','Release')][string]$Configuration = 'Release',
    [string]$PlatformToolset = 'v143',
    [ValidateSet('Win32','x64')][string]$Platform = 'Win32',
    [Parameter(Mandatory)][string]$FbeExe
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
function Invoke-Test([string]$Name, [hashtable]$TestArguments = @{}) {
    $testPath = Join-Path $PSScriptRoot $Name
    & $testPath @TestArguments
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}
Invoke-Test 'test-search-session.ps1' -TestArguments @{ Platform = $Platform }
Invoke-Test 'test-literal-search-mshtml-differential.ps1' -TestArguments @{ Platform = $Platform }
Invoke-Test 'test-search-document-adapter-mshtml.ps1' -TestArguments @{ Configuration = $Configuration; Platform = $Platform; PlatformToolset = $PlatformToolset }
Invoke-Test 'test-search-typographic-spaces-runtime.ps1' -TestArguments @{
    FbeExe = $FbeExe
    ArtifactDirectory = Join-Path $root 'out/tests/search-typographic-spaces'
}
Invoke-Test 'test-soft-hyphens-runtime.ps1' -TestArguments @{ FbeExe = $FbeExe; IncludeClipboard = $true; CheckProfileTransfer = $true; ArtifactDirectory = Join-Path $root 'out/tests/soft-hyphens' }
Invoke-Test 'test-search-preset-store.ps1' -TestArguments @{ PlatformToolset = $PlatformToolset; Platform = $Platform }
Invoke-Test 'test-search-preset-catalog.ps1' -TestArguments @{ Configuration = $Configuration; Platform = $Platform; UsePreparedPcre2 = $true; PlatformToolset = $PlatformToolset }
Invoke-Test 'test-search-preset-design-fixtures.ps1' -TestArguments @{ Configuration = $Configuration; Platform = $Platform; PlatformToolset = $PlatformToolset }
Invoke-Test 'test-search-preset-source-scintilla.ps1' -TestArguments @{ FbeExe = $FbeExe; PlatformToolset = $PlatformToolset; Platform = $Platform }
Invoke-Test 'test-search-preset-preview.ps1'
Invoke-Test 'test-search-preset-live-refresh.ps1'
Invoke-Test 'test-search-templates-panel-contract.ps1'
Invoke-Test 'test-search-templates-pin-rendering.ps1'
Invoke-Test 'test-search-templates-open-runtime.ps1' -TestArguments @{ FbeExe = $FbeExe }
Invoke-Test 'test-regex-help-formatting.ps1'
Invoke-Test 'test-regex-help-markdown.ps1'
Invoke-Test 'test-regex-help-html.ps1'
Invoke-Test 'test-regex-help-runtime.ps1' -TestArguments @{ FbeExe = $FbeExe }
Invoke-Test 'test-regex-help-escape.ps1'
Invoke-Test 'test-regex-quick-reference-runtime.ps1' -TestArguments @{ PlatformToolset = $PlatformToolset; Platform = $Platform }
Invoke-Test 'test-regex-quick-reference-popup.ps1'
Invoke-Test 'test-regex-quick-reference-catalog.ps1'
Invoke-Test 'test-regex-quick-reference-insertion.ps1'
Invoke-Test 'test-search-preset-nbsp.ps1'
Invoke-Test 'test-fbe-find-replace-selection-seed.ps1'
Invoke-Test 'test-fbe-find-replace-ui-contract.ps1'
Invoke-Test 'test-pcre2-match-loop.ps1' -TestArguments @{ Configuration = $Configuration; Platform = $Platform; UsePreparedPcre2 = $true; PlatformToolset = $PlatformToolset }
Write-Host 'Search Core suite passed.'
