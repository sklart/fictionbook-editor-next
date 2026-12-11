[CmdletBinding()]
param(
    [ValidateRange(10, 600)][int]$TimeoutSeconds = 90,
    [switch]$HiddenDesktop
)

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
& (Join-Path $root 'tools\build\Import-VsDevEnvironment.ps1') -Arch x86 -HostArch x64 -PlatformToolset v143
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
$scratch = New-IsolatedFbeScratchDirectory -Name 'font-preview-combo'
$exe = Join-Path $scratch.Root 'font-preview-combo-runtime.exe'
$object = Join-Path $scratch.Root 'font-preview-combo-runtime.obj'
$stdout = Join-Path $scratch.Root 'runtime.stdout.log'
$stderr = Join-Path $scratch.Root 'runtime.stderr.log'
$passed = $false
$desktop = $null
try {
    & cl.exe /nologo /EHsc /std:c++17 /W4 /WX /utf-8 /DUNICODE /D_UNICODE "/Fo:$object" "/Fe:$exe" `
        (Join-Path $PSScriptRoot 'font-preview-combo-runtime.cpp') /link user32.lib gdi32.lib comctl32.lib
    if ($LASTEXITCODE -ne 0) { throw 'Font picker runtime harness did not compile.' }
    if ($HiddenDesktop) {
        if (-not ('FbeHiddenWindowsDesktop' -as [type])) {
            Add-Type -Path (Join-Path $PSScriptRoot 'HiddenWindowsDesktop.cs')
        }
        $inputBefore = [FbeHiddenWindowsDesktop]::InputDesktopName()
        $desktop = [FbeHiddenWindowsDesktop]::new()
        $command = @'
$ErrorActionPreference = 'Stop'
& $env:FBE_FONT_PROBE_EXE > $env:FBE_FONT_PROBE_STDOUT 2> $env:FBE_FONT_PROBE_STDERR
exit $LASTEXITCODE
'@
        $process = $desktop.Start((Get-Command pwsh).Source, $scratch.Root,
            [string[]]@('-NoLogo', '-NoProfile', '-Command', $command), @{
                FBE_FONT_PROBE_EXE = $exe
                FBE_FONT_PROBE_STDOUT = $stdout
                FBE_FONT_PROBE_STDERR = $stderr
            })
        $exitCode = Wait-IsolatedFbeProcess -Process $process -Isolation $scratch -Scenario 'font-preview' `
            -Report $stdout -TimeoutSeconds $TimeoutSeconds
        if ([FbeHiddenWindowsDesktop]::InputDesktopName() -ne $inputBefore) {
            throw 'The input desktop changed during the font picker test.'
        }
    } else {
        $process = Start-Process -FilePath $exe -PassThru -WindowStyle Hidden -RedirectStandardOutput $stdout -RedirectStandardError $stderr
        if (!$process.WaitForExit($TimeoutSeconds * 1000)) {
            Stop-Process -Id $process.Id -Force
            $process.WaitForExit()
            throw "Font picker runtime harness timed out after $TimeoutSeconds seconds."
        }
        $exitCode = $process.ExitCode
    }
    Get-Content -LiteralPath $stdout, $stderr | Write-Host
    if ($exitCode -ne 0) { throw "Font picker runtime harness failed: $exitCode" }
    $passed = $true
} finally {
    try { Complete-IsolatedFbeRuntime -Isolation $scratch -Passed $passed }
    finally { if ($desktop) { $desktop.Dispose() } }
}
