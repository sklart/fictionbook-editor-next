<#
.SYNOPSIS
Проверяет, что ExportEPUB корректно экспортирует кириллические строки в EPUB без mojibake.

.DESCRIPTION
По умолчанию скрипт вызывает ExportEpubFileW из собранного ExportEPUB.dll.
Для fixture тестов можно использовать нативный FBEConvertCLI той же архитектуры. Оба пути
создают EPUB из тестовой кириллической FB2-книги и проверяют content.opf, nav.xhtml,
toc.ncx и XHTML-главы на ожидаемые русские строки и типичные признаки двойной/ошибочной
кодировки с CP1251-style сигнатурами U+0420/U+0421.
#>

[CmdletBinding()]
param(
    [string]$Configuration = "Release",
    [string]$DllPath = "",
    [string]$FixturePath = "",
    [string]$OutputPath = "",
    [string]$ConvertExecutable = "",
    [ValidateSet('Win32','x64')][string]$Platform = 'Win32'
)

$ErrorActionPreference = "Stop"

if (!$ConvertExecutable -and $Platform -eq 'x64' -and -not [Environment]::Is64BitProcess) {
    throw 'The x64 EPUB plug-in requires a 64-bit PowerShell host.'
}
if (!$ConvertExecutable -and $Platform -eq 'Win32' -and [Environment]::Is64BitProcess) {
    $x86PowerShell = Join-Path $env:WINDIR "SysWOW64\WindowsPowerShell\v1.0\powershell.exe"
    if (Test-Path -LiteralPath $x86PowerShell) {
        $arguments = @("-NoProfile", "-ExecutionPolicy", "Bypass", "-File", $PSCommandPath, "-Configuration", $Configuration, "-Platform", $Platform)
        if (-not [string]::IsNullOrWhiteSpace($DllPath)) { $arguments += @("-DllPath", $DllPath) }
        if (-not [string]::IsNullOrWhiteSpace($FixturePath)) { $arguments += @("-FixturePath", $FixturePath) }
        if (-not [string]::IsNullOrWhiteSpace($OutputPath)) { $arguments += @("-OutputPath", $OutputPath) }
        & $x86PowerShell @arguments
        exit $LASTEXITCODE
    }
    throw "ExportEPUB.dll собирается как Win32, но 32-битный Windows PowerShell не найден: $x86PowerShell"
}

$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$platformPath = if ($Platform -eq 'x64') { 'x64\' } else { '' }

if ([string]::IsNullOrWhiteSpace($DllPath)) {
    $DllPath = Join-Path $repoRoot "out\$platformPath$Configuration\Plugins\ExportEPUB.dll"
}
$DllPath = (Resolve-Path -LiteralPath $DllPath).Path

if ([string]::IsNullOrWhiteSpace($FixturePath)) {
    $FixturePath = Join-Path $PSScriptRoot "fb2-metadata-cyrillic-smoke.fb2"
}
$FixturePath = (Resolve-Path -LiteralPath $FixturePath).Path

if ([string]::IsNullOrWhiteSpace($OutputPath)) {
    $testDir = Join-Path $repoRoot "out\$($platformPath)tests\export-epub-cyrillic"
    New-Item -ItemType Directory -Path $testDir -Force | Out-Null
    $OutputPath = Join-Path $testDir "fb2-metadata-cyrillic-smoke.epub"
}
else {
    $parent = Split-Path -Parent $OutputPath
    if (-not [string]::IsNullOrWhiteSpace($parent)) {
        New-Item -ItemType Directory -Path $parent -Force | Out-Null
    }
}

if (Test-Path -LiteralPath $OutputPath) {
    Remove-Item -LiteralPath $OutputPath -Force
}

if ($ConvertExecutable) {
    # Under a sanitizer the fixture must use a native instrumented process,
    # never inject an instrumented DLL into an uninstrumented PowerShell host.
    $ConvertExecutable = (Resolve-Path -LiteralPath $ConvertExecutable).Path
    $expectedDll = Join-Path (Split-Path -Parent $ConvertExecutable) 'Plugins/ExportEPUB.dll'
    if ($DllPath -ine [IO.Path]::GetFullPath($expectedDll)) { throw 'The EPUB converter and export plugin must belong to the same runtime.' }
    . (Join-Path $repoRoot 'tools/build/PeBinaryMetrics.ps1')
    $expectedMachine = if ($Platform -eq 'x64') { '0x8664' } else { '0x014c' }
    foreach ($module in @($ConvertExecutable, $DllPath)) {
        if ((Get-FbePeMetrics -Path $module).machine -ne $expectedMachine) {
            throw "EPUB converter architecture mismatch: $module"
        }
    }
    # Match the direct probe's EPUB 3 settings, independently of user preferences.
    & $ConvertExecutable export $FixturePath --format epub --output-file $OutputPath --epub-version 3 --set export-epub.IncludeNcxFallbackInEpub3=1 --set export-epub.IncludeCoverPage=1 --set export-epub.IncludeAnnotationPage=1 --no-report --quiet
    if ($LASTEXITCODE -ne 0) { throw "FBEConvertCLI EPUB export failed: $LASTEXITCODE" }
} else {
$nativeSource = @"
using System;
using System.Runtime.InteropServices;
using System.Text;

public static class ExportEpubNativeSmoke
{
    [UnmanagedFunctionPointer(CallingConvention.StdCall, CharSet = CharSet.Unicode)]
    private delegate int ExportEpubFileWDelegate(
        string inputFb2Path,
        string outputEpubPath,
        int epubVersion,
        uint flags,
        StringBuilder errorBuffer,
        uint errorBufferChars);

    [DllImport("kernel32.dll", SetLastError = true, CharSet = CharSet.Unicode)]
    private static extern IntPtr LoadLibraryW(string lpFileName);

    [DllImport("kernel32.dll", SetLastError = true, CharSet = CharSet.Ansi)]
    private static extern IntPtr GetProcAddress(IntPtr hModule, string lpProcName);

    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern bool FreeLibrary(IntPtr hModule);

    public static int Export(string dllPath, string inputFb2Path, string outputEpubPath, int epubVersion, uint flags, StringBuilder errorBuffer)
    {
        IntPtr module = LoadLibraryW(dllPath);
        if (module == IntPtr.Zero)
        {
            throw new InvalidOperationException("Не удалось загрузить DLL ExportEPUB: " + Marshal.GetLastWin32Error());
        }

        try
        {
            IntPtr proc = GetProcAddress(module, "ExportEpubFileW");
            if (proc == IntPtr.Zero)
            {
                throw new InvalidOperationException("В ExportEPUB.dll не найдена функция ExportEpubFileW.");
            }

            ExportEpubFileWDelegate fn = Marshal.GetDelegateForFunctionPointer<ExportEpubFileWDelegate>(proc);
            return fn(inputFb2Path, outputEpubPath, epubVersion, flags, errorBuffer, (uint)errorBuffer.Capacity);
        }
        finally
        {
            FreeLibrary(module);
        }
    }
}
"@

if (-not ("ExportEpubNativeSmoke" -as [type])) {
    Add-Type -TypeDefinition $nativeSource -Language CSharp
}

# Флаги совпадают с ExportEpubFileW: NCX fallback + cover page + annotation page.
$flags = 0x0001 -bor 0x0002 -bor 0x0004
$errorBuffer = [System.Text.StringBuilder]::new(4096)
$result = [ExportEpubNativeSmoke]::Export($DllPath, $FixturePath, $OutputPath, 3, [uint32]$flags, $errorBuffer)
if ($result -ne 0) {
    throw "ExportEpubFileW завершился с кодом $result. $($errorBuffer.ToString())"
}
}

if (-not (Test-Path -LiteralPath $OutputPath -PathType Leaf)) {
    throw "ExportEPUB не создал файл: $OutputPath"
}
if ((Get-Item -LiteralPath $OutputPath).Length -eq 0) {
    throw "ExportEPUB создал пустой файл: $OutputPath"
}

Add-Type -AssemblyName System.IO.Compression.FileSystem
$zip = [System.IO.Compression.ZipFile]::OpenRead($OutputPath)
try {
    $texts = @{}
    foreach ($entry in $zip.Entries) {
        if ($entry.FullName -match '\.(opf|xhtml|ncx)$') {
            $reader = [System.IO.StreamReader]::new($entry.Open(), [System.Text.Encoding]::UTF8, $true)
            try {
                $texts[$entry.FullName] = $reader.ReadToEnd()
            }
            finally {
                $reader.Dispose()
            }
        }
    }
}
finally {
    $zip.Dispose()
}

foreach ($required in @("OEBPS/content.opf", "OEBPS/nav.xhtml", "OEBPS/toc.ncx", "OEBPS/text/chapter_001.xhtml")) {
    if (-not $texts.ContainsKey($required)) {
        throw "В EPUB отсутствует ожидаемый XML-файл: $required"
    }
}

$expectedFragments = @(
    '<dc:title>Кириллический smoke test для shell-свойств</dc:title>',
    '<title>Кириллический smoke test для shell-свойств</title>',
    '<dc:creator id="creator1">Иван Петрович Смирнов</dc:creator>',
    '<dc:subject>история</dc:subject>',
    '<meta property="belongs-to-collection" id="series1">Большая серия проверок</meta>'
)

$combined = ($texts.GetEnumerator() | ForEach-Object { [string]$_.Value }) -join "`n"
foreach ($fragment in $expectedFragments) {
    if (-not $combined.Contains($fragment)) {
        throw "В EPUB не найден ожидаемый кириллический фрагмент: $fragment"
    }
}

function ConvertFrom-MojibakeCodePoints([int[]]$CodePoints) {
    return -join ($CodePoints | ForEach-Object { [char]$_ })
}

$mojibakeMarkers = @(
    (ConvertFrom-MojibakeCodePoints @(0x0420, 0x0452)),
    (ConvertFrom-MojibakeCodePoints @(0x0420, 0x040B)),
    (ConvertFrom-MojibakeCodePoints @(0x0420, 0x0455)),
    (ConvertFrom-MojibakeCodePoints @(0x0420, 0x00B0)),
    (ConvertFrom-MojibakeCodePoints @(0x0421, 0x201A)),
    (ConvertFrom-MojibakeCodePoints @(0x0421, 0x2020)),
    (ConvertFrom-MojibakeCodePoints @(0x0421, 0x040C)),
    (ConvertFrom-MojibakeCodePoints @(0x00D0)),
    (ConvertFrom-MojibakeCodePoints @(0x00D1))
)
foreach ($marker in $mojibakeMarkers) {
    if ($combined.Contains($marker)) {
        throw "В EPUB найден признак mojibake '$marker'."
    }
}

Write-Host "Smoke-тест ExportEPUB для кириллицы прошёл успешно."
if ($ConvertExecutable) { Write-Host "  Converter: $ConvertExecutable" }
Write-Host "  DLL: $DllPath"
Write-Host "  FB2: $FixturePath"
Write-Host "  EPUB: $OutputPath"

# This script is also invoked in-process by the x64 test harness. Return an explicit exit status.
exit 0
