[CmdletBinding()]
param([string]$FbeConvertExe = (Join-Path $PSScriptRoot '../../out/Release/FBEConvertCLI.exe'))

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$exe = (Resolve-Path -LiteralPath $FbeConvertExe).Path
$scratch = Join-Path $root ('out/tests/fbe-convert/' + [guid]::NewGuid().ToString('N'))
$inputFolder = Join-Path $scratch 'Входные'
$nested = Join-Path $inputFolder 'Подкаталог'
$exportFolder = Join-Path $scratch 'Экспорт'
$importFolder = Join-Path $scratch 'Импорт'
New-Item -ItemType Directory -Force -Path $nested | Out-Null
$source = Join-Path $nested 'Книга.fb2'
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'fb2-validate-valid-smoke.fb2') -Destination $source
$sourceHash = (Get-FileHash -LiteralPath $source).Hash

$version = (& $exe --version).Trim()
if ($LASTEXITCODE -ne 0) { throw 'FBEConvert version command failed.' }
$metadata = (Get-Item -LiteralPath $exe).VersionInfo
if ($metadata.OriginalFilename -cne 'FBEConvertCLI.exe' -or
    $metadata.InternalName -cne 'FBEConvertCLI' -or
    $metadata.ProductName -cne 'FictionBook Editor Next' -or $metadata.ProductVersion -cne $version) {
    throw 'FBEConvert VERSIONINFO is inconsistent.'
}

if (-not ('FbeCliIconResources' -as [type])) {
    Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class FbeCliIconResources {
    [DllImport("shell32.dll", EntryPoint = "ExtractIconExW", CharSet = CharSet.Unicode, ExactSpelling = true)]
    public static extern uint Count(string path, int index, IntPtr large, IntPtr small, uint count);
}
'@
}
if ([FbeCliIconResources]::Count($exe, -1, [IntPtr]::Zero, [IntPtr]::Zero, 0) -ne 1) {
    throw 'FBEConvertCLI.exe must contain one terminal icon group.'
}

$helpText = (& $exe --help) -join "`n"
if ($LASTEXITCODE -ne 0 -or $helpText -notmatch 'FBEConvertCLI export') { throw 'CLI help failed.' }
foreach ($key in '--format','--recursive','--from-list','--start-index','--limit','--output','--output-file',
    '--preserve-tree','--skip-existing','--overwrite','--rename','--newer-only','--preserve-times',
    '--profile','--save-profile','--set','--epub-version','--epub-preset','--timeout','--retries',
    '--fail-fast','--dry-run','--progress-every','--detailed','--quiet','--report','--no-report','--formats','--version','--help') {
    if ($helpText -notmatch ('(?m)^  ' + [regex]::Escape($key) + '(?=\s|,)[^\r\n]*\r?\n {6}\S')) {
        throw "CLI help is missing the description for $key."
    }
}
foreach ($command in 'import','export') {
    $commandHelp = (& $exe $command --help) -join "`n"
    if ($LASTEXITCODE -ne 0 -or $commandHelp -cne $helpText) { throw "$command --help failed." }
}

$formats = & $exe --formats
if ($formats -contains 'export mht (.mht)') { throw 'MHT remains available for batch export.' }
foreach ($extension in '.mobi', '.azw', '.azw3', '.prc', '.pdb') {
    if ($formats -notcontains "import mobi ($extension)") { throw "Missing MOBI import for $extension." }
}
foreach ($line in 'import epub (.epub)', 'import fb3 (.fb3)', 'export epub (.epub)',
    'export fb3 (.fb3)', 'export docx (.docx)', 'export html (.html)') {
    if ($formats -notcontains $line) { throw "Missing conversion format: $line" }
}

if ($formats -notcontains 'export pdf (.pdf)') { throw 'Missing print PDF export.' }

& $exe export $inputFolder --recursive --output $exportFolder --preserve-tree --format epub,docx,fb3,html --dry-run
if ($LASTEXITCODE -ne 0 -or (Test-Path -LiteralPath $exportFolder)) { throw 'Dry run created output or failed.' }
$exportReport = Join-Path $scratch 'export.json'
& $exe export $inputFolder --recursive --output $exportFolder --preserve-tree --format epub,docx,fb3,html --report $exportReport
if ($LASTEXITCODE -notin 0,1) { throw "Multi-format export failed: $LASTEXITCODE, report $exportReport" }
$exportJobs = (Get-Content -LiteralPath $exportReport -Raw -Encoding utf8 | ConvertFrom-Json).jobs
if ($exportJobs.Count -ne 4 -or @($exportJobs | Where-Object status -notin success,warning).Count) {
    throw 'Expected four successful export jobs.'
}
$books = Join-Path $exportFolder 'Подкаталог'
foreach ($format in 'epub', 'docx', 'fb3') {
    $package = [IO.Compression.ZipFile]::OpenRead((Join-Path $books "Книга.$format"))
    try { if ($package.Entries.Count -lt 3) { throw "Incomplete $format package." } }
    finally { $package.Dispose() }
}
$html = Get-Content -LiteralPath (Join-Path $books 'Книга.html') -Raw -Encoding utf8
if ($html -notmatch '(?i)<html[ >]') { throw 'HTML export is missing the document element.' }

$reportLocale = [Environment]::GetEnvironmentVariable('FBE_NEXT_UI_LOCALE')
try {
    $env:FBE_NEXT_UI_LOCALE = 'ru-RU'
    $reportPath = Join-Path $scratch 'localized-report.html'
    & $exe export $source --format html --output-file (Join-Path $scratch 'localized-output.html') --report $reportPath
    if ($LASTEXITCODE -notin 0,1) { throw 'Export with a localized report failed.' }
    $reportHtml = Get-Content -LiteralPath $reportPath -Raw -Encoding utf8
    foreach ($fragment in '<html lang="ru-RU">', '<th>Исходник</th>', '<th>Результат</th>',
        '<th>Время, мс</th>', 'fb2 → html', '<colgroup>', 'data-status="success">Выполнено') {
        if (-not $reportHtml.Contains($fragment)) { throw "HTML report lost $fragment." }
    }
} finally {
    [Environment]::SetEnvironmentVariable('FBE_NEXT_UI_LOCALE', $reportLocale)
}

$profile = Join-Path $scratch 'profile.json'
$savedProfile = Join-Path $scratch 'saved-profile.json'
$profileOutput = Join-Path $scratch 'profile-output'
'{"schemaVersion":1,"converters":{"export-epub":{"EpubVersion":2},"export-html":{"HtmlFormat":4,"DocumentStructure":1}}}' |
    Set-Content -LiteralPath $profile -Encoding utf8
& $exe export $source --format epub,html --output $profileOutput --profile $profile --save-profile $savedProfile --no-report
if ($LASTEXITCODE -notin 0,1 -or
    (Get-Content -LiteralPath $profile -Raw).Trim() -cne (Get-Content -LiteralPath $savedProfile -Raw).Trim()) {
    throw 'Profile loading and saving failed.'
}
$epub2 = [IO.Compression.ZipFile]::OpenRead((Join-Path $profileOutput 'Книга.epub'))
try {
    $opf = $epub2.Entries | Where-Object FullName -Like '*.opf' | Select-Object -First 1
    $reader = [IO.StreamReader]::new($opf.Open())
    try { [xml]$package = $reader.ReadToEnd() }
    finally { $reader.Dispose() }
    if ($package.package.version -cne '2.0') { throw 'Profile was not applied to EPUB export.' }
} finally { $epub2.Dispose() }
if (!(Test-Path -LiteralPath (Join-Path $profileOutput 'Книга.html') -PathType Leaf) -or
    !(Get-ChildItem -LiteralPath $profileOutput -File -Filter 'Книга-section-*.html')) {
    throw 'Split HTML profile did not publish its index and related files.'
}

$broken = Join-Path $books 'aaa-damaged.epub'
[IO.File]::WriteAllBytes($broken, [byte[]]@(0x50, 0x4B, 3, 4))
$fb3 = Join-Path $books 'Книга.fb3'
$epub = Join-Path $books 'Книга.epub'
# Give each imported format a distinct output when both are flattened.
$distinctFb3 = Join-Path $books 'Другая.fb3'
Move-Item -LiteralPath $fb3 -Destination $distinctFb3
$existingStaging = Join-Path $scratch 'existing-staging.fb2'
$workerProfile = Join-Path $scratch 'empty-worker-profile.json'
$workerMessage = Join-Path $scratch 'worker-message'
[IO.File]::WriteAllText($existingStaging, 'protected existing worker destination')
[IO.File]::WriteAllBytes($workerProfile, [Text.Encoding]::Unicode.GetBytes('{}'))
$stagingHash = (Get-FileHash -LiteralPath $existingStaging).Hash
& $exe --worker-convert $distinctFb3 $existingStaging fb3 fb2 $workerMessage $workerProfile
if ($LASTEXITCODE -ne 5 -or (Get-FileHash -LiteralPath $existingStaging).Hash -cne $stagingHash -or
    (Get-Content -Raw -LiteralPath $workerMessage -Encoding Unicode) -notmatch 'HRESULT -(2147024816|2147024713|2147286960)\)') {
    throw 'The worker must reject an existing staged file and preserve its bytes.'
}
$lockedFb3 = Join-Path $books 'aab-locked.fb3'
$lockedEpub = Join-Path $books 'aac-locked.epub'
Copy-Item -LiteralPath $distinctFb3 -Destination $lockedFb3
Copy-Item -LiteralPath $epub -Destination $lockedEpub
$inputs = $epub,$distinctFb3,$broken,$lockedFb3,$lockedEpub
$hashes = @(Get-FileHash -LiteralPath $inputs | ForEach-Object Hash)
$importReport = Join-Path $scratch 'import.json'
$fb3Lock = [IO.File]::Open($lockedFb3, [IO.FileMode]::Open, [IO.FileAccess]::Read, [IO.FileShare]::None)
try {
    $epubLock = [IO.File]::Open($lockedEpub, [IO.FileMode]::Open, [IO.FileAccess]::Read, [IO.FileShare]::None)
    try { & $exe import $books --output $importFolder --report $importReport }
    finally { $epubLock.Dispose() }
} finally { $fb3Lock.Dispose() }
if ($LASTEXITCODE -ne 2) { throw "Expected a partially successful import: $LASTEXITCODE" }
$importJobs = (Get-Content -LiteralPath $importReport -Raw -Encoding utf8 | ConvertFrom-Json).jobs
if ($importJobs.Count -ne 5 -or $importJobs[0].status -ne 'error' -or
    @($importJobs | Where-Object status -in success,warning).Count -ne 2) {
    throw 'Damaged and locked books must be reported without stopping the later valid books.'
}
foreach ($locked in $lockedFb3,$lockedEpub) {
    $lockedJob = $importJobs | Where-Object source -CEQ $locked
    if ($lockedJob.status -ne 'error' -or $lockedJob.message -notmatch '(?m)\(32\) \(HRESULT -2147024864\)\r?$') {
        throw "A sharing violation must be reported as a file access failure: $locked"
    }
}
foreach ($leaf in 'Книга.fb2', 'Другая.fb2') {
    $settings = [Xml.XmlReaderSettings]::new()
    $settings.ValidationType = 'Schema'
    $settings.Schemas.XmlResolver = [Xml.XmlUrlResolver]::new()
    $null = $settings.Schemas.Add('http://www.gribuser.ru/xml/fictionbook/2.0',
        (Join-Path $root 'runtime/FictionBook.xsd'))
    $reader = [Xml.XmlReader]::Create((Join-Path $importFolder $leaf), $settings)
    try { while ($reader.Read()) {} }
    finally { $reader.Dispose() }
}
if ((Get-FileHash -LiteralPath $source).Hash -cne $sourceHash -or
    (Compare-Object $hashes @(Get-FileHash -LiteralPath $inputs | ForEach-Object Hash))) {
    throw 'A source file was modified during conversion.'
}
$shortSource = Join-Path $scratch 'book.fb2'
Copy-Item -LiteralPath $source -Destination $shortSource
$deepOutput = Join-Path $scratch ('d' * (232 - $scratch.Length - 1))
$temporary = Join-Path $scratch 'worker-temp'
$null = New-Item -ItemType Directory -Path $temporary
$savedTemp = $env:TEMP
$savedTmp = $env:TMP
try {
    $env:TEMP = $env:TMP = $temporary
    & $exe export $shortSource --format epub,docx,html,fb3 --output $deepOutput --no-report --quiet
    if ($LASTEXITCODE -notin 0,1) { throw "Export to a deep output folder failed: $LASTEXITCODE." }
    foreach ($extension in 'epub', 'docx', 'html', 'fb3') {
        if (!(Test-Path -LiteralPath (Join-Path $deepOutput "book.$extension") -PathType Leaf)) {
            throw "Deep output folder is missing book.$extension."
        }
    }
} finally {
    $env:TEMP = $savedTemp
    $env:TMP = $savedTmp
}
if ((Get-ChildItem -LiteralPath $scratch -Recurse -Force -Directory -Filter '.fbe-convert-*') -or
    (Test-Path -LiteralPath (Join-Path $importFolder 'aaa-damaged.fb2'))) {
    throw 'A failed job left staging or published an invalid conversion.'
}
Write-Host "FBEConvert import and export passed. Reports: $scratch"
