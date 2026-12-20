<# Ensures every built-in Search/Replace template and category can be rendered in every shipped UI language. #>
[CmdletBinding()]
param()
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$catalog = Get-Content -Raw -Encoding UTF8 -LiteralPath (Join-Path $root 'localization\app-ui\fbe-small-dialogs.json') | ConvertFrom-Json
$source = Get-Content -Raw -Encoding UTF8 -LiteralPath (Join-Path $root 'src\fbe\search\SearchPresetCatalog.cpp')
$definitions = [regex]::Matches($source, '(?m)^\s*PRESET\(([a-z0-9_]+),\s*(\w+),\s*(\w+),[^\r\n]*?,\s*(Design|Source)\),?\r?$')
$ids = @($definitions | ForEach-Object { $_.Groups[1].Value })
if ($ids.Count -ne 59 -or @($ids | Select-Object -Unique).Count -ne 59) { throw 'Expected 59 unique built-in presets.' }
$categories = @('whitespace','punctuation','typography','dashes_numbers','ocr','proofreading','names','xml_formatting','fb2_structure','links_notes','import_artifacts','diagnostics')
$keys = @('fbe.search_preset.review_only')
$legacyLocalizationIds = @{
    design_normalize_spaces = 'normalize_spaces'
    design_trim_before_punctuation = 'trim_before_punctuation'
    design_trim_leading = 'trim_leading'
    design_trim_trailing = 'trim_trailing'
    design_tabs_to_spaces = 'tabs_to_spaces'
    design_nbsp_to_space = 'nbsp_to_space'
    design_duplicate_word = 'duplicate_word'
    design_repeated_punctuation = 'repeated_punctuation'
}
foreach($definition in $definitions) {
    $id = $definition.Groups[1].Value
    $localizedId = if($legacyLocalizationIds.ContainsKey($id)) { $legacyLocalizationIds[$id] } else { $id }
    $keys += "fbe.search_preset.$localizedId.name", "fbe.search_preset.$localizedId.description"
    foreach ($suffix in @('name', 'description')) {
        $key = "fbe.search_preset.$localizedId.$suffix"
        $context = $catalog.strings.$key.presetContext
        if ($context.id -cne $id -or $context.category -cne $definition.Groups[2].Value -or
            $context.safety -cne $definition.Groups[3].Value -or $context.view -cne $definition.Groups[4].Value) {
            throw "Incorrect context for built-in preset: $key"
        }
    }
}
foreach($category in $categories) { $keys += "fbe.search_preset.category.$category" }
foreach($key in $keys | Select-Object -Unique) {
    $entry = $catalog.strings.PSObject.Properties[$key]
    if($null -eq $entry) { throw "Missing preset localization key: $key" }
    foreach($language in $catalog.targetLanguages) {
        if([string]::IsNullOrWhiteSpace([string]$entry.Value.translations.$language)) { throw "Empty $language translation for $key" }
        if ($key -match '\.(name|description)$' -and $language -ne 'en-US') {
            $translation = [string]$entry.Value.translations.$language
            if ($translation -ceq [string]$entry.Value.translations.'en-US' -or
                $translation -match '^(Search template|Шаблон поиска|Поиск|Шаблон пошуку|Пошук|Suchvorlage|Modèle de recherche|Plantilla de búsqueda|Modello di ricerca|Szablon wyszukiwania|Modelo de pesquisa|Zoeksjabloon|Vyhledávací šablona|Шаблон за търсене)\s*:') {
                throw "Placeholder for $language/$key"
            }
        }
    }
}
foreach ($category in $categories) {
    $translations = $catalog.strings."fbe.search_preset.category.$category".translations
    foreach ($language in $catalog.targetLanguages) {
        $label = [string]$translations.$language
        if ($label -match '^(Search template|Шаблон поиска|Шаблон пошуку|Suchvorlage|Modèle de recherche|Plantilla de búsqueda|Modello di ricerca|Szablon wyszukiwania|Modelo de pesquisa|Zoeksjabloon|Vyhledávací šablona|Шаблон за търсене)') { throw "Category label still has a template prefix: $language/$category" }
    }
}
Write-Host "Search preset localization contract passed ($($ids.Count) built-ins, $($keys.Count) strings)."
