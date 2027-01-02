# Сверяет все runtime-строки и их модули с каталогами и контрактом.
[CmdletBinding()]
param([string]$RepositoryRoot = (Join-Path $PSScriptRoot '../..'))

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath $RepositoryRoot).Path
$temp = Join-Path ([IO.Path]::GetTempPath()) "fbe-lang-$([guid]::NewGuid().ToString('N'))"
function Read-Json([string]$Path) {
    Get-Content -Raw -LiteralPath $Path -Encoding UTF8 | ConvertFrom-Json -AsHashtable
}

try {
    & (Join-Path $root 'tools/localization/export-runtime-lang.ps1') -RepositoryRoot $root -OutputDirectory $temp
    $registry = Read-Json (Join-Path $root 'localization/catalog-registry.json')
    $contract = Read-Json (Join-Path $root 'localization/runtime/contract.json')
    $plugins = @('export-html', 'export-docx', 'export-epub', 'import-epub')
    $modules = @{}
    foreach ($module in $contract.modules) { $modules[$module.module] = @{} }
    foreach ($spec in $registry.sources) {
        if ($spec.component -notin @('editor', 'plugins')) { continue }
        $catalog = Read-Json (Join-Path $root $spec.path)
        foreach ($pair in $catalog[$spec.entries].GetEnumerator()) {
            $key = $pair.Key
            if ($registry.owners[$key].legacyRc2 -ceq $spec.path -or $registry.excludedKeys[$key].catalog -ceq $spec.path) { continue }
            $token = ($key -split '\.', 2)[0].Replace('_', '-')
            $destinations = if ($token -eq 'common') { $plugins } else { @($token) }
            foreach ($destination in $destinations) {
                if (-not $modules.ContainsKey($destination) -or $modules[$destination].ContainsKey($key)) {
                    throw "Неоднозначный ожидаемый модуль $destination для $key."
                }
                $modules[$destination][$key] = $pair.Value
            }
        }
    }

    $fallback = $contract.fallbackLanguage
    if ($fallback -cne $registry.sourceLanguage) { throw 'Изменился исходный язык fallback.' }
    if (@(Get-ChildItem -LiteralPath $temp -Directory).Count -ne $registry.languages.Count) { throw 'Неверное число локалей Lang.' }
    $manifest = Read-Json (Join-Path $root 'packaging/package-manifest.json')
    foreach ($locale in $registry.languages.Keys) {
        $expectedFiles = @($contract.modules.file) + @($manifest.core.genreLocaleFiles)
        $actualFiles = @(Get-ChildItem -LiteralPath (Join-Path $temp $locale) -File | Select-Object -ExpandProperty Name)
        if (Compare-Object $actualFiles $expectedFiles -CaseSensitive) { throw "Неверный состав Lang для $locale." }
        foreach ($module in $contract.modules) {
            $path = Join-Path $temp "$locale/$($module.file)"
            $actual = Read-Json $path
            $rows = $modules[$module.module]
            if ($actual.formatVersion -ne 1 -or $actual.module -cne $module.module -or
                $actual.locale -cne $locale -or $actual.fallbackLocale -cne $fallback -or
                $actual.strings -isnot [System.Collections.IDictionary] -or $actual.strings.Count -ne $rows.Count) {
                throw "Неверная структура runtime-файла $path."
            }
            foreach ($key in $rows.Keys) {
                $entry = $rows[$key]
                $expected = @($entry.translations[$locale], $entry.translations[$fallback], $entry.source) |
                    Where-Object { -not [string]::IsNullOrWhiteSpace($_) } | Select-Object -First 1
                if (-not $expected -or -not $actual.strings.Contains($key) -or $actual.strings[$key] -cne $expected) {
                    throw "Производное значение $path / $key не соответствует каталогу и fallback."
                }
            }
        }
    }
    foreach ($key in @('fbe.document.new_history', 'fbe.toolbar.strikethrough', 'fbe.settings.source.code_display')) {
        if (-not $modules.fbe.ContainsKey($key)) { throw "В каталоге FBE отсутствует обязательный ключ $key." }
    }
    Write-Host 'Все runtime-значения соответствуют авторитетным каталогам и модулям.'
}
finally {
    if (Test-Path -LiteralPath $temp) { [IO.Directory]::Delete($temp, $true) }
}
