function Assert-FbeOleIdSet {
    param([string[]]$Actual,[string[]]$Expected,[string]$Name)
    if ($Actual.Count -ne $Expected.Count -or ($Expected.Count -and @(Compare-Object $Expected $Actual -CaseSensitive).Count)) {
        throw "Incomplete OLE $Name matrix."
    }
}

function Assert-FbeOleProducerMatrix {
    param([Parameter(Mandatory)]$Producer,[switch]$Full)
    $nativeCases = if ($Full) { @('char','word','paragraph','within','between','section','formatted','repeat','cross-document') } else { @('word','formatted') }
    $nativeReports = if ($Full) { @('char','word','paragraph','within','between','section','formatted','repeat','cross-source','cross-target') } else { @('word','formatted') }
    $htmlCases = if ($Full) { @('queue-reentrant','queue-reentrant-post-failure','queue-description-focus','queue-description-reentrant') } else { @() }
    $theme = if ($Full) { 'PASS' } else { 'SKIP' }
    if ($Producer.stage3c -cne 'PASS' -or $Producer.nativeCopyPaste -cne 'PASS' -or
        $Producer.themeCodeClipboard -cne $theme -or $Producer.fullMatrix -isnot [bool] -or $Producer.fullMatrix -ne [bool]$Full) {
        throw 'OLE runtime did not complete the required matrix.'
    }
    Assert-FbeOleIdSet -Actual @($Producer.nativeCases) -Expected $nativeCases -Name 'native cases'
    Assert-FbeOleIdSet -Actual @($Producer.nativeReports) -Expected $nativeReports -Name 'native reports'
    Assert-FbeOleIdSet -Actual @($Producer.htmlCases) -Expected $htmlCases -Name 'HTML cases'
}

function Assert-FbeCurrentHostedOleReceipt {
    param([string]$RepositoryRoot, [string]$Platform, [string]$FbeExe)
    if ($env:GITHUB_ACTIONS -ne 'true' -or $env:RUNNER_ENVIRONMENT -ne 'github-hosted') {
        throw 'A local FULL may not delegate required early suites to a fabricated hosted run.'
    }
    $job=if ($Platform -eq 'x64') {'native-x64'} else {'build'}
    $prefix=if ($Platform -eq 'x64') {'out/x64'} else {'out'}
    $directory=Join-Path $RepositoryRoot "$prefix/tests/required-ci-runtime"
    $path=Join-Path $directory 'clipboard-ole.json'
    $producerPath=Join-Path $directory 'clipboard-ole-producer.json'
    $corePath=Join-Path $RepositoryRoot "$prefix/build-provenance/CommonCore-Release.json"
    $receipt=Get-Content -LiteralPath $path -Raw | ConvertFrom-Json
    $producer=Get-Content -LiteralPath $producerPath -Raw | ConvertFrom-Json
    $suite = & (Join-Path $PSScriptRoot 'get-required-ci-runtime-suites.ps1') | Where-Object Id -eq 'clipboard-ole'
    $commandHash = [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData([Text.Encoding]::UTF8.GetBytes($suite.Command)))
    $hash=(Get-FileHash -LiteralPath $FbeExe).Hash
    $machine=if ($Platform -eq 'x64') {'0x8664'} else {'0x014c'}
    if ($receipt.schemaVersion -ne 2 -or $receipt.result -cne 'PASS' -or $receipt.suite -cne 'clipboard-ole' -or $receipt.mode -cne 'FULL' -or
        $receipt.head -ne $env:GITHUB_SHA -or $receipt.runId -ne $env:GITHUB_RUN_ID -or $receipt.runAttempt -ne $env:GITHUB_RUN_ATTEMPT -or
        $receipt.job -ne $job -or $env:GITHUB_JOB -ne $job -or $receipt.platform -ne $Platform -or
        $receipt.machine -ne $machine -or $receipt.repository -ne $env:GITHUB_REPOSITORY -or
        $receipt.commandSha256 -ne $commandHash -or $receipt.executableSha256 -ne $hash -or
        $receipt.commonCoreSha256 -ne (Get-FileHash $corePath).Hash -or $receipt.producerSha256 -ne (Get-FileHash $producerPath).Hash -or
        $producer.status -cne 'PASS' -or $producer.cleanup -cne 'PASS' -or $producer.executableSha256 -ne $hash -or
        $producer.platform -ne $Platform -or $producer.machine -ne $machine -or $producer.head -ne $env:GITHUB_SHA -or
        $producer.runId -ne $env:GITHUB_RUN_ID -or $producer.runAttempt -ne $env:GITHUB_RUN_ATTEMPT -or
        $producer.producerId -notmatch '^[a-f0-9]{32}$' -or $producer.producerId -ne $receipt.producer.producerId -or
        ($producer | ConvertTo-Json -Depth 10 -Compress) -cne ($receipt.producer | ConvertTo-Json -Depth 10 -Compress)) {
        throw 'FULL hosted OLE receipt does not match the current build and worker evidence.'
    }
    Assert-FbeOleProducerMatrix -Producer $producer -Full
    Assert-FbeOleProducerMatrix -Producer $receipt.producer -Full
    . (Join-Path $PSScriptRoot 'CiShyUndoMatrix.ps1')
    $shyPath=Join-Path $RepositoryRoot "$prefix/tests/shy-undo-matrix/summary.json"
    if ($receipt.shyUndoSummarySha256 -notmatch '^[a-f0-9]{64}$' -or !(Test-Path -LiteralPath $shyPath -PathType Leaf) -or
        (Get-FileHash -LiteralPath $shyPath).Hash -cne $receipt.shyUndoSummarySha256) { throw 'Current hosted SHY Undo summary missing or changed.' }
    $shy=Get-Content -LiteralPath $shyPath -Raw | ConvertFrom-Json
    $shyIdentity=@{platform=$Platform;machine=$machine;executableSha256=$hash;head=$env:GITHUB_SHA;runId=$env:GITHUB_RUN_ID;runAttempt=$env:GITHUB_RUN_ATTEMPT;fixtureSha256=(Get-FileHash -LiteralPath (Join-Path $PSScriptRoot 'fixtures/soft-hyphens.fb2')).Hash}
    Assert-FbeShyUndoSummary -Summary $shy -Identity $shyIdentity -EvidenceDirectory (Split-Path -Parent $shyPath)
    . (Join-Path $PSScriptRoot 'RuntimeReportChecks.ps1')
    Assert-FbeExactRuntimeIds -Actual @($receipt.shyUndoCases) -Expected @(Get-FbeExpectedRuntimeIds 'shyUndoMatrix') -Suite 'Hosted SHY receipt'
    return (Get-FileHash -LiteralPath $path).Hash
}
