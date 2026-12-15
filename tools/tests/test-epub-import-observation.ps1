$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'EpubImportExpectation.ps1')
. (Join-Path $PSScriptRoot 'SanitizerHarness.ps1')

$root = Join-Path ([IO.Path]::GetTempPath()) ('fbe-epub-assertions-' + [guid]::NewGuid().ToString('N'))
$null = New-Item -ItemType Directory -Path $root
try {
    $source = Join-Path $root 'input.epub'
    $output = Join-Path $root 'output.fb2'
    $arguments = @{ InputPath = $source; OutputPath = $output; LogPath = 'fixture' }
    $diagnostic = "${source}: fixture rejection"

    function Require-Failure([scriptblock]$Run, [string]$Expected) {
        try {
            & $Run
        } catch {
            if ($_.Exception.Message -like "$Expected*") { return }
            throw
        }
        throw "Fixture was accepted: $Expected"
    }

    Assert-FbeEpubImportResult @arguments -ExpectSuccess $false -ExitCode 5 -Stderr $diagnostic
    foreach ($exitCode in 0,1,2,-1073741819) {
        Require-Failure { Assert-FbeEpubImportResult @arguments -ExpectSuccess $false -ExitCode $exitCode -Stderr $diagnostic } 'Expected CLI refusal'
    }
    Require-Failure { Assert-FbeEpubImportResult @arguments -ExpectSuccess $false -ExitCode 5 -Stderr '' } 'Expected CLI refusal'
    Require-Failure { Assert-FbeEpubImportResult @arguments -ExpectSuccess $false -ExitCode 5 -Stderr 'unrelated error' } 'Expected CLI refusal'
    Require-Failure { Assert-FbeEpubImportResult @arguments -ExpectSuccess $true -ExitCode 0 -Stderr '' } 'Valid EPUB import failed'
    Set-Content -LiteralPath $output '<FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0">FIRST_REQUIRED_CHAPTER LAST_REQUIRED_CHAPTER</FictionBook>'
    Assert-FbeEpubImportResult @arguments -ExpectSuccess $true -ExitCode 1 -Stderr ''
    Require-Failure { Assert-FbeEpubImportResult @arguments -ExpectSuccess $false -ExitCode 5 -Stderr $diagnostic } 'Expected CLI refusal'
    Set-Content -LiteralPath $output '<FB2 FIRST_REQUIRED_CHAPTER LAST_REQUIRED_CHAPTER'
    Require-Failure { Assert-FbeEpubImportResult @arguments -ExpectSuccess $true -ExitCode 0 -Stderr '' } 'Valid EPUB import produced malformed XML'

    $case = 'release.fbe-batch-conversion-runtime.1'
    $cli = @{ Id=100; Name='FBEConvertCLI.exe'; ExitCode=5; Instrumented=$true }
    $other = @{ Id=101; Name='FBE.exe'; ExitCode=5; Instrumented=$true }
    $uninstrumented = @{ Id=102; Name='FBEConvertCLI.exe'; ExitCode=5; Instrumented=$false }
    $failure = @{ Id=103; Name='FBEConvertCLI.exe'; ExitCode=13; Instrumented=$true }
    $confirmed = Get-FbeObservedEpubRefusal -CaseName $case -WorkerExit 0 -Children $cli,$other,$uninstrumented,$failure
    if (!$confirmed.confirmed -or @($confirmed.processes).Count -ne 1 -or $confirmed.processes[0] -ne 100) {
        throw 'Only the instrumented CLI with exit 5 may match the accepted refusal.'
    }
    foreach ($observation in @(
        (Get-FbeObservedEpubRefusal -CaseName $case -WorkerExit 1 -Children $cli),
        (Get-FbeObservedEpubRefusal -CaseName $case -WorkerExit 0 -Children $other,$uninstrumented,$failure),
        (Get-FbeObservedEpubRefusal -CaseName $case -WorkerExit 0 -Children $cli,$cli),
        (Get-FbeObservedEpubRefusal -CaseName 'release.other.1' -WorkerExit 0 -Children $cli)
    )) {
        if ($observation.confirmed -or @($observation.processes | Where-Object { $_ }).Count) {
            throw 'Unexpected process or worker exit was accepted as an EPUB refusal.'
        }
    }
    Write-Host 'EPUB exit, result and sanitizer-observation controls passed.'
} finally {
    foreach ($path in $source,$output) {
        if (Test-Path -LiteralPath $path) { Remove-Item -LiteralPath $path }
    }
    Remove-Item -LiteralPath $root
}
