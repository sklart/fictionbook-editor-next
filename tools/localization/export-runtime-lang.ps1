# Экспортирует production runtime-локализацию в JSON-файлы Lang/<язык>/<модуль>.json.
# Встроенные английские ресурсы остаются structural/emergency fallback.
[CmdletBinding()]
param(
    [string] $RepositoryRoot,
    [string] $OutputDirectory,
    [switch] $Clean
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

if ([string]::IsNullOrWhiteSpace($RepositoryRoot)) {
    $RepositoryRoot = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
}
else {
    $RepositoryRoot = (Resolve-Path $RepositoryRoot).Path
}

if ([string]::IsNullOrWhiteSpace($OutputDirectory)) {
    $OutputDirectory = Join-Path $RepositoryRoot 'out\localization\Lang'
}

function Read-JsonFile {
    param([Parameter(Mandatory = $true)][string] $Path)
    if (-not (Test-Path -LiteralPath $Path)) {
        throw "JSON-файл не найден: $Path"
    }
    return Get-Content -Raw -LiteralPath $Path -Encoding UTF8 | ConvertFrom-Json -AsHashtable
}

function Get-Translation {
    param(
        [Parameter(Mandatory = $true)][hashtable] $Entry,
        [Parameter(Mandatory = $true)][string] $Language,
        [Parameter(Mandatory = $true)][string] $FallbackLanguage
    )

    $translations = $Entry['translations']
    if ($translations -is [hashtable]) {
        if ($translations.ContainsKey($Language) -and -not [string]::IsNullOrWhiteSpace([string] $translations[$Language])) {
            return [string] $translations[$Language]
        }
        if ($translations.ContainsKey($FallbackLanguage) -and -not [string]::IsNullOrWhiteSpace([string] $translations[$FallbackLanguage])) {
            return [string] $translations[$FallbackLanguage]
        }
    }

    if ($Entry.ContainsKey('source') -and -not [string]::IsNullOrWhiteSpace([string] $Entry['source'])) {
        return [string] $Entry['source']
    }

    throw "У строки локализации нет перевода и fallback: $($Entry | ConvertTo-Json -Compress)"
}

function Get-ModuleName {
    param(
        [Parameter(Mandatory = $true)][string] $Key,
        [AllowNull()][object] $Component
    )

    $componentText = if ($null -ne $Component) { [string] $Component } else { '' }
    $probe = if (-not [string]::IsNullOrWhiteSpace($componentText)) { $componentText } else { $Key }

    if ($probe -like 'fbe.*' -or $probe -eq 'fbe') { return 'fbe' }
    if ($probe -like 'fbv.*' -or $probe -eq 'fbv') { return 'fbv' }
    if ($probe -like 'export-html*' -or $probe -like 'export_html*') { return 'export-html' }
    if ($probe -like 'export-docx*' -or $probe -like 'export_docx*') { return 'export-docx' }
    if ($probe -like 'export-epub*' -or $probe -like 'export_epub*') { return 'export-epub' }
    if ($probe -like 'import-epub*' -or $probe -like 'import_epub*') { return 'import-epub' }
    if ($probe -eq 'common' -or $Key -like 'common.*') { return 'common' }
    if ($probe -like 'installer.*') { return $null }

    throw "Не удалось определить runtime-модуль для ключа '$Key' (component='$componentText')."
}

$contractPath = Join-Path $RepositoryRoot 'localization\runtime\contract.json'
$registry = Read-JsonFile (Join-Path $RepositoryRoot 'localization/catalog-registry.json')
$contract = Read-JsonFile $contractPath
$runtimeSources = @($registry.sources | Where-Object { $_.component -in @('editor', 'plugins') })
$catalogs = @{}
foreach ($source in $runtimeSources) {
    $catalogs[$source.path] = Read-JsonFile (Join-Path $RepositoryRoot $source.path)
}

$fallbackLanguage = [string] $contract['fallbackLanguage']
$moduleFiles = @{}
foreach ($moduleEntry in @($contract['modules'])) {
    $moduleFiles[[string] $moduleEntry['module']] = [string] $moduleEntry['file']
}
$modules = @($moduleFiles.Keys | Sort-Object)
$languages = @($registry.languages.Keys | Sort-Object)

if ($languages -notcontains $fallbackLanguage) {
    throw "Fallback-язык '$fallbackLanguage' отсутствует в списке языков."
}

if ($Clean -and (Test-Path -LiteralPath $OutputDirectory)) {
    Remove-Item -LiteralPath $OutputDirectory -Recurse -Force
}
New-Item -ItemType Directory -Path $OutputDirectory -Force | Out-Null

$moduleStrings = @{}
foreach ($module in $modules) {
    $moduleStrings[$module] = @{}
}
$commonStrings = @{}

$seen = [Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
foreach ($source in $runtimeSources) {
    $catalog = $catalogs[$source.path]
    $strings = $catalog[$source.entries]
    foreach ($key in @($strings.Keys | Sort-Object)) {
        if ($registry.excludedKeys.Contains($key) -and $registry.excludedKeys[$key].catalog -ceq $source.path) { continue }
        if ($registry.owners.Contains($key) -and $registry.owners[$key].legacyRc2 -ceq $source.path) { continue }
        if (-not $seen.Add($key)) { throw "Повторный runtime-ключ: $key." }
        $entry = $strings[$key]
        # Catalogs may keep a scalar source label next to translation entries.
        # It is metadata, not a runtime string with a component/translations map.
        if ($entry -isnot [System.Collections.IDictionary]) {
            continue
        }
        $component = if ($entry.ContainsKey('component')) { $entry['component'] } else { $null }
        $module = Get-ModuleName -Key $key -Component $component
        if ($null -eq $module) {
            continue
        }
        if ($module -eq 'common') {
            $commonStrings[$key] = $entry
            continue
        }
        if (-not $moduleStrings.ContainsKey($module)) {
            throw "Ключ '$key' относится к модулю '$module', которого нет в contract.json."
        }
        $moduleStrings[$module][$key] = $entry
    }
}

foreach ($language in $languages) {
    $languageDir = Join-Path $OutputDirectory $language
    New-Item -ItemType Directory -Path $languageDir -Force | Out-Null

    foreach ($module in $modules) {
        $stringsForModule = [ordered] @{}
        foreach ($key in @($commonStrings.Keys | Sort-Object)) {
            if ($module -in @('export-html', 'export-docx', 'export-epub', 'import-epub')) {
                $stringsForModule[$key] = Get-Translation -Entry $commonStrings[$key] -Language $language -FallbackLanguage $fallbackLanguage
            }
        }
        foreach ($key in @($moduleStrings[$module].Keys | Sort-Object)) {
            $stringsForModule[$key] = Get-Translation -Entry $moduleStrings[$module][$key] -Language $language -FallbackLanguage $fallbackLanguage
        }

        $payload = [ordered] @{
            formatVersion = 1
            module = $module
            locale = $language
            fallbackLocale = $fallbackLanguage
            strings = $stringsForModule
        }

        $outputPath = Join-Path $languageDir $moduleFiles[$module]
        $payload | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath $outputPath -Encoding UTF8
    }
}

$genreReport = & (Join-Path $PSScriptRoot 'Invoke-WeblateBridge.ps1') -Arguments @(
    '--root', $RepositoryRoot, 'genres', '--output-directory', $OutputDirectory)
if ($LASTEXITCODE -ne 0) {
    throw ($genreReport -join [Environment]::NewLine)
}

Write-Host "Runtime JSON-локализация экспортирована."
Write-Host "  Каталог: $OutputDirectory"
Write-Host "  Языков: $($languages.Count)"
Write-Host "  Модулей: $($modules.Count)"
