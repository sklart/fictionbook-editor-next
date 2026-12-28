[CmdletBinding()]
param()

$ErrorActionPreference = "Stop"

$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$installerDir = Join-Path $repoRoot "packaging\nsis\Installer"
$makeInstallerBat = Join-Path $installerDir "MakeInstaller.bat"
$makeInstallerNsi = Join-Path $installerDir "MakeInstaller.nsi"
$buildInstallerPs1 = Join-Path $PSScriptRoot "build-installer.ps1"
$languageFallbackGenerator = Join-Path $repoRoot "tools\localization\export-nsis-installer-fallbacks.ps1"
$legacyInputDir = Join-Path $installerDir "Input"

if (Test-Path -LiteralPath $legacyInputDir) {
    throw "Исторический каталог NSIS input больше не должен существовать: $legacyInputDir"
}

$batText = Get-Content -Raw -LiteralPath $makeInstallerBat
if ($batText -notmatch [regex]::Escape('tools\build\build-installer.ps1')) {
    throw "MakeInstaller.bat должен делегировать сборку tools\\build\\build-installer.ps1."
}

if ($batText -match 'LegacyInput') {
    throw "MakeInstaller.bat всё ещё ссылается на LegacyInput, хотя этот fallback уже удалён."
}

$nsiText = Get-Content -Raw -LiteralPath $makeInstallerNsi
$buildText = Get-Content -Raw -LiteralPath $buildInstallerPs1
if ($buildText -notmatch [regex]::Escape("Join-Path `$repoRoot 'out\package\InstallerInput'") -or
    $buildText -notmatch [regex]::Escape("'prepare-installer.ps1') -CoreDirectory `$CoreDirectory -IntegrationDirectory `$IntegrationDirectory -OutputDirectory `$OutputDirectory") -or
    $buildText -notmatch [regex]::Escape('(Resolve-Path -LiteralPath $OutputDirectory).Path') -or
    $buildText -notmatch [regex]::Escape('$compilerInput = $inputPath') -or
    $buildText -notmatch [regex]::Escape('New-Item -ItemType Junction -Path $aliasPath -Target $inputPath') -or
    $buildText -notmatch [regex]::Escape('$compilerInput = $inputAlias') -or
    $buildText -notmatch [regex]::Escape('"/DINPUTDIR=$compilerInput"') -or
    $buildText -notmatch [regex]::Escape("`$arguments += 'MakeInstaller.nsi'")) {
    throw "build-installer.ps1 должен передавать NSIS подготовленный InstallerInput через /DINPUTDIR."
}
if ($nsiText -notmatch [regex]::Escape('!ifndef INPUTDIR') -or
    $nsiText -notmatch [regex]::Escape('${INPUTDIR}\FBE.exe')) {
    throw "MakeInstaller.nsi должен принимать INPUTDIR и устанавливать из него обязательные файлы."
}

if ($nsiText -notmatch [regex]::Escape('!define MUI_STARTMENUPAGE_DEFAULTFOLDER "${PRODUCT_NAME}"')) {
    throw "Папка меню Пуск по умолчанию должна называться FictionBook Editor Next без номера версии."
}

if ($nsiText -notmatch 'Windows 7 compatible') {
    throw "MakeInstaller.nsi должен маркировать единый Windows 7-compatible установщик."
}

if ($nsiText -notmatch [regex]::Escape('SetOutPath "$INSTDIR\Lang\Shell"') -or
    $nsiText -notmatch [regex]::Escape('File "${INPUTDIR}\Lang\Shell\FBVVerbResources.dll"')) {
    throw "MakeInstaller.nsi должен устанавливать MUI-host shell-команды в Lang\\Shell."
}
if ($nsiText -notmatch [regex]::Escape('SetOutPath "$INSTDIR\Plugins"') -or
    $nsiText -notmatch [regex]::Escape('File "${INPUTDIR}\Plugins\plugins.json"')) {
    throw "MakeInstaller.nsi должен устанавливать манифест bundled plug-ins в Plugins\\plugins.json."
}
foreach ($name in @('ExportHTML.dll', 'ExportDOCX.dll', 'ExportEPUB.dll', 'ImportEPUB.dll', 'ImportEPUBLunaSVG.dll', 'ImportFB3.dll', 'ExportFB3.dll', 'ImportMOBI.dll', 'mobi.dll', 'ExportPDF.dll', 'cairo-2.dll')) {
    if ($nsiText -notmatch [regex]::Escape(('File "${INPUTDIR}\Plugins\' + $name + '"'))) {
        throw "MakeInstaller.nsi должен устанавливать $name в Plugins."
    }
}
if ($nsiText -notmatch '(?m)^\s*Section \$\(Plugin_ImportEPUB\) ImportEPUB_Plugin_id\r?\n\s*SectionIn RO\b') {
    throw 'ImportMOBI requires ImportEPUB in every installer selection.'
}
foreach ($name in @('FBEConvertCLI.exe', 'FB3Schemas\fb3_body.xsd', 'FB3Schemas\fb3_descr.xsd',
    'FB3Schemas\fb3_descr_classes.xsd', 'FB3Schemas\fb3_general.xsd', 'FB3Schemas\fb3_links.xsd', 'FB3Schemas\fb3_relations.xsd', 'FB3Schemas\license.txt')) {
    if ($nsiText -notmatch [regex]::Escape(('File "${INPUTDIR}\' + $name + '"'))) {
        throw "MakeInstaller.nsi должен устанавливать $name."
    }
}
foreach ($obsolete in 'ExportDOCXBatch.exe', 'ExportEPUBBatch.exe', 'ImportEPUBBatch.exe', 'ImportFB3Batch.exe', 'ExportFB3Batch.exe', 'FBEConvert.exe') {
    if ($nsiText.Contains(('File "${INPUTDIR}\' + $obsolete + '"')) -or
        !$nsiText.Contains(('Delete "$INSTDIR\' + $obsolete + '"'))) {
        throw "Установщик должен удалить устаревший $obsolete при обновлении."
    }
}
if ($nsiText -match [regex]::Escape('Section /o "Legacy COM compatibility"')) {
    throw "MakeInstaller.nsi больше не должен предлагать компонент Legacy COM compatibility."
}
if ($nsiText -notmatch [regex]::Escape('@$INSTDIR\Lang\Shell\FBVVerbResources.dll,-109;v2')) {
    throw "MUIVerb shell-команды должен ссылаться на модуль в Lang\\Shell."
}
if ($nsiText -notmatch [regex]::Escape('SetOutPath "$INSTDIR\Themes"') -or
    $nsiText -notmatch [regex]::Escape('File /r ${INPUTDIR}\Themes\*.*')) {
    throw "MakeInstaller.nsi должен устанавливать поставляемые темы в Themes."
}

$mainSection = [regex]::Match($nsiText, '(?ms)^Section\s+[^\r\n]+\s+MainSection_id\s*$\r?\n(?<body>.*?)^SectionEnd\b').Groups['body'].Value
$helpInstall = '(?m)^\s*SetOutPath "\$INSTDIR\\Help"[^\S\r\n]*\r?\n\s*SetOverwrite on[^\S\r\n]*\r?\n\s*File /r "\$\{INPUTDIR\}\\Help\\\*\.\*"'
if ($mainSection -notmatch '(?m)^\s*SectionIn RO\b' -or $mainSection -notmatch $helpInstall -or
    [regex]::Matches($nsiText, '(?im)^\s*File\b[^\r\n]*\$\{INPUTDIR\}\\Help(?:\\|")').Count -ne 1) {
    throw 'Обязательная секция MainSection_id должна обновлять все файлы справки одним набором инструкций.'
}
$uninstallSection = [regex]::Match($nsiText, '(?ims)^Section\s+"?Uninstall"?[^\r\n]*\r?\n(?<body>.*?)^SectionEnd\b').Groups['body'].Value
if ($uninstallSection -notmatch '(?m)^\s*RMDir /r "\$INSTDIR\\Help"\s*$') {
    throw 'Деинсталлятор должен удалять установленный каталог Help.'
}

foreach ($language in @("English", "Russian", "Ukrainian", "German", "French", "Spanish", "Italian", "Polish", "Portuguese", "Dutch", "Czech", "Bulgarian")) {
    if ($nsiText -notmatch [regex]::Escape('!insertmacro MUI_LANGUAGE "' + $language + '"')) {
        throw "MakeInstaller.nsi должен подключать язык мастера установки: $language."
    }
}

if ($buildText -notmatch [regex]::Escape('export-nsis-installer-fallbacks.ps1')) {
    throw "build-installer.ps1 должен генерировать fallback продуктовых строк для дополнительных языков NSIS."
}
if ($nsiText -notmatch [regex]::Escape('!include "Generated\EuropeanFallback.generated.nsh"')) {
    throw "MakeInstaller.nsi должен подключать generated fallback дополнительных языков NSIS."
}
if (-not (Test-Path -LiteralPath $languageFallbackGenerator)) {
    throw "Не найден генератор fallback продуктовых строк NSIS: $languageFallbackGenerator"
}

$createReleaseText = Get-Content -Raw -LiteralPath (Join-Path $PSScriptRoot "create-release.ps1")
if ($createReleaseText -match [regex]::Escape('/DFBE_WIN7_BUILD=1')) {
    throw "Единый installer не должен получать специальный Win7 build flag."
}

Write-Host "Проверка структуры NSIS-контура прошла успешно."
