[CmdletBinding()] param([ValidateSet('Win32','x64')][string]$Platform = 'Win32', [string]$Configuration = 'Release', [string]$RuntimeDirectory, [string]$ConvertExecutable, [ValidateRange(1,20)][int]$RepeatCount = 1)
$ErrorActionPreference = 'Stop'; $root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
if (-not $RuntimeDirectory) { $RuntimeDirectory = Join-Path $root $(if ($Platform -eq "x64") { "out\x64\$Configuration" } else { "out\$Configuration" }) }
if (-not $ConvertExecutable) { $ConvertExecutable = Join-Path $RuntimeDirectory "FBEConvertCLI.exe" }
$batch = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($ConvertExecutable)
if (-not (Test-Path -LiteralPath $batch -PathType Leaf)) { throw "Missing FBEConvertCLI.exe: $batch" }
$dll = Join-Path $RuntimeDirectory "Plugins\ExportEPUB.dll"; if (-not (Test-Path -LiteralPath $dll)) { throw "Missing ExportEPUB.dll: $dll" }
& (Join-Path $root 'tools\build\Import-VsDevEnvironment.ps1') -Arch $(if ($Platform -eq 'x64') { 'x64' } else { 'x86' }) -HostArch x64 -PlatformToolset v143
$apiDirectory = & (Join-Path $PSScriptRoot 'ensure-fbe-api.ps1') -Configuration $Configuration -Platform $Platform
function Test-V2EpubContent([string]$Path, [int]$Version) {
    if (-not (Test-Path -LiteralPath $Path -PathType Leaf) -or (Get-Item -LiteralPath $Path).Length -eq 0) { throw "v2 EPUB $Version is missing or empty: $Path" }
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $zip = [System.IO.Compression.ZipFile]::OpenRead($Path)
    try {
        $first = $zip.Entries[0]
        if($first.FullName -ne 'mimetype' -or $first.Length -ne 20 -or $first.CompressedLength -ne 20) { throw 'The first EPUB entry must be the stored mimetype.' }
        $header = [IO.File]::ReadAllBytes($Path)
        if([BitConverter]::ToUInt32($header,0) -ne 0x04034b50 -or [BitConverter]::ToUInt16($header,8) -ne 0 -or [BitConverter]::ToUInt16($header,28) -ne 0) { throw 'The mimetype local ZIP header must use Store and no extra fields.' }
        $css = $zip.GetEntry('OEBPS/styles/style.css')
        if(-not $css -or $css.CompressedLength -ge $css.Length) { throw 'The stylesheet did not benefit from Deflate compression.' }
        foreach($entry in $zip.Entries) { $inputStream = $entry.Open(); try { $inputStream.CopyTo([IO.Stream]::Null) } finally { $inputStream.Dispose() } }
        $texts = @{}; foreach ($entry in $zip.Entries) { if ($entry.FullName -match '\.(opf|xhtml|ncx)$') { $reader = [IO.StreamReader]::new($entry.Open(), [Text.Encoding]::UTF8, $true); try { $texts[$entry.FullName] = $reader.ReadToEnd() } finally { $reader.Dispose() } } }
    } finally { $zip.Dispose() }
    foreach ($required in @('OEBPS/content.opf','OEBPS/text/chapter_001.xhtml')) { if (-not $texts.ContainsKey($required) -or [string]::IsNullOrWhiteSpace($texts[$required])) { throw "v2 EPUB $Version lacks required content: $required" } }
    if ($Version -eq 3 -and -not $texts.ContainsKey('OEBPS/nav.xhtml')) { throw 'v2 EPUB 3 lacks nav.xhtml.' }
    if (-not $texts.ContainsKey('OEBPS/toc.ncx')) { throw "v2 EPUB $Version lacks toc.ncx." }
    $combined = ($texts.Values -join "`n"); if (-not $combined.Contains('Привет, мир')) { throw "v2 EPUB $Version lost Cyrillic fixture text." }
    foreach ($marker in @([string][char]0x00D0,[string][char]0x00D1)) { if ($combined.Contains($marker)) { throw "v2 EPUB $Version contains mojibake." } }
}
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
$scratch = New-IsolatedFbeScratchDirectory -Name 'export-epub-v2'
$exe = Join-Path $scratch.Root 'export-epub-v2-runtime.exe'
$objectDir = Join-Path $scratch.Root 'obj'
$oldTemp, $oldTmp = $env:TEMP, $env:TMP; $passed = $false
try {
    $env:TEMP = $scratch.Root; $env:TMP = $scratch.Root
    New-Item -ItemType Directory -Path $objectDir | Out-Null
    & cl.exe /nologo /EHsc /std:c++14 /utf-8 /DFBE_TEST_EXPORT_EPUB /DUNICODE /D_UNICODE "/I$apiDirectory" "/Fo:$objectDir\\" (Join-Path $PSScriptRoot 'export-html-v2-runtime-harness.cpp') (Join-Path $apiDirectory 'FBE_i.c') /link ole32.lib oleaut32.lib "/OUT:$exe"
    if ($LASTEXITCODE -ne 0) { throw 'ExportEPUB v2 runtime harness did not compile.' }
    for($iteration = 1; $iteration -le $RepeatCount; ++$iteration) {
    $lines = @(& $exe $dll); if ($LASTEXITCODE -ne 0) { throw "ExportEPUB v2 runtime harness failed: $LASTEXITCODE" }
    $epub3 = ($lines | Where-Object { $_ -like 'EPUB3=*' } | Select-Object -First 1) -replace '^EPUB3='; $epub2 = ($lines | Where-Object { $_ -like 'EPUB2=*' } | Select-Object -First 1) -replace '^EPUB2='
    if ([string]::IsNullOrWhiteSpace($epub3) -or [string]::IsNullOrWhiteSpace($epub2)) { throw 'Runtime harness did not return both EPUB paths.' }
    Test-V2EpubContent $epub3 3; Test-V2EpubContent $epub2 2
    $fixture=Join-Path $PSScriptRoot 'fb2-metadata-cyrillic-smoke.fb2'
    $before=(Get-FileHash -LiteralPath $epub3 -Algorithm SHA256).Hash
    $held=[IO.File]::Open($epub3,[IO.FileMode]::Open,[IO.FileAccess]::Read,[IO.FileShare]::Read)
    try { & $batch export $fixture --format epub --output-file $epub3 --overwrite --no-report; $batchCode=$LASTEXITCODE } finally {$held.Dispose()}
    if($batchCode -ne 5 -or (Get-FileHash -LiteralPath $epub3 -Algorithm SHA256).Hash -cne $before){throw 'Batch overwrite failure damaged existing EPUB'}
    & $batch export $fixture --format epub --output-file $epub3 --overwrite --no-report
    if($LASTEXITCODE -ne 0){throw 'Batch successful overwrite failed'}
    $batchZip=[IO.Compression.ZipFile]::OpenRead($epub3)
    try {if(-not $batchZip.GetEntry('OEBPS/content.opf') -or -not $batchZip.GetEntry('mimetype')){throw 'Batch overwrite produced incomplete EPUB'}} finally {$batchZip.Dispose()}
    Remove-Item -LiteralPath $epub3,$epub2 -Force -ErrorAction SilentlyContinue; $parent = Split-Path -Parent $epub3; Remove-Item -LiteralPath $parent -Force -ErrorAction SilentlyContinue
    }
    Write-Host "ExportEPUB v2 and batch overwrite checks: PASS ($RepeatCount independent runs; no retries)."
    $passed = $true
} finally { $env:TEMP = $oldTemp; $env:TMP = $oldTmp; Complete-IsolatedFbeRuntime -Isolation $scratch -Passed $passed -PreserveContents }
