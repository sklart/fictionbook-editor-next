<#
.SYNOPSIS
Проверяет читаемость описаний компонентов на странице NSIS.

.DESCRIPTION
Компактная страница компонентов оставляет широкое дерево выбора. Скрипт
контролирует увеличение поля описания и длину строк всех базовых локалей,
чтобы текст не обрезался внизу страницы.
#>
[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$installerPath = Join-Path $repoRoot 'packaging\nsis\Installer\MakeInstaller.nsi'
$installerText = Get-Content -Raw -LiteralPath $installerPath -Encoding UTF8

foreach ($fragment in @(
    '!define MUI_PAGE_CUSTOMFUNCTION_SHOW ComponentsPageShow',
    'Function ComponentsPageShow',
    'GetDlgItem $0 $HWNDPARENT 1043',
    'IntOp $4 $4 + 16'
)) {
    if ($installerText.IndexOf($fragment, [StringComparison]::Ordinal) -lt 0) {
        throw "Не настроена увеличенная область описания компонентов: $fragment"
    }
}

$catalogPath = Join-Path $repoRoot 'localization\installer-ui\catalog.json'
$catalog = Get-Content -Raw -LiteralPath $catalogPath -Encoding UTF8 | ConvertFrom-Json
$scriptDescriptions = $catalog.strings.'nsis.DESC_Scripts'.translations
$baseLocales = @{
    'English.nsh' = 'en-US'
    'Russian.nsh' = 'ru-RU'
    'Ukrainian.nsh' = 'uk-UA'
}

foreach ($entry in $baseLocales.GetEnumerator()) {
    $path = Join-Path $repoRoot (Join-Path 'packaging\nsis\Installer\Localization' $entry.Key)
    $lines = Get-Content -LiteralPath $path -Encoding UTF8
    $descriptions = @($lines | Where-Object { $_ -match '^LangString DESC_' })
    if ($descriptions.Count -eq 0) {
        throw "В $path не найдены описания компонентов."
    }

    foreach ($line in $descriptions) {
        if ($line -notmatch '^LangString\s+(?<name>\S+)\s+\$\{[^}]+\}\s+"(?<value>.*)"$') {
            throw "Некорректная строка описания компонентов в ${path}: $line"
        }
        if ($Matches.value.Length -gt 100) {
            throw "Описание $($Matches.name) в $path слишком длинное ($($Matches.value.Length) символов)."
        }
    }

    $scriptsLines = @($descriptions | Where-Object { $_ -match '^LangString DESC_Scripts\s+' })
    $expected = $scriptDescriptions.($entry.Value)
    if ([string]::IsNullOrWhiteSpace($expected) -or $scriptsLines.Count -ne 1 -or
        $scriptsLines[0] -cnotmatch '^LangString\s+DESC_Scripts\s+\$\{[^}]+\}\s+"(?<value>.*)"$' -or
        $Matches.value -cne $expected) {
        throw "Описание набора скриптов в $path не совпадает с каталогом ($($entry.Value))."
    }
}

Write-Host 'Проверка описаний страницы компонентов NSIS прошла успешно.'
