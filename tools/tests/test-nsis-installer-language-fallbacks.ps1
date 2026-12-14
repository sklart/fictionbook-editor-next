# Проверяет полный набор значений после разворачивания fallback-макроса NSIS.
[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$output = Join-Path ([IO.Path]::GetTempPath()) "fbe-nsis-fallback-$([guid]::NewGuid().ToString('N'))"
$generated = Join-Path $output 'fallback.nsh'

function Read-LangStrings([string]$Text) {
    [regex]::Matches($Text, '(?m)^LangString (?<key>\w+) \$\{(?<lang>\w+)\} "(?<value>(?:\$\\\"|\\\n|[^"\n])*)"[\t ]*$')
}

try {
    & (Join-Path $root 'tools/localization/export-nsis-installer-fallbacks.ps1') -OutputPath $generated
    $catalog = Get-Content -Raw -Encoding UTF8 (Join-Path $root 'localization/installer-ui/catalog.json') | ConvertFrom-Json -AsHashtable
    $overrides = Get-Content -Raw -Encoding UTF8 (Join-Path $root 'localization/installer-ui/european-overrides.json') | ConvertFrom-Json -AsHashtable
    $languages = @{
        'de-DE' = 'GERMAN'; 'fr-FR' = 'FRENCH'; 'es-ES' = 'SPANISH'; 'it-IT' = 'ITALIAN'
        'pl-PL' = 'POLISH'; 'pt-PT' = 'PORTUGUESE'; 'nl-NL' = 'DUTCH'; 'cs-CZ' = 'CZECH'
        'bg-BG' = 'BULGARIAN'
    }
    if ($languages.Count -ne $overrides.locales.Count) { throw 'Неверный список европейских локалей.' }
    $text = (Get-Content -Raw -LiteralPath $generated -Encoding UTF8).Replace([string][char]13, '')
    $macroStarts = [regex]::Matches($text, '(?m)^!macro FBE_DEFINE_ENGLISH_INSTALLER_FALLBACK LanguageId$')
    $macroEnds = [regex]::Matches($text, '(?m)^!macroend$')
    if ($macroStarts.Count -ne 1 -or $macroEnds.Count -ne 1) { throw 'Неоднозначный fallback-макрос NSIS.' }
    $macro = $text.Substring($macroStarts[0].Index, $macroEnds[0].Index - $macroStarts[0].Index)
    $direct = @(Read-LangStrings ($text.Remove($macroStarts[0].Index, $macro.Length)))
    $common = @(Read-LangStrings $macro)
    if ($common.Count + $direct.Count -ne [regex]::Matches($text, '(?m)^LangString ').Count) { throw 'Структура LangString повреждена.' }
    foreach ($locale in $overrides.locales.Keys) {
        if (-not $languages.ContainsKey($locale)) { throw "Неизвестный язык $locale." }
        $language = 'LANG_' + $languages[$locale]
        $call = ('!insertmacro FBE_DEFINE_ENGLISH_INSTALLER_FALLBACK '+ [char]36 + '{' + $language + '}')
        if ([regex]::Matches($text, [regex]::Escape($call)).Count -ne 1) { throw "Нет единственного вызова макроса для $locale." }
        $actual = @{}
        foreach ($row in @($common) + @($direct | Where-Object { $_.Groups['lang'].Value -ceq $language })) {
            $key = $row.Groups['key'].Value
            if ($actual.ContainsKey($key)) { throw "Повторный LangString $locale/$key." }
            $actual[$key] = $row.Groups['value'].Value
        }
        if ($actual.Count -ne $catalog.strings.Count) { throw "Неверное число LangString для $locale." }
        foreach ($row in $catalog.strings.Values) {
            $expected = $overrides.locales[$locale][$row.nsisName] ?? $row.translations['en-US']
            if (-not $actual.ContainsKey($row.nsisName) -or $actual[$row.nsisName] -cne $expected) {
                throw "Неверный перевод или fallback для $locale/$($row.nsisName)."
            }
        }
    }
    Write-Host 'Все европейские LangString имеют ровно одно авторитетное значение.'
}
finally {
    if (Test-Path -LiteralPath $output) { [IO.Directory]::Delete($output, $true) }
}
