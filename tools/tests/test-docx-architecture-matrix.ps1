[CmdletBinding()]
param([ValidateSet('Debug', 'Release')][string]$Configuration = 'Release')

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
. (Join-Path $root 'tools\build\PeBinaryMetrics.ps1')
$fixture = Join-Path $PSScriptRoot 'fb2-cover-visible-smoke.fb2'
$fixtureHash = (Get-FileHash -LiteralPath $fixture).Hash
$scratch = Join-Path $root ('out\tests\docx-architecture\' + [guid]::NewGuid().ToString('N'))
$paths = @{
    Win32 = Join-Path $root "out\$Configuration"
    x64 = Join-Path $root "out\x64\$Configuration"
}
$dllPaths = @{
    Win32 = Join-Path $paths.Win32 $(if ($Configuration -eq 'Release') { 'Plugins\ExportDOCX.dll' } else { 'ExportDOCX.dll' })
    x64 = Join-Path $paths.x64 'Plugins\ExportDOCX.dll'
}

function Get-DocxParts([string]$Path) {
    $package = [IO.Compression.ZipFile]::OpenRead($Path)
    try {
        $parts = @{}
        foreach ($entry in $package.Entries) {
            $stream = $entry.Open()
            try {
                if ($entry.FullName -ceq 'docProps/core.xml') {
                    $reader = [IO.StreamReader]::new($stream)
                    try { [xml]$xml = $reader.ReadToEnd() } finally { $reader.Dispose() }
                    foreach ($date in @($xml.SelectNodes("//*[namespace-uri()='http://purl.org/dc/terms/' and (local-name()='created' or local-name()='modified')]"))) {
                        $null = $date.ParentNode.RemoveChild($date)
                    }
                    $data = [Text.Encoding]::UTF8.GetBytes($xml.OuterXml)
                    $parts.Add($entry.FullName, [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($data)))
                } else {
                    $parts.Add($entry.FullName, (Get-FileHash -InputStream $stream).Hash)
                }
            } finally { $stream.Dispose() }
        }
        foreach ($required in '[Content_Types].xml', 'word/document.xml', 'word/styles.xml') {
            if (!$parts.ContainsKey($required)) { throw "Missing DOCX part: $required" }
        }
        return $parts
    } finally { $package.Dispose() }
}

$packages = @{}
foreach ($platform in 'Win32', 'x64') {
    $machine = if ($platform -eq 'Win32') { '0x014c' } else { '0x8664' }
    $exe = Join-Path $paths[$platform] 'FBEConvertCLI.exe'
    foreach ($binary in $exe, $dllPaths[$platform]) {
        if ((Get-FbePeMetrics -Path $binary).machine -ne $machine) { throw "Unexpected PE machine: $binary" }
    }
    foreach ($pluginPlatform in 'Win32', 'x64', 'missing', 'damaged') {
        $caseRoot = Join-Path $scratch "$platform-$pluginPlatform"
        $plugins = Join-Path $caseRoot 'Plugins'
        New-Item -ItemType Directory -Path $plugins -Force | Out-Null
        Copy-Item -LiteralPath $exe -Destination $caseRoot
        Copy-Item -LiteralPath (Join-Path $root 'runtime\Plugins\plugins.json') -Destination $plugins
        $pluginPath = Join-Path $plugins 'ExportDOCX.dll'
        if ($dllPaths.ContainsKey($pluginPlatform)) {
            Copy-Item -LiteralPath $dllPaths[$pluginPlatform] -Destination $pluginPath
        } elseif ($pluginPlatform -eq 'damaged') {
            [IO.File]::WriteAllText($pluginPath, 'invalid PE')
        }

        $docx = Join-Path $caseRoot 'result.docx'
        $report = Join-Path $caseRoot 'result.json'
        & (Join-Path $caseRoot 'FBEConvertCLI.exe') export $fixture --format docx --output-file $docx --report $report
        $exitCode = $LASTEXITCODE
        $result = Get-Content -LiteralPath $report -Raw -Encoding utf8 | ConvertFrom-Json
        if ($platform -eq $pluginPlatform) {
            if ($exitCode -notin 0,1 -or $result.jobs[0].status -notin 'success','warning') { throw "Conversion failed: $report" }
            $packages[$platform] = Get-DocxParts $docx
            continue
        }
        $expected = switch ($pluginPlatform) {
            'missing' { 'conversion plug-in is missing' }
            'damaged' { 'invalid executable format' }
            default { 'architecture does not match the converter' }
        }
        if ($exitCode -notin 2,3,4,5 -or (Test-Path -LiteralPath $docx) -or $result.jobs[0].message -notlike "*$expected*") {
            throw "Unexpected result for $platform / $pluginPlatform (exit=$exitCode): $report"
        }
    }
}

if ($fixtureHash -ne (Get-FileHash -LiteralPath $fixture).Hash) { throw 'Input FB2 changed.' }
if ($packages.Win32.Count -ne $packages.x64.Count) { throw 'DOCX part counts differ.' }
foreach ($part in $packages.Win32.Keys) {
    if ($packages.Win32[$part] -cne $packages.x64[$part]) { throw "DOCX part differs: $part" }
}
Write-Host "DOCX architecture matrix passed. Reports: $scratch"
