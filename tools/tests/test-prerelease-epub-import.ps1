[CmdletBinding()]
param([string]$Importer)
$ErrorActionPreference='Stop'
$repo=(Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
if(-not $Importer){$Importer=Join-Path $repo 'out/Release/FBEConvertCLI.exe'}
Add-Type -AssemblyName System.IO.Compression.FileSystem
Add-Type -TypeDefinition @'
using System;
using System.Text;
using System.ComponentModel;
using System.Runtime.InteropServices;
public static class EpubImportFixturePaths {
    [DllImport("kernel32.dll", CharSet=CharSet.Unicode, SetLastError=true)]
    private static extern uint GetLongPathNameW(string path, StringBuilder result, uint size);
    [DllImport("kernel32.dll", CharSet=CharSet.Unicode, SetLastError=true)]
    private static extern uint GetShortPathNameW(string path, StringBuilder result, uint size);
    public static string Long(string path) {
        var result = new StringBuilder(32768);
        uint size = GetLongPathNameW(path, result, (uint)result.Capacity);
        if (size == 0 || size >= result.Capacity) throw new Win32Exception(Marshal.GetLastWin32Error());
        string canonical = result.ToString().TrimEnd('\\');
        if (canonical.StartsWith(@"\\?\UNC\", StringComparison.OrdinalIgnoreCase))
            return @"\\" + canonical.Substring(8);
        if (canonical.StartsWith(@"\\?\", StringComparison.OrdinalIgnoreCase))
            return canonical.Substring(4);
        return canonical;
    }
    public static string Short(string path) {
        var result = new StringBuilder(32768);
        uint size = GetShortPathNameW(path, result, (uint)result.Capacity);
        return size == 0 || size >= result.Capacity ? path : result.ToString();
    }
}
'@
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
$scratch=New-IsolatedFbeScratchDirectory -Name 'epub-boundary' -RuntimePayload
$work=$scratch.Root
$passed=$false
$importTemp=Join-Path $work 'import-temp'
function Add-ZipText($zip,[string]$name,[string]$text) {
    $entry=$zip.CreateEntry($name);$writer=[IO.StreamWriter]::new($entry.Open(),[Text.UTF8Encoding]::new($false))
    try{$writer.Write($text)}finally{$writer.Dispose()}
}
function New-Epub([string]$name,[string]$chapter='chapter.xhtml',[string]$opf='book.opf',[switch]$Missing) {
    $path=Join-Path $work ($name+'.epub');$zip=[IO.Compression.ZipFile]::Open($path,'Create')
    try {
        Add-ZipText $zip 'mimetype' 'application/epub+zip'
        Add-ZipText $zip 'META-INF/container.xml' ('<container xmlns="urn:oasis:names:tc:opendocument:xmlns:container" version="1.0"><rootfiles><rootfile full-path="'+[Security.SecurityElement]::Escape($opf)+'" media-type="application/oebps-package+xml"/></rootfiles></container>')
        Add-ZipText $zip 'book.opf' ('<package xmlns="http://www.idpf.org/2007/opf" version="2.0" unique-identifier="id"><metadata xmlns:dc="http://purl.org/dc/elements/1.1/"><dc:title>Boundary</dc:title><dc:language>en</dc:language><dc:identifier id="id">boundary</dc:identifier></metadata><manifest><item id="one" href="'+[Security.SecurityElement]::Escape($chapter)+'" media-type="application/xhtml+xml"/><item id="two" href="last.xhtml" media-type="application/xhtml+xml"/></manifest><spine><itemref idref="one"/><itemref idref="two"/></spine></package>')
        if(-not $Missing){Add-ZipText $zip 'chapter.xhtml' '<html xmlns="http://www.w3.org/1999/xhtml"><head><title>First</title></head><body><p>FIRST_REQUIRED_CHAPTER</p></body></html>'}
        Add-ZipText $zip 'last.xhtml' '<html xmlns="http://www.w3.org/1999/xhtml"><head><title>Last</title></head><body><p>LAST_REQUIRED_CHAPTER</p></body></html>'
    } finally {$zip.Dispose()}
    return $path
}
function New-ExtraSpineEpub([string]$name,[string]$mediaType='application/octet-stream',[switch]$Optional,[switch]$Missing) {
    $path=New-Epub $name
    $zip=[IO.Compression.ZipFile]::Open($path,'Update')
    try {
        $entry=$zip.GetEntry('book.opf');$reader=[IO.StreamReader]::new($entry.Open())
        try{$opf=$reader.ReadToEnd()}finally{$reader.Dispose()}
        $entry.Delete()
        $linear=if($Optional){' linear="no"'}else{''}
        $opf=$opf.Replace('</manifest>','<item id="extra" href="extra.bin" media-type="'+$mediaType+'"/></manifest>')
        $opf=$opf.Replace('</spine>','<itemref idref="extra"'+$linear+'/></spine>')
        Add-ZipText $zip 'book.opf' $opf
        if(-not $Missing){Add-ZipText $zip 'extra.bin' 'not an XHTML document'}
    } finally {$zip.Dispose()}
    return $path
}
function Invoke-Import([string]$path,[string]$name,[bool]$success,[switch]$Reparse) {
    $output=Join-Path $work ($name+'.fb2');$log=Join-Path $work ($name+'.txt')
    $process=[Diagnostics.Process]::new()
    $process.StartInfo.FileName=$Importer
    $process.StartInfo.WorkingDirectory=$repo
    $process.StartInfo.Arguments='import "{0}" "{1}" --no-report --set import-epub.ImportImages=0 --set import-epub.ImportCover=0 --set import-epub.ImportNotes=0 --set import-epub.ValidateResult=0' -f $path,$output
    $process.StartInfo.UseShellExecute=$false;$process.StartInfo.CreateNoWindow=$true
    $process.StartInfo.RedirectStandardOutput=$true;$process.StartInfo.RedirectStandardError=$true
    $process.StartInfo.EnvironmentVariables['TMP'] = $importTemp
    $process.StartInfo.EnvironmentVariables['TEMP'] = $importTemp
    if ($Reparse) {
        # Exercise the alias used by Win32 GetTempPath on some CI profiles.
        $shortTemp = [EpubImportFixturePaths]::Short($importTemp)
        $process.StartInfo.EnvironmentVariables['TMP'] = $shortTemp
        $process.StartInfo.EnvironmentVariables['TEMP'] = $shortTemp
    }
    $null=$process.Start();$stdout=$process.StandardOutput.ReadToEndAsync();$stderr=$process.StandardError.ReadToEndAsync()
    try {
    if($Reparse) {
        $deadline=[DateTime]::UtcNow.AddSeconds(5)
        while(-not [IO.File]::Exists($env:FBE_NEXT_TEST_EPUB_ROOT_REPORT) -and [DateTime]::UtcNow -lt $deadline){Start-Sleep -Milliseconds 20}
        $extracted=[IO.File]::ReadAllText($env:FBE_NEXT_TEST_EPUB_ROOT_REPORT).Trim()
        $parent=[IO.Path]::GetDirectoryName($extracted)
        $actualTemp = [EpubImportFixturePaths]::Long([IO.Path]::GetDirectoryName($parent))
        $expectedTemp = [EpubImportFixturePaths]::Long($importTemp)
        if([IO.Path]::GetFileName($extracted) -ne 'epub' -or [IO.Path]::GetFileName($parent) -cnotmatch '^E_[0-9A-Za-z_-]{22}$' -or $actualTemp -ine $expectedTemp){throw 'Unexpected test-owned extraction path'}
        $null=New-Item -ItemType Junction -Path (Join-Path $extracted 'redirect') -Target $work
    }
    if(-not $process.WaitForExit(75000)){Stop-Process -Id $process.Id -Force;throw "Import timeout: $log"}
    $process.WaitForExit();[IO.File]::WriteAllText($log,$stdout.Result);[IO.File]::WriteAllText($log+'.stderr',$stderr.Result)
    $code=$process.ExitCode
    if($success) {
        if($code -notin 0,1 -or -not [IO.File]::Exists($output)){throw "Valid import failed ($code): $log"}
        $text=[IO.File]::ReadAllText($output)
        if(-not $text.Contains('FIRST_REQUIRED_CHAPTER') -or -not $text.Contains('LAST_REQUIRED_CHAPTER')){throw 'Required chapter was silently lost'}
    } elseif($code -ne 5 -or [IO.File]::Exists($output)){throw "Expected conversion refusal for unsafe/incomplete EPUB $name, got exit $code."}
    } finally {
        if(-not $process.HasExited) { $process.Kill(); $process.WaitForExit() }
        $process.Dispose()
    }
}
$oldMode,$oldDelay,$oldRootReport=$env:FBE_NEXT_TEST_MODE,$env:FBE_NEXT_TEST_EPUB_DELAY_ENTRY,$env:FBE_NEXT_TEST_EPUB_ROOT_REPORT
try {
    $null=New-Item -ItemType Directory -Path $importTemp -ErrorAction Stop
    $valid=New-Epub 'valid';Invoke-Import $valid 'valid' $true
    Invoke-Import (New-ExtraSpineEpub 'mandatory-unsupported') 'mandatory-unsupported' $false
    Invoke-Import (New-ExtraSpineEpub 'optional-unsupported' -Optional) 'optional-unsupported' $true
    Invoke-Import (New-ExtraSpineEpub 'mandatory-extra-missing' -Missing) 'mandatory-extra-missing' $false
    Invoke-Import (New-ExtraSpineEpub 'optional-extra-missing' -Optional -Missing) 'optional-extra-missing' $true
    Invoke-Import (New-ExtraSpineEpub 'mandatory-malformed' -mediaType 'application/xhtml+xml') 'mandatory-malformed' $false
    Invoke-Import (New-ExtraSpineEpub 'optional-malformed' -mediaType 'application/xhtml+xml' -Optional) 'optional-malformed' $true
    Invoke-Import (New-ExtraSpineEpub 'explicit-no-images' -mediaType 'image/png') 'explicit-no-images' $true
    Invoke-Import (New-Epub 'relative' -chapter 'sub/../chapter.xhtml') 'relative' $true
    Invoke-Import (New-Epub 'encoded-relative' -chapter '%63hapter.xhtml') 'encoded-relative' $true
    $env:FBE_NEXT_TEST_MODE='1';$env:FBE_NEXT_TEST_EPUB_DELAY_ENTRY='last.xhtml'
    $watch=[Diagnostics.Stopwatch]::StartNew();Invoke-Import $valid 'delayed' $true
    if($watch.ElapsedMilliseconds -lt 1100){throw 'Delayed extraction was not exercised'}
    $env:FBE_NEXT_TEST_EPUB_ROOT_REPORT=Join-Path $work 'extracted-root.txt'
    $sentinel=Join-Path $work 'external-sentinel.txt';[IO.File]::WriteAllText($sentinel,'external data must survive cleanup')
    $sentinelHash=(Get-FileHash -LiteralPath $sentinel -Algorithm SHA256).Hash
    Invoke-Import $valid 'reparse' $false -Reparse
    if((Get-FileHash -LiteralPath $sentinel -Algorithm SHA256).Hash -cne $sentinelHash){throw 'Reparse cleanup touched external data'}
    $env:FBE_NEXT_TEST_EPUB_ROOT_REPORT=$null
    $env:FBE_NEXT_TEST_EPUB_DELAY_ENTRY=$null
    Invoke-Import (New-Epub 'missing' -Missing) 'missing' $false
    $outside=Join-Path $work 'external.xhtml';[IO.File]::WriteAllText($outside,'EXTERNAL_SECRET_MUST_NOT_BE_READ')
    $cases=@('../external.xhtml','%2e%2e%2fexternal.xhtml','..\external.xhtml','/external.xhtml',$outside,('file:///'+$outside.Replace('\','/')),'\\server\share\external.xhtml')
    for($i=0;$i -lt $cases.Count;++$i){Invoke-Import (New-Epub ('unsafe-'+$i) -chapter $cases[$i]) ('unsafe-'+$i) $false}
    Invoke-Import (New-Epub 'opf-outside' -opf ('../external.xhtml')) 'opf-outside' $false
    $passed=$true
    Write-Host 'PASS: complete/delayed extraction, mandatory/optional spine, explicit image filters, OPF/manifest path confinement and reparse cleanup.'
} catch {
    [IO.File]::WriteAllText((Join-Path $work 'error.txt'), ($_ | Out-String), [Text.UTF8Encoding]::new($false))
    throw
} finally {
    $env:FBE_NEXT_TEST_MODE=$oldMode;$env:FBE_NEXT_TEST_EPUB_DELAY_ENTRY=$oldDelay;$env:FBE_NEXT_TEST_EPUB_ROOT_REPORT=$oldRootReport
    Complete-IsolatedFbeRuntime -Isolation $scratch -Passed $passed
}
