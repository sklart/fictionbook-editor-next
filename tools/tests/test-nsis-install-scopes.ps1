<# Exercises NSIS' test-only deployment branches without installing FBE. #>
[CmdletBinding()]
param([string]$TestDirectory, [ValidateSet('Win32','x64')][string]$Platform = 'Win32')

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$installerDirectory = Join-Path $root 'packaging\nsis\Installer'
$testsDirectory = [IO.Path]::GetFullPath((Join-Path $root 'out\tests')) + [IO.Path]::DirectorySeparatorChar
if ($TestDirectory) {
    $testRoot = [IO.Path]::GetFullPath($TestDirectory)
    if (-not $testRoot.StartsWith($testsDirectory, [StringComparison]::OrdinalIgnoreCase)) { throw 'NSIS scope artifacts must stay inside out/tests.' }
    if (Test-Path -LiteralPath $testRoot) { throw 'Use a fresh isolated TestDirectory to preserve previous scope evidence.' }
}
$testProductName = 'FBE-Scope-Probe-' + [guid]::NewGuid().ToString('N')
$testUninstallKey = 'Software\Microsoft\Windows\CurrentVersion\Uninstall\' + $testProductName
$expectedDirectoryName = if ($Platform -eq 'x64') { "$testProductName x64" } else { $testProductName }
$makensis = & (Join-Path $root 'tools\build\resolve-nsis.ps1')
if ($LASTEXITCODE -ne 0 -or -not $makensis) { throw 'Unable to resolve makensis for NSIS scope smoke.' }

function Get-RegistrySnapshot([string]$Key) {
    $previousErrorActionPreference = $ErrorActionPreference
    try {
        $ErrorActionPreference = 'Continue'
        $output = & reg.exe query $Key /s 2>&1
    }
    finally {
        $ErrorActionPreference = $previousErrorActionPreference
    }
    if ($LASTEXITCODE -eq 1) { return '<absent>' }
    if ($LASTEXITCODE -ne 0) { throw "reg.exe query failed for ${Key}: $output" }
    return (($output | ForEach-Object { [string]$_ }) -join "`n").Trim()
}
function Read-Probe([string]$Path) {
    $result = @{}
    foreach ($line in Get-Content -LiteralPath $Path) {
        $pair = $line -split '=', 2
        if ($pair.Count -eq 2) { $result[$pair[0]] = $pair[1] }
    }
    return $result
}
function Invoke-ScopeProbe([string]$Name, [string[]]$Defines, [string[]]$RunArguments, [switch]$LongPath) {
    $directory = Join-Path $testRoot $Name
    New-Item -ItemType Directory -Path $directory -Force | Out-Null
    $setup = Join-Path $directory 'scope-probe.exe'
    if ($Platform -eq 'x64') { $Defines += '/DFBE_PAYLOAD_X64' }
    $arguments = @(
        '/V4',
        '/X!addincludedir ..\NSIS',
        '/X!addplugindir /x86-unicode ..\NSIS',
        ('/DINPUTDIR=' + $inputDirectory),
        ('/DOUTPUTFILE=' + $setup),
        # Scope probes embed no shell payload; these valid-format placeholders are unused.
        ('/DFBE_SHELL_X86_SHA256=' + ('0' * 64)),
        ('/DFBE_SHELL_X64_SHA256=' + ('0' * 64)),
        ('/DFBE_SCHEMA_SHA256=' + ('0' * 64)),
        '/DFBE_DEPLOYMENT_TEST_SCOPE_PROBE=1',
        ('/DPRODUCT_NAME=' + $testProductName),
        ('/DFBE_DEPLOYMENT_TEST_ROOT=' + $directory),
        ('/DFBE_INSTALLER_PAYLOAD_LOG_DIRECTORY=' + $directory)
    ) + $Defines + @('MakeInstaller.nsi')
    $start = New-Object Diagnostics.ProcessStartInfo
    $start.FileName = $makensis
    $start.Arguments = ($arguments | ForEach-Object { '"' + $_ + '"' }) -join ' '
    $start.WorkingDirectory = $installerDirectory
    $start.UseShellExecute = $false
    $start.CreateNoWindow = $true
    $start.RedirectStandardOutput = $true
    $start.RedirectStandardError = $true
    # Synthetic marker detects future accidental environment serialization.
    $secretCanary = 'FbeDiagnosticCanary-' + [guid]::NewGuid().ToString('N')
    $start.EnvironmentVariables['FBE_DIAGNOSTIC_SECRET_CANARY'] = $secretCanary
    if ($LongPath) {
        # cmd.exe drops an inherited PATH longer than 8191 characters. The host must
        # still start through !system, without changing the parent gate environment.
        $start.EnvironmentVariables['Path'] = ('C:\FbeScopePathPadding;' * 450) + $env:Path
    }
    # Deliberate allowlist: never serialize the inherited environment, PATH
    # contents, credentials or arbitrary environment-variable names/values.
    $nestedHostBinary = if ([Environment]::Is64BitOperatingSystem) { 'SysWOW64' } else { 'System32' }
    $meta = @{
        exe=$makensis; commandLine=('"' + $makensis + '" ' + $start.Arguments)
        arguments=$arguments; cwd=$installerDirectory; pathLength=$start.EnvironmentVariables['Path'].Length
        makensisVersion=(& $makensis /VERSION | Out-String).Trim()
        driverPowerShell=$PSVersionTable.PSVersion.ToString()
        nestedHost=(Join-Path $env:SystemRoot 'System32\WindowsPowerShell\v1.0\powershell.exe')
        nestedHostVersion=[Diagnostics.FileVersionInfo]::GetVersionInfo((Join-Path $env:SystemRoot ($nestedHostBinary + '\WindowsPowerShell\v1.0\powershell.exe'))).FileVersion
    }
    $process = New-Object Diagnostics.Process
    $process.StartInfo = $start
    $stdout = [IO.File]::Create((Join-Path $directory 'makensis.stdout.log'))
    $stderr = [IO.File]::Create((Join-Path $directory 'makensis.stderr.log'))
    try {
        if (-not $process.Start()) { throw 'Could not start makensis.' }
        $outTask = $process.StandardOutput.BaseStream.CopyToAsync($stdout)
        $errTask = $process.StandardError.BaseStream.CopyToAsync($stderr)
        $process.WaitForExit()
        $null = $outTask.GetAwaiter().GetResult()
        $null = $errTask.GetAwaiter().GetResult()
        $meta.exitCode = $process.ExitCode
    }
    finally {
        $stdout.Dispose(); $stderr.Dispose(); $process.Dispose()
        $meta | ConvertTo-Json -Depth 4 | Set-Content (Join-Path $directory 'compile.json')
    }
    $compilerOutput = Get-Content -Raw -LiteralPath (Join-Path $directory 'makensis.stdout.log')
    $nestedCommand = [regex]::Match($compilerOutput, '(?m)^!system: "(.+)"\r?$')
    $nestedExit = [regex]::Match($compilerOutput, '(?m)^!system: returned (-?\d+)')
    $meta.nestedCommandLine = $nestedCommand.Groups[1].Value
    $meta.nestedExitCode = if ($nestedExit.Success) { [int]$nestedExit.Groups[1].Value } else { $null }
    $meta | ConvertTo-Json -Depth 4 | Set-Content (Join-Path $directory 'compile.json')
    foreach ($diagnostic in Get-ChildItem -LiteralPath $directory -File | Where-Object { $_.Extension -in '.json','.log' }) {
        if ([IO.File]::ReadAllText($diagnostic.FullName).Contains($secretCanary)) {
            throw "Inherited secret canary leaked into diagnostics: $($diagnostic.FullName)"
        }
    }
    if ($meta.exitCode -ne 0) { throw "makensis failed for $Name scope probe; full diagnostics: $directory" }
    if (-not $nestedCommand.Success -or -not $nestedExit.Success -or $meta.nestedExitCode -ne 0) { throw "Missing successful mandatory !system verification: $directory" }
    $process = Start-Process -FilePath $setup -ArgumentList $RunArguments -Wait -PassThru -WindowStyle Hidden
    if ($process.ExitCode -ne 0) { throw "NSIS $Name scope probe exited with $($process.ExitCode)." }
    $probe = Join-Path $directory 'deployment-scope.txt'
    if (-not (Test-Path -LiteralPath $probe -PathType Leaf)) { throw "NSIS $Name scope probe did not write its result." }
    return @{ Directory = $directory; State = Read-Probe $probe }
}

$registryKeys = @(
    'HKCU\Software\Microsoft\Windows\CurrentVersion\Uninstall\FictionBook Editor Next',
    'HKLM\Software\Microsoft\Windows\CurrentVersion\Uninstall\FictionBook Editor Next',
    'HKCU\Software\Classes\FictionBook.2', 'HKLM\Software\Classes\FictionBook.2'
)
$before = @{}; foreach ($key in $registryKeys) { $before[$key] = Get-RegistrySnapshot $key }
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
$scratch = $null; $passed = $false; $ownsTestRegistry = $false
if (-not $TestDirectory) { $scratch = New-IsolatedFbeScratchDirectory -Name 'nsis-scopes' -RuntimePayload; $testRoot = $scratch.Root }
$inputDirectory = Join-Path $testRoot 'input'
try {
New-Item -ItemType Directory -Path $inputDirectory -Force | Out-Null
foreach ($license in @('LICENSE', 'gpl-3.0.ru.txt', 'gpl-3.0.ua.txt')) {
    Set-Content -LiteralPath (Join-Path $inputDirectory $license) -Value 'NSIS deployment scope test fixture.' -Encoding ASCII
}
$current = Invoke-ScopeProbe 'current' @() @('/S', '/CURRENTUSER', '/RECOVERSHELL')
if ($current.State.DeploymentMode -ne 'installed' -or $current.State.InstallScope -ne 'current' -or
    $current.State.UninstallRegistryRoot -ne 'HKCU' -or $current.State.ProductionPath -notmatch ('\\Programs\\' + [regex]::Escape($expectedDirectoryName) + '$')) {
    throw "Current User scope probe returned an unexpected state: $($current.State | Out-String)"
}
if ($current.State.ProductionPath -match 'Program Files') { throw 'Current User scope selected Program Files semantics.' }

if ($current.State.ShellRecoveryRequested -ne '1') { throw 'Explicit shell recovery request was lost.' }
$installerSource=Get-Content -Raw -LiteralPath (Join-Path $installerDirectory 'MakeInstaller.nsi')
if (-not $installerSource.Contains('!insertmacro FBE_RestoreElevationVar $ShellRecoveryRequested')) { throw 'Shell recovery request is not transferred through existing elevation state restoration.' }

$allUsers = Invoke-ScopeProbe 'allusers' @() @('/S', '/ALLUSERS')
if ($allUsers.State.DeploymentMode -ne 'installed' -or $allUsers.State.InstallScope -ne 'allusers' -or
    $allUsers.State.UninstallRegistryRoot -ne 'HKLM' -or $allUsers.State.ProductionPath -notmatch 'Program Files' -or
    (Split-Path -Leaf $allUsers.State.ProductionPath) -ne $expectedDirectoryName -or
    ($Platform -eq 'x64' -and $allUsers.State.ProductionPath -match '\(x86\)')) {
    throw "All Users scope probe returned an unexpected state: $($allUsers.State | Out-String)"
}

# A synthetic current-user registration must still make the all-users probe
# reject the conflicting scope. Never write or remove the real product key.
$existingTestRegistry = [Microsoft.Win32.Registry]::CurrentUser.OpenSubKey($testUninstallKey)
if ($existingTestRegistry) { $existingTestRegistry.Dispose(); throw 'Synthetic registry key already exists; refusing to overwrite.' }
$testRegistry = [Microsoft.Win32.Registry]::CurrentUser.CreateSubKey($testUninstallKey)
$ownsTestRegistry = $true
try { $testRegistry.SetValue('InstallLocation', 'C:\FBE-synthetic-conflict') } finally { $testRegistry.Dispose() }
try {
    $conflict = Start-Process -FilePath (Join-Path $allUsers.Directory 'scope-probe.exe') -ArgumentList @('/S', '/ALLUSERS') -Wait -PassThru -WindowStyle Hidden
    if ($conflict.ExitCode -ne 183) { throw "NSIS all-users conflict should return 183, got $($conflict.ExitCode)." }
    Write-Host 'NSIS synthetic scope conflict rejected with exit 183.'
} finally { [Microsoft.Win32.Registry]::CurrentUser.DeleteSubKeyTree($testUninstallKey, $false); $ownsTestRegistry = $false }

$portable = Invoke-ScopeProbe 'portable' @() @('/S', '/PORTABLE')
if ($portable.State.DeploymentMode -ne 'portable' -or $portable.State.InstallScope -ne 'current') {
    throw "Portable scope probe returned an unexpected state: $($portable.State | Out-String)"
}
foreach ($path in @('portable.ini', 'Data\Settings', 'Data\Scripts', 'Data\Dictionaries', 'Data\Themes', 'Data\Logs', 'Data\Diagnostics', 'Data\Recovery', 'Data\Cache', 'Data\Temp')) {
    if (-not (Test-Path -LiteralPath (Join-Path $portable.Directory $path))) { throw "Portable NSIS probe missed $path." }
}
if (Test-Path -LiteralPath (Join-Path $portable.Directory 'uninst.exe')) { throw 'Portable NSIS probe created an uninstaller.' }

$transitions = Invoke-ScopeProbe 'scope-transitions' @('/DFBE_DEPLOYMENT_TEST_SCOPE_TRANSITIONS=1') @('/S', '/CURRENTUSER')
if ($transitions.State.ScopeTransitions -ne 'passed') { throw "NSIS scope path transition regression failed: $($transitions.State | Out-String)" }

$longPath = Invoke-ScopeProbe 'long-path' @() @('/S', '/CURRENTUSER') -LongPath
if ($longPath.State.InstallScope -ne 'current') { throw 'Long PATH scope probe returned an unexpected scope.' }

foreach ($key in $registryKeys) {
    if ((Get-RegistrySnapshot $key) -cne $before[$key]) { throw "NSIS scope probe changed registry state: $key" }
}
Write-Host 'NSIS current-user, all-users and portable scope behavior passed.'
$passed = $true
} catch {
    if ($scratch) { [IO.File]::WriteAllText((Join-Path $testRoot 'error.txt'), ($_ | Out-String), [Text.UTF8Encoding]::new($false)) }
    throw
} finally {
    if ($ownsTestRegistry) { [Microsoft.Win32.Registry]::CurrentUser.DeleteSubKeyTree($testUninstallKey, $false) }
    if ($scratch) { Complete-IsolatedFbeRuntime -Isolation $scratch -Passed $passed }
}
# reg.exe returns 1 for an absent key, which is an expected observation above.
# Do not leak that native status after every contract assertion has succeeded.
exit 0
