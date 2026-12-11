[CmdletBinding()]
param(
    [string[]]$Component,
    [string[]]$File,
    [string]$Executable,
    [string]$LicenseFile,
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
    throw 'Install PVS-Studio for Windows or specify -PvsExecutable.'
}
$Executable = (Resolve-Path -LiteralPath $Executable).Path
$version = (& $Executable --version | Select-Object -First 1).Trim()
if ($LASTEXITCODE) { throw 'Could not query the PVS-Studio version.' }
$licenseArguments = @()
if ($LicenseFile) { $licenseArguments = @('--lic-file', (Resolve-Path -LiteralPath $LicenseFile).Path) }

if (!$UseExistingBuild) {
    & pwsh -NoLogo -NoProfile -File (Join-Path $root 'tools/build/build.ps1') -Configuration Release -Platform Win32 -SkipVersionSync -SkipUpx
    if ($LASTEXITCODE) { throw "Win32 Release build failed with exit $LASTEXITCODE." }
}
& (Join-Path $root 'tools/build/Import-VsDevEnvironment.ps1') -PlatformToolset v143 -VcVarsVersion '14.44'
$compiler = (Get-Command cl.exe -CommandType Application -ErrorAction Stop | Select-Object -First 1).Source

$runId = [Guid]::NewGuid().ToString('N')
$output = (New-Item -ItemType Directory -Force (Join-Path $root "out/tests/static-analysis/pvs-studio/$runId")).FullName
$database = Join-Path $output 'compilation'
$typeLibraries = Join-Path $database 'type-libraries'
& (Join-Path $root 'tools/build/prepare-ubsan-type-libraries.ps1') -OutputDirectory $typeLibraries
if ($LASTEXITCODE) { throw 'Could not generate the COM headers for static analysis.' }
$selection = @()
foreach ($name in $Component) { $selection += @('--component', $name) }
foreach ($path in $File) { $selection += @('--file', $path.Replace('\', '/')) }
& python (Join-Path $PSScriptRoot 'export_compdb.py') --root $root --tracking (Join-Path $root 'build/obj') `
    --output $database --type-libraries $typeLibraries --msvc $compiler @selection
if ($LASTEXITCODE) { throw "Compilation database export failed with exit $LASTEXITCODE." }

$report = Join-Path $output 'diagnostics.log'
$analyzerLog = Join-Path $output 'analyzer.log'
& $Executable analyze --file (Join-Path $database 'compile_commands.json') --output-file $report `
    --project-root $root --threads 0 --exclude-path (Join-Path $root 'third_party') @licenseArguments `
    *> $analyzerLog
$result = $LASTEXITCODE
$inputs = @(Get-Content -Raw -LiteralPath (Join-Path $database 'compilation-inputs.json') | ConvertFrom-Json)
$reportedFiles = @(foreach ($line in (Get-Content -LiteralPath $analyzerLog)) {
    if ($line -match '^\[\s*\d+%\]\s+Analyzing:\s+(.+)$') { $Matches[1].Trim().Replace('\', '/') }
})
$analyzedFiles = @($inputs | ForEach-Object {
    $relative = [IO.Path]::GetRelativePath($root, $_.file).Replace('\', '/')
    if ($relative -in $reportedFiles -or $_.file.Replace('\', '/') -in $reportedFiles) { $relative }
} | Sort-Object -Unique)
$hasReport = Test-Path -LiteralPath $report -PathType Leaf
$completed = ($result -in 0, 2) -and $hasReport
[ordered]@{
    tool = 'PVS-Studio'
    version = $version
    installerProductVersion = $env:FBE_PVS_INSTALLER_VERSION
    platform = 'Win32'
    configuration = 'Release'
    vcToolsVersion = $env:VCToolsVersion
    status = if ($completed) { 'PASS' } else { 'FAIL' }
    exitCode = $result
    licenseExpiring = ($result -eq 2)
    units = $inputs.Count
    analyzedFiles = $analyzedFiles
    components = @($inputs.project | Sort-Object -Unique)
    diagnostics = if ($hasReport) { @(Get-Content -LiteralPath $report | Where-Object { $_.Trim() }).Count }
} | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $output 'summary.json') -Encoding utf8

Write-Host "PVS-Studio reports: $output"
if (!$completed) { throw "PVS-Studio did not complete (exit $result). See analyzer.log." }
if ($result -eq 2) { Write-Warning 'The PVS-Studio license expires within a month.' }
$global:LASTEXITCODE = 0
