<# Run in a disposable Windows guest with a staged portable payload. #>
[CmdletBinding()]
param(
    [ValidateSet('Win32','x64')][string]$Platform = 'x64',
    [string]$InputRoot = '\\VBOXSVR\FBE_CI21_INPUT',
    [string]$ResultRoot = '\\VBOXSVR\FBE_CI21_RESULT'
)
$ErrorActionPreference = 'Stop'
$case = 'native-' + $Platform + '-' + [guid]::NewGuid().ToString('N')
$result = Join-Path $ResultRoot $case
$work = Join-Path ([IO.Path]::GetTempPath()) $case
$portable = Join-Path $work 'portable'
New-Item -ItemType Directory -Force -Path $work, $result | Out-Null
Start-Transcript -Path (Join-Path $result 'runtime.log') | Out-Null
$status = 1

function Invoke-NativeProbe($exe, $arguments, [int]$timeoutSeconds, [string]$output) {
    $proc = Start-Process -FilePath $exe -WorkingDirectory $portable -ArgumentList $arguments -PassThru -RedirectStandardOutput $output
    try {
        $null = $proc.Handle
        if (!$proc.WaitForExit($timeoutSeconds * 1000)) { throw "Timeout: $exe" }
        $proc.Refresh()
        if ($proc.ExitCode -ne 0) { throw "$exe exited $($proc.ExitCode)" }
    } finally { if (!$proc.HasExited) { Stop-Process -Id $proc.Id -Force } }
}

try {
    Get-WmiObject Win32_OperatingSystem | Format-List Version, ServicePackMajorVersion, OSArchitecture
    & robocopy (Join-Path $InputRoot $Platform) $portable /E /R:0 /W:0 /NFL /NDL /NJH /NJS
    if ($LASTEXITCODE -ge 8) { throw 'Failed to stage isolated portable runtime.' }
    $fixture = Join-Path $work 'fixture.fb2'
    Copy-Item -LiteralPath (Join-Path $InputRoot 'fixture.fb2') -Destination $fixture
    $editor = Join-Path $portable 'FBE.exe'
    $validator = Join-Path $portable 'FBV.exe'
    $batch = Join-Path $portable 'FBEConvertCLI.exe'
    foreach ($file in $editor, $validator, $batch) {
        & certutil.exe -hashfile $file SHA256
        if ($LASTEXITCODE) { throw "Could not hash $file." }
    }

    $metadata = Join-Path $result 'runtime-paths.json'
    Invoke-NativeProbe $editor @('--portable', '--print-runtime-paths') 30 $metadata
    # Windows 7 SP1 includes Windows PowerShell 2.0.
    $paths = [IO.File]::ReadAllText($metadata)
    if ($paths -notmatch ('"architecture"\s*:\s*"' + $Platform + '"') -or
        $paths -notmatch '"mode"\s*:\s*"portable"') { throw 'Unexpected app architecture or deployment mode.' }

    $env:FBE_NEXT_TEST_MODE = '1'
    $env:FBE_NEXT_TEST_SCENARIO = 'xml-search-engine-2'
    $checksPath = Join-Path $work 'xml-native.txt'
    try {
        Invoke-NativeProbe $editor @('--portable', '-b', ('"' + $checksPath + '"'), ('"' + $fixture + '"')) 125 (Join-Path $result 'editor-stdout.log')
    } finally {
        Remove-Item Env:\FBE_NEXT_TEST_SCENARIO, Env:\FBE_NEXT_TEST_MODE -ErrorAction SilentlyContinue
    }
    Copy-Item -LiteralPath $checksPath -Destination $result
    $checks = @(Get-Content -LiteralPath $checksPath)
    if ($checks.Count -lt 25 -or @($checks | Where-Object { $_ -notmatch '^[a-z0-9-]+=1$' }).Count) {
        throw 'XML Search Engine 2.0 failed.'
    }
    "XML Search Engine 2.0 passed ($($checks.Count) assertions)."

    $docx = Join-Path $work 'fixture.docx'
    Invoke-NativeProbe $batch @('export', ('"' + $fixture + '"'), '--format', 'docx', '--output-file', ('"' + $docx + '"'), '--no-report') 60 (Join-Path $result 'converter-stdout.log')
    if (!(Test-Path -LiteralPath $docx -PathType Leaf)) { throw 'DOCX output is missing.' }
    Copy-Item -LiteralPath $docx -Destination $result

    $fbv = Start-Process -FilePath $validator -WorkingDirectory $portable -ArgumentList ('"' + $fixture + '"') -PassThru
    try {
        $timer = [Diagnostics.Stopwatch]::StartNew()
        do {
            Start-Sleep -Milliseconds 250
            $fbv.Refresh()
        } until ($fbv.HasExited -or $fbv.MainWindowHandle -ne [IntPtr]::Zero -or $timer.Elapsed.TotalSeconds -ge 25)
        if ($fbv.HasExited -or $fbv.MainWindowHandle -eq [IntPtr]::Zero) { throw 'No FBV window.' }
        "FBV window: $($fbv.MainWindowTitle)"
        [void]$fbv.CloseMainWindow()
        [void]$fbv.WaitForExit(5000)
    } finally { if (!$fbv.HasExited) { Stop-Process -Id $fbv.Id -Force } }
    $status = 0
} catch {
    $_ | Format-List * -Force
} finally {
    [IO.File]::WriteAllText((Join-Path $result 'exit.txt'), [string]$status)
    Stop-Transcript | Out-Null
}
exit $status
