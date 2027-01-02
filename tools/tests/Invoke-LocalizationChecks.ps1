# Единый быстрый набор, используемый GitHub Actions и сквозной имитацией.
[CmdletBinding()]
param([string]$BaseRef, [switch]$SkipFixtures)

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
Push-Location $root
try {
    ./tools/build/Initialize-CiUtf8.ps1
    $env:FBE_TEST_PYTHON = (Get-Command python).Source
    $arguments = @()
    if ($BaseRef -and (git ls-tree $BaseRef -- localization/catalog-registry.json)) {
        $arguments = @('--baseline-ref', $BaseRef)
    }
    $report = python -B tools/localization/weblate_bridge.py inventory @arguments | ConvertFrom-Json
    $report.warnings | ForEach-Object { Write-Warning $_ }
    if ($report.status -ne 'PASS') { throw ($report.errors -join [Environment]::NewLine) }

    pwsh -NoProfile -File ./tools/tests/test-localization-preflight.ps1 -SkipStaticTests
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    ./tools/localization/export-weblate.ps1 -Check
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    python -B tools/localization/weblate_bridge.py installer --check
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    python -B tools/tests/test_genre_catalogs.py
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    if (-not $SkipFixtures) {
        foreach ($test in @('test_weblate_bridge.py', 'test_localization_ci.py')) {
            python -B (Join-Path 'tools/tests' $test)
            if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
        }
    }
    foreach ($test in @(
        'test-localization-export.ps1',
        'test-runtime-lang-export.ps1',
        'test-localization-win32-resource-fragments.ps1',
        'test-app-localization-catalog.ps1',
        'test-fbe-main-menu-catalog.ps1',
        'test-fbe-main-menu-mnemonics.ps1',
        'test-nsis-installer-catalog.ps1',
        'test-nsis-installer-language-fallbacks.ps1',
        'test-nsis-language-pack-plan.ps1',
        'test-fbe-find-replace-ui-contract.ps1',
        'test-fbe-hotkey-export-contract.ps1',
        'test-fbv-localization-resources.ps1',
        'test-export-html-localization-resources.ps1',
        'test-export-docx-localization-resources.ps1',
        'test-export-epub-localization-resources.ps1',
        'test-import-epub-localization-resources.ps1',
        'test-fbe-settings-semantic-localization.ps1',
        'test-document-tree-viewbar-elements.ps1',
        'test-fbe-runtime-dialog-coverage.ps1',
        'test-search-preset-localization.ps1',
        'test-scripts-toolbar-customize-behavior.ps1',
        'test-runtime-interface-language-contract.ps1',
        'test-ui-localization-modern-dialog-contract.ps1'
    )) {
        pwsh -NoProfile -File (Join-Path 'tools/tests' $test)
        if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    }
}
finally { Pop-Location }
