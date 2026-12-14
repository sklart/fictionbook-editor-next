# Сверяет все значения редактора и плагинов с production-генератором Lang.
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$projection = Join-Path $root 'localization/weblate'
$output = Join-Path ([IO.Path]::GetTempPath()) "fbe-lang-equivalence-$([guid]::NewGuid().ToString('N'))"
$manifest = Get-Content -Raw -Encoding UTF8 (Join-Path $projection 'manifest.json') | ConvertFrom-Json -AsHashtable
$contract = Get-Content -Raw -Encoding UTF8 (Join-Path $root 'localization/runtime/contract.json') | ConvertFrom-Json -AsHashtable

try {
    & (Join-Path $root 'tools/localization/export-runtime-lang.ps1') -OutputDirectory $output
    foreach ($locale in $manifest.languages.Keys) {
        $actual = @{}
        foreach ($module in $contract.modules) {
            $data = Get-Content -Raw -Encoding UTF8 (Join-Path $output "$locale/$($module.file)") | ConvertFrom-Json -AsHashtable
            if ($data.locale -cne $locale -or $data.fallbackLocale -cne $manifest.sourceLanguage) {
                throw "Неверная локаль или fallback в $locale/$($module.file)."
            }
            foreach ($key in $data.strings.Keys) {
                if ($actual.ContainsKey($key) -and $actual[$key] -cne $data.strings[$key]) {
                    throw "$locale/$key имеет разные значения в модулях Lang."
                }
                $actual[$key] = $data.strings[$key]
            }
        }
        foreach ($component in @('editor', 'plugins')) {
            $expected = Get-Content -Raw -Encoding UTF8 (Join-Path $projection "$component/$locale.json") | ConvertFrom-Json -AsHashtable
            foreach ($key in $expected.Keys) {
                if (-not $actual.ContainsKey($key) -or $actual[$key] -cne $expected[$key]) {
                    throw "$component/$locale/$key расходится с Lang."
                }
                $actual.Remove($key)
            }
        }
        if ($actual.Count) { throw "В файлах Weblate отсутствуют ключи $($locale): $($actual.Keys -join ', ')." }
    }
    Write-Host 'Все экспортированные значения Editor и Plugins совпали с production Lang.'
}
finally {
    if (Test-Path -LiteralPath $output) { [IO.Directory]::Delete($output, $true) }
}
