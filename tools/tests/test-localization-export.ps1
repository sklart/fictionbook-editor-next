# Адресная проверка внешней команды и детерминированности экспорта Weblate.
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$export = Join-Path $root 'tools/localization/export-weblate.ps1'
$output = Join-Path ([IO.Path]::GetTempPath()) "fbe-weblate-export-$([guid]::NewGuid().ToString('N'))"
try {
    & $export -OutputDirectory $output | Out-Host
    if ($LASTEXITCODE -ne 0) { throw 'Экспорт Weblate завершился ошибкой.' }
    & $export -OutputDirectory $output -Check | Out-Host
    if ($LASTEXITCODE -ne 0) { throw 'Повторный экспорт Weblate не совпал.' }

    $manifest = Get-Content -Raw -Encoding UTF8 (Join-Path $output 'manifest.json') | ConvertFrom-Json
    if ($manifest.sourceLanguage -cne 'en-US' -or @($manifest.languages.PSObject.Properties).Count -ne 12) {
        throw 'Некорректный исходный язык или список языков Weblate.'
    }
    foreach ($locale in $manifest.languages.PSObject.Properties.Name) {
        foreach ($component in $manifest.components.PSObject.Properties.Name) {
            $data = Get-Content -Raw -Encoding UTF8 (Join-Path $output "$component/$locale.json") | ConvertFrom-Json -AsHashtable
            $usesGenreFallback = $component -eq 'genres' -and $locale -notin @('en-US', 'ru-RU', 'uk-UA')
            if (-not $data.Count -and -not $usesGenreFallback) { throw "Пустой экспорт $component/$locale." }
        }
        $editor = Get-Content -Raw -Encoding UTF8 (Join-Path $output "editor/$locale.json") | ConvertFrom-Json -AsHashtable
        if (-not $editor['fbe.document.new_history']) { throw "Нет fbe.document.new_history для $locale." }
    }
}
finally {
    if (Test-Path -LiteralPath $output) { [IO.Directory]::Delete($output, $true) }
}
Write-Host 'Экспорт Weblate прошёл проверку.'
