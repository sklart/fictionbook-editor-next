<#
.SYNOPSIS
Генерирует fallback и стартовые европейские переводы продуктовых строк NSIS.

.DESCRIPTION
NSIS требует определения каждого LangString в каждой подключённой языковой
таблице и не подставляет английскую строку автоматически. Скрипт читает
базовый English.nsh и создаёт generated include для девяти европейских языков
мастера установки. Затем поверх английского fallback накладываются стартовые
переводы видимых продуктовых строк из localization\installer-ui\european-overrides.json.
Файл JSON остаётся удобной точкой последующей вычитки через Weblate.
#>
[CmdletBinding()]
param(
    [string]$OutputPath,
    [string]$EnglishPath,
    [string]$OverridePath
)

$ErrorActionPreference = "Stop"

$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
if (-not $EnglishPath) { $EnglishPath = Join-Path $repoRoot "packaging\nsis\Installer\Localization\English.nsh" }
if (-not $OverridePath) { $OverridePath = Join-Path $repoRoot "localization\installer-ui\european-overrides.json" }
if ([string]::IsNullOrWhiteSpace($OutputPath)) {
    $OutputPath = Join-Path $repoRoot "packaging\nsis\Installer\Generated\EuropeanFallback.generated.nsh"
}

$englishLines = Get-Content -LiteralPath $englishPath -Encoding UTF8
$blocks = [ordered]@{}
$stringLines = New-Object System.Collections.Generic.List[string]
for ($index = 0; $index -lt $englishLines.Count; $index++) {
    $line = $englishLines[$index]
    if ($line -notmatch '^\s*(?:LicenseLangString|LangString)\s+(?<name>\S+)') {
        continue
    }

    # В NSIS строка может продолжаться на следующей строке обратной косой
    # чертой. Сохраняем такой блок целиком, иначе следующая директива будет
    # ошибочно воспринята как часть незакрытого LangString.
    $name = $Matches['name']
    if ($blocks.Contains($name)) { throw "Повторная строка NSIS: $name." }
    $block = [Collections.Generic.List[string]]::new()
    $block.Add($line)
    while ($line.TrimEnd().EndsWith('\')) {
        $index++
        if ($index -ge $englishLines.Count) {
            throw "Незавершённая многострочная строка NSIS в $englishPath."
        }

        $line = $englishLines[$index]
        $block.Add($line)
    }
    $blocks[$name] = $block
    $stringLines.AddRange($block)
}
if ($stringLines.Count -eq 0) {
    throw "В $englishPath не найдены English LangString для fallback."
}

if (-not (Test-Path -LiteralPath $overridePath -PathType Leaf)) {
    throw "Не найден каталог стартовых переводов NSIS: $overridePath"
}

$overrides = Get-Content -Raw -LiteralPath $overridePath -Encoding UTF8 | ConvertFrom-Json
$languageIds = [ordered]@{
    "de-DE" = "GERMAN"
    "fr-FR" = "FRENCH"
    "es-ES" = "SPANISH"
    "it-IT" = "ITALIAN"
    "pl-PL" = "POLISH"
    "pt-PT" = "PORTUGUESE"
    "nl-NL" = "DUTCH"
    "cs-CZ" = "CZECH"
    "bg-BG" = "BULGARIAN"
}

# Строки с хотя бы одним override разрешаются отдельно для каждого языка.
# Полный блок продолжения переносится вместе с LangString.
$overrideNames = [Collections.Generic.HashSet[string]]::new([StringComparer]::Ordinal)
foreach ($locale in $languageIds.Keys) {
    $section = $overrides.locales.PSObject.Properties[$locale]
    if ($null -eq $section) { throw "В $overridePath отсутствует секция $locale." }
    foreach ($entry in $section.Value.PSObject.Properties) {
        $name = $entry.Name
        if (-not $blocks.Contains($name) -or $blocks[$name][0] -notmatch '^\s*LangString\s') {
            throw "Стартовый перевод $locale ссылается на неизвестную NSIS-строку $name."
        }
        $value = $entry.Value
        if ($value -isnot [string] -or [string]::IsNullOrWhiteSpace($value) -or
            ($value -replace '\$\\[rnt"''\\]|\$\$|\$\{\w+\}|\$\([\w.-]+\)|\$\w+', '') -match '["$\r\n]' -or
            $value.EndsWith('\')) {
            throw "Недопустимый литерал NSIS: $locale/$name."
        }
        [void]$overrideNames.Add($name)
    }
}

$lines = New-Object System.Collections.Generic.List[string]
$lines.Add("; Английский fallback продуктовых строк для дополнительных языков NSIS.")
$lines.Add("; Сгенерировано из Localization\\English.nsh.")
$lines.Add("; Не редактируйте вручную: запускайте tools/localization/export-nsis-installer-fallbacks.ps1.")
$lines.Add("")
$lines.Add("!macro FBE_DEFINE_ENGLISH_INSTALLER_FALLBACK LanguageId")
foreach ($name in $blocks.Keys) {
    if ($overrideNames.Contains($name)) { continue }
    foreach ($line in $blocks[$name]) {
        $lines.Add(($line -replace '\$\{LANG_ENGLISH\}', '${LanguageId}'))
    }
}
$lines.Add("!macroend")
$lines.Add("")

$languages = @("GERMAN", "FRENCH", "SPANISH", "ITALIAN", "POLISH", "PORTUGUESE", "DUTCH", "CZECH", "BULGARIAN")
foreach ($language in $languages) {
    $lines.Add("!insertmacro FBE_DEFINE_ENGLISH_INSTALLER_FALLBACK `${LANG_$language}")
}

$lines.Add("")
$lines.Add("; Стартовые переводы видимых product strings из localization\\installer-ui\\european-overrides.json.")
foreach ($locale in $languageIds.Keys) {
    $localeOverrides = $overrides.locales.PSObject.Properties[$locale]
    if ($null -eq $localeOverrides) {
        throw "В $overridePath отсутствует секция $locale."
    }

    foreach ($entry in $localeOverrides.Value.PSObject.Properties) {
        $name = $entry.Name
        $value = [string]$entry.Value
        $lines.Add(('LangString {0} ${{LANG_{1}}} "{2}"' -f $name, $languageIds[$locale], $value))
    }
    foreach ($name in $blocks.Keys) {
        if (-not $overrideNames.Contains($name) -or $localeOverrides.Value.PSObject.Properties[$name]) { continue }
        foreach ($line in $blocks[$name]) {
            $lines.Add(($line -replace '\$\{LANG_ENGLISH\}', ('${LANG_' + $languageIds[$locale] + '}')))
        }
    }
}

New-Item -ItemType Directory -Path (Split-Path -Parent $OutputPath) -Force | Out-Null
[IO.File]::WriteAllText($OutputPath, ($lines -join "`n") + "`n", [Text.UTF8Encoding]::new($false))

Write-Host "English fallback для дополнительных языков NSIS подготовлен."
Write-Host "  Файл: $OutputPath"
Write-Host "  Строк: $($stringLines.Count)"
Write-Host "  Языков: $($languages.Count)"
