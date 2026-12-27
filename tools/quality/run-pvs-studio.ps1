[CmdletBinding()]
param(
    [ValidateSet('Win32','x64')][string]$Platform = 'Win32',
    [string[]]$Component,
    [string[]]$File,
    [string]$Executable,
    [string]$LicenseFile,
    [ValidateRange(1,64)][int]$Threads = 2,
    [ValidateRange(1,1000)][int]$BatchSize = 24,
    [ValidateRange(60,14400)][int]$AnalysisTimeoutSeconds = 1200,
    [switch]$UseExistingBuild
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$root = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
if (!$Executable) {
    $Executable = (Get-Command CompilerCommandsAnalyzer.exe -CommandType Application -ErrorAction SilentlyContinue |
        Select-Object -First 1).Source
    if (!$Executable) {
        $Executable = Join-Path ${env:ProgramFiles(x86)} 'PVS-Studio/CompilerCommandsAnalyzer.exe'
    }
}
if (!(Test-Path -LiteralPath $Executable -PathType Leaf)) {
    throw 'Install PVS-Studio for Windows or specify -Executable.'
}
$Executable = (Resolve-Path -LiteralPath $Executable).Path
$version = (& $Executable --version | Select-Object -First 1).Trim()
if ($LASTEXITCODE) { throw 'Could not query the PVS-Studio version.' }
$licenseArguments = @()
if ($LicenseFile) { $licenseArguments = @('--lic-file', (Resolve-Path -LiteralPath $LicenseFile).Path) }

if (!$UseExistingBuild) {
    & pwsh -NoLogo -NoProfile -File (Join-Path $root 'tools/build/build.ps1') -Configuration Release -Platform $Platform -SkipVersionSync -SkipUpx
    if ($LASTEXITCODE) { throw "$Platform Release build failed with exit $LASTEXITCODE." }
}
$arch = if ($Platform -eq 'x64') { 'x64' } else { 'x86' }
& (Join-Path $root 'tools/build/Import-VsDevEnvironment.ps1') -Arch $arch -PlatformToolset v143 -VcVarsVersion '14.44'
$compiler = (Get-Command cl.exe -CommandType Application -ErrorAction Stop | Select-Object -First 1).Source

$runId = [Guid]::NewGuid().ToString('N')
$outputPrefix = if ($Platform -eq 'x64') { 'out/x64' } else { 'out' }
$output = (New-Item -ItemType Directory -Force (Join-Path $root "$outputPrefix/tests/static-analysis/pvs-studio/$runId")).FullName
$database = Join-Path $output 'compilation'
$typeLibraries = Join-Path $database 'type-libraries'
& (Join-Path $root 'tools/build/prepare-ubsan-type-libraries.ps1') -OutputDirectory $typeLibraries -Platform $Platform
if ($LASTEXITCODE) { throw 'Could not generate the COM headers for static analysis.' }
$selection = @()
foreach ($name in $Component) { $selection += @('--component', $name) }
foreach ($path in $File) { $selection += @('--file', $path.Replace('\', '/')) }
& python (Join-Path $PSScriptRoot 'export_compdb.py') --root $root --tracking (Join-Path $root 'build/obj') `
    --output $database --type-libraries $typeLibraries --msvc $compiler --platform $Platform @selection
if ($LASTEXITCODE) { throw "Compilation database export failed with exit $LASTEXITCODE." }

. (Join-Path $PSScriptRoot 'PvsStudioChunk.ps1')
$profile = Join-Path $output 'analysis.cfg'
"timeout=$AnalysisTimeoutSeconds" | Set-Content -LiteralPath $profile -Encoding ascii
$compilation = Join-Path $database 'compile_commands.json'
$commands = @(Get-Content -Raw -LiteralPath $compilation | ConvertFrom-Json)
$inputs = @(Get-Content -Raw -LiteralPath (Join-Path $database 'compilation-inputs.json') | ConvertFrom-Json)
if (!$commands.Count -or $commands.Count -ne $inputs.Count) {
    throw 'Compilation database is empty or disagrees with the exported input manifest.'
}

# The COM declarations are generated from Windows type libraries. Keep them in
# the preprocessed input, but treat their implementation as external SDK code.
# No translation unit may be excluded by this directory boundary.
$typeLibraryRoot = [IO.Path]::GetFullPath($typeLibraries).TrimEnd([IO.Path]::DirectorySeparatorChar) +
    [IO.Path]::DirectorySeparatorChar
if (@($commands | Where-Object {
    [IO.Path]::GetFullPath($_.file).StartsWith($typeLibraryRoot, [StringComparison]::OrdinalIgnoreCase)
}).Count) {
    throw 'The generated type-library directory contains a compilation database input.'
}
$excludedDependencyPaths = @((Join-Path $root 'third_party'), $typeLibraries)
$excludeArguments = foreach ($dependencyPath in $excludedDependencyPaths) {
    '--exclude-path'
    $dependencyPath
}

$report = Join-Path $output 'diagnostics.log'
$analyzerLog = Join-Path $output 'analyzer.log'
$chunks = [Collections.Generic.List[object]]::new()

$metadata = [ordered]@{
    tool = 'PVS-Studio'
    version = $version
    installerProductVersion = $env:FBE_PVS_INSTALLER_VERSION
    platform = $Platform
    configuration = 'Release'
    vcToolsVersion = $env:VCToolsVersion
    components = @($inputs.project | Sort-Object -Unique)
    threads = $Threads
    batchSize = $BatchSize
    analysisTimeoutSeconds = $AnalysisTimeoutSeconds
    compilationSha256 = (Get-FileHash -LiteralPath $compilation).Hash
    excludedDependencyPaths = $excludedDependencyPaths
}
$summaryPath = Join-Path $output 'summary.json'
function Save-FbePvsCheckpoint {
    $result = Get-FbePvsRunResult -Units $inputs.Count -Chunks $chunks.ToArray()
    $summary = $metadata + $result
    $temporary = "$summaryPath.tmp"
    $summary | ConvertTo-Json -Depth 12 | Set-Content -LiteralPath $temporary -Encoding utf8NoBOM
    [IO.File]::Move($temporary, $summaryPath, $true)
    $result
}
$summary = Save-FbePvsCheckpoint

for ($offset = 0; $offset -lt $commands.Count; $offset += $BatchSize) {
    $end = [Math]::Min($offset + $BatchSize, $commands.Count) - 1
    $batch = @($commands[$offset..$end])
    $heading = 'chunk-{0:D3}' -f ($chunks.Count + 1)
    $folder = (New-Item -ItemType Directory -Force (Join-Path $output $heading)).FullName
    $batchDatabase = Join-Path $folder 'compile_commands.json'
    ConvertTo-Json -InputObject $batch -Depth 20 | Set-Content -LiteralPath $batchDatabase -Encoding utf8NoBOM
    $batchReport = Join-Path $folder 'diagnostics.log'
    $batchLog = Join-Path $folder 'analyzer.log'
    $clock = [Diagnostics.Stopwatch]::StartNew()
    & $Executable analyze --file $batchDatabase --output-file $batchReport --cfg $profile `
        --project-root $root --threads $Threads @excludeArguments @licenseArguments *> $batchLog
    $exitCode = $LASTEXITCODE
    $clock.Stop()
    $hasReport = Test-Path -LiteralPath $batchReport -PathType Leaf
    $diagnostics = @(if ($hasReport) { Get-Content -LiteralPath $batchReport })
    $progress = @(Get-Content -LiteralPath $batchLog)
    $progress | Add-Content -LiteralPath $analyzerLog -Encoding utf8NoBOM
    if ($diagnostics.Count) { $diagnostics | Add-Content -LiteralPath $report -Encoding utf8NoBOM }
    elseif (!(Test-Path -LiteralPath $report) -and $hasReport) {
        New-Item -ItemType File -Path $report | Out-Null
    }
    $row = Get-FbePvsChunkResult -Root $root -Commands $batch -ProgressLines $progress `
        -DiagnosticLines $diagnostics -ExitCode $exitCode -HasReport $hasReport
    $row['offset'] = $offset
    $row['seconds'] = $clock.Elapsed.TotalSeconds
    $row['compilationSha256'] = (Get-FileHash -LiteralPath $batchDatabase).Hash
    $chunks.Add($row)
    ConvertTo-Json -InputObject $row -Depth 12 | Set-Content -LiteralPath (Join-Path $folder 'summary.json') -Encoding utf8NoBOM
    $summary = Save-FbePvsCheckpoint
    Write-Host "PVS-Studio $heading $($row.status), started $($row.started)/$($row.units)."
}

Write-Host "PVS-Studio reports: $output"
if ($summary.status -ne 'PASS') {
    $failed = @($chunks | Where-Object status -ne 'PASS')
    throw "PVS-Studio did not complete $($failed.Count) of $($chunks.Count) batches. See the saved reports."
}
if ($summary.licenseExpiring) { Write-Warning 'The PVS-Studio license expires within a month.' }
$global:LASTEXITCODE = 0
