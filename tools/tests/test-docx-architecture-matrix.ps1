[CmdletBinding()]
param([ValidateSet('Debug', 'Release')][string]$Configuration = 'Release',
    [string]$Win32ReleaseDirectory, [string]$X64ReleaseDirectory,
    [string]$Win32ProvenanceDirectory, [string]$X64ProvenanceDirectory,
    [string]$ExpectedRevision, [string]$ReleaseVersion, [string]$ReportDirectory,
    [switch]$RequireVerifiedInputs)

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
. (Join-Path $root 'tools\build\PeBinaryMetrics.ps1')
$fixture = Join-Path $PSScriptRoot 'fb2-cover-visible-smoke.fb2'
$fixtureHash = (Get-FileHash -LiteralPath $fixture).Hash
if (!$ReportDirectory) { $ReportDirectory = Join-Path $root 'out/tests/docx-architecture' }
$scratch = Join-Path $ReportDirectory ([guid]::NewGuid().ToString('N'))
$null = New-Item -ItemType Directory -Force $scratch
if (!$ExpectedRevision) { $ExpectedRevision = (& git -C $root rev-parse HEAD).Trim(); if ($LASTEXITCODE) { throw 'Cannot determine expected revision.' } }
if ($ExpectedRevision -notmatch '^[0-9a-f]{40}$') { throw 'Missing DOCX architecture source revision.' }
$paths = @{
    Win32 = if ($Win32ReleaseDirectory) { $Win32ReleaseDirectory } else { Join-Path $root "out\$Configuration" }
    x64 = if ($X64ReleaseDirectory) { $X64ReleaseDirectory } else { Join-Path $root "out\x64\$Configuration" }
}
$provenance = @{
    Win32 = if ($Win32ProvenanceDirectory) { $Win32ProvenanceDirectory } else { Join-Path (Split-Path (Resolve-Path $paths.Win32).Path) 'build-provenance' }
    x64 = if ($X64ProvenanceDirectory) { $X64ProvenanceDirectory } else { Join-Path (Split-Path (Resolve-Path $paths.x64).Path) 'build-provenance' }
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
$identity = [ordered]@{ sourceRevision=$ExpectedRevision; configuration=$Configuration; releaseVersion=$ReleaseVersion; fixtureSha256=$fixtureHash; status='RUNNING'; platforms=@{}; cases=@() }
function Write-MatrixSummary { $identity | ConvertTo-Json -Depth 10 | Set-Content -LiteralPath (Join-Path $scratch 'summary.json') -Encoding utf8 }
Write-MatrixSummary
try {
foreach ($platform in 'Win32', 'x64') {
    $machine = if ($platform -eq 'Win32') { '0x014c' } else { '0x8664' }
    $exe = Join-Path $paths[$platform] 'FBEConvertCLI.exe'
    $core = Get-Content -LiteralPath (Join-Path $provenance[$platform] "CommonCore-$Configuration.json") -Raw | ConvertFrom-Json
    $runtime = Get-Content -LiteralPath (Join-Path $provenance[$platform] "Runtime-$Configuration.json") -Raw | ConvertFrom-Json
    foreach ($manifest in $core,$runtime) {
        if ($manifest.gitCommit -ne $ExpectedRevision -or $manifest.platform -ne $platform -or $manifest.configuration -ne $Configuration -or $manifest.sanitizer -ne 'None') { throw "DOCX input provenance mismatch: $platform" }
    }
    if (!$ReleaseVersion) { $ReleaseVersion = $core.releaseVersion; $identity.releaseVersion = $ReleaseVersion }
    if (!$ReleaseVersion -or $core.releaseVersion -ne $ReleaseVersion -or $runtime.releaseVersion -ne $ReleaseVersion) { throw "DOCX input version mismatch: $platform" }
    $exeHash = (Get-FileHash -LiteralPath $exe).Hash
    $dllHash = (Get-FileHash -LiteralPath $dllPaths[$platform]).Hash
    if ($runtime.artifacts.'FBEConvertCLI.exe'.sha256 -ne $exeHash -or $core.artifacts.'ExportDOCX.dll'.sha256 -ne $dllHash) { throw "DOCX input binary hash mismatch: $platform" }
    if ($RequireVerifiedInputs) {
        $receiptPath = Join-Path $provenance[$platform] "ReleaseVerification-$Configuration.json"
        . (Join-Path $root 'tools/build/ReleaseVerificationReceipt.ps1')
        if ($env:GITHUB_ACTIONS -ne 'true') { throw 'Verified package-stage DOCX inputs require the current CI run and attempt.' }
        $receiptIdentity=[ordered]@{
            sourceRevision=$ExpectedRevision; platform=$platform; configuration=$Configuration; releaseVersion=$ReleaseVersion
            executableSha256=$core.artifacts.'FBE.exe'.sha256; machine=$machine
            commonCoreSha256=(Get-FileHash -LiteralPath (Join-Path $provenance[$platform] "CommonCore-$Configuration.json")).Hash
            runtimeSha256=(Get-FileHash -LiteralPath (Join-Path $provenance[$platform] "Runtime-$Configuration.json")).Hash
            runId=[string]$env:GITHUB_RUN_ID; runAttempt=[string]$env:GITHUB_RUN_ATTEMPT
        }
        if ($receiptIdentity.executableSha256 -notmatch '^[a-f0-9]{64}$') { throw "DOCX FBE provenance hash missing: $platform" }
        Assert-FbeVerificationReceipt -Path $receiptPath -Identity $receiptIdentity -VerificationId (Get-FbeVerificationId -Platform $platform) -FullValidation
    }
    $identity.platforms[$platform] = @{ machine=$machine; executableSha256=$exeHash; pluginSha256=$dllHash }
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
        if (@($result.jobs).Count -ne 1) { throw "Unexpected DOCX job count: $report" }
        $caseEvidence = [ordered]@{platform=$platform; plugin=$pluginPlatform; exitCode=$exitCode; reportSha256=(Get-FileHash -LiteralPath $report).Hash; status='RUNNING'}
        $identity.cases += $caseEvidence
        if ($platform -eq $pluginPlatform) {
            if ($exitCode -notin 0,1 -or $result.jobs[0].status -notin 'success','warning') { throw "Conversion failed: $report" }
            $packages[$platform] = Get-DocxParts $docx
            $caseEvidence.parts = $packages[$platform]
            $caseEvidence.docxSha256 = (Get-FileHash -LiteralPath $docx).Hash
            $caseEvidence.status = 'PASS'
            Write-MatrixSummary
            continue
        }
        $expected = switch ($pluginPlatform) {
            'missing' { 'conversion plug-in is missing' }
            'damaged' { 'invalid executable format' }
            default { 'architecture does not match the converter' }
        }
        if ($exitCode -notin 2,3,4,5 -or $result.jobs[0].status -ne 'error' -or
            (Test-Path -LiteralPath $docx) -or $result.jobs[0].message -notlike "*$expected*") {
            throw "Unexpected result for $platform / $pluginPlatform (exit=$exitCode): $report"
        }
        $caseEvidence.status = 'PASS'
        Write-MatrixSummary
    }
}

if ($fixtureHash -ne (Get-FileHash -LiteralPath $fixture).Hash) { throw 'Input FB2 changed.' }
if ($packages.Win32.Count -ne $packages.x64.Count) { throw 'DOCX part counts differ.' }
foreach ($part in $packages.Win32.Keys) {
    if ($packages.Win32[$part] -cne $packages.x64[$part]) { throw "DOCX part differs: $part" }
}
if ($identity.cases.Count -ne 8 -or @($identity.cases | Where-Object status -ne 'PASS').Count) { throw 'DOCX architecture matrix is incomplete.' }
$identity.status = 'PASS'
Write-MatrixSummary
} catch { $identity.status = 'FAIL'; $identity.error = $_.ToString(); Write-MatrixSummary; throw }
Write-Host "DOCX architecture matrix passed. Reports: $scratch"
exit 0
