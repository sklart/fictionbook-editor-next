# Functions shared by the verifier, its isolated launcher and packager.
function Get-FbeReleaseVerificationIdentity {
    param([string]$RepositoryRoot, [string]$Platform, [string]$Configuration,
        [string]$ReleaseVersion, [string]$BatchOutputDirectory)

    $prefix = if ($Platform -eq 'x64') { 'out/x64' } else { 'out' }
    $output = Join-Path $RepositoryRoot "$prefix/$Configuration"
    $provenance = Join-Path $RepositoryRoot "$prefix/build-provenance"
    if (!$BatchOutputDirectory) { $BatchOutputDirectory = $output }
    $core = Join-Path $provenance "CommonCore-$Configuration.json"
    $runtime = Join-Path $provenance "Runtime-$Configuration.json"
    $commonArguments = @{Action='Validate'; Kind='CommonCore'; Platform=$Platform; Configuration=$Configuration; CommonDirectory=$output; ReleaseVersion=$ReleaseVersion}
    & (Join-Path $PSScriptRoot 'build-provenance.ps1') @commonArguments | Out-Host
    $runtimeArguments = @{Action='Validate'; Kind='Runtime'; Platform=$Platform; Configuration=$Configuration
        ProfileDirectory=(Join-Path $RepositoryRoot "$prefix/editor-runtime"); BatchDirectory=$BatchOutputDirectory; ReleaseVersion=$ReleaseVersion}
    & (Join-Path $PSScriptRoot 'build-provenance.ps1') @runtimeArguments | Out-Host
    $manifest = Get-Content -LiteralPath $core -Raw | ConvertFrom-Json
    if ($manifest.releaseVersion -cne $ReleaseVersion -or $manifest.gitCommit -notmatch '^[a-f0-9]{40}$') {
        throw 'Release verification requires matching build version and source revision.'
    }
    . (Join-Path $PSScriptRoot 'PeBinaryMetrics.ps1')
    $exe = Join-Path $output 'FBE.exe'
    $machine = (Get-FbePeMetrics -Path $exe).machine
    $expectedMachine = if ($Platform -eq 'x64') { '0x8664' } else { '0x014c' }
    if ($machine -ne $expectedMachine) { throw 'Release verification executable has the wrong PE machine.' }
    return [ordered]@{
        sourceRevision = $manifest.gitCommit
        platform = $Platform
        configuration = $Configuration
        releaseVersion = $ReleaseVersion
        executableSha256 = (Get-FileHash -LiteralPath $exe).Hash
        machine = $machine
        commonCoreSha256 = (Get-FileHash -LiteralPath $core).Hash
        runtimeSha256 = (Get-FileHash -LiteralPath $runtime).Hash
        runId = [string]$env:GITHUB_RUN_ID
        runAttempt = [string]$env:GITHUB_RUN_ATTEMPT
    }
}

function Get-FbeVerificationId {
    param([Parameter(Mandatory)][string]$Platform)
    if ($env:GITHUB_ACTIONS -eq 'true') {
        if ($env:GITHUB_RUN_ID -notmatch '^\d+$' -or $env:GITHUB_RUN_ATTEMPT -notmatch '^\d+$') {
            throw 'Cannot determine CI verification run and attempt.'
        }
        return "$($env:GITHUB_RUN_ID)-$($env:GITHUB_RUN_ATTEMPT)-$Platform"
    }
    return [guid]::NewGuid().ToString('N')
}

function Write-FbeVerificationReceipt {
    param([Parameter(Mandatory)][string]$Path, [Parameter(Mandatory)]$Receipt)
    $resolved = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Path)
    New-Item -ItemType Directory -Force -Path (Split-Path -Parent $resolved) | Out-Null
    $temporary = "$resolved.$([guid]::NewGuid().ToString('N')).tmp"
    $Receipt | ConvertTo-Json -Depth 10 | Set-Content -LiteralPath $temporary -Encoding utf8NoBOM
    [IO.File]::Move($temporary, $resolved, $true)
}

function Get-FbeVerificationP0 {
    param([Parameter(Mandatory)][string]$Directory, [Parameter(Mandatory)]$Identity, [switch]$Full)
    $files = @(Get-ChildItem -LiteralPath $Directory -Directory | ForEach-Object { Get-Item -LiteralPath (Join-Path $_.FullName 'summary.json') -ErrorAction SilentlyContinue })
    if ($files.Count -ne 1) { throw 'Release verification requires exactly one new P0 summary.' }
    $summary = Get-Content -LiteralPath $files[0].FullName -Raw | ConvertFrom-Json
    $contour = if ($Full) { 'FULL' } else { 'FAST' }
    $ids = @($summary.results.id)
    if ($summary.status -ne 'PASS' -or $summary.sha -ne $Identity.sourceRevision -or
        $summary.executableSha256 -ne $Identity.executableSha256 -or $summary.platform -ne $Identity.platform -or $summary.contour -ne $contour -or
        @($summary.results | Where-Object status -ne 'PASS').Count) {
        throw 'Release verification P0 summary is incomplete, stale or unsuccessful.'
    }
    Assert-FbeVerificationP0Ids -Ids $ids -Full:$Full
    . (Join-Path $PSScriptRoot '../tests/RuntimeReportChecks.ps1')
    $suite = if ($Full) { 'prereleaseP0Full' } else { 'prereleaseP0Fast' }
    Assert-FbeCompletedRunRecords -Rows $summary.results -Expected @(Get-FbeExpectedRuntimeIds $suite) -Suite $suite
    $runDirectory = $files[0].Directory.FullName
    foreach ($row in $summary.results) {
        $log = Join-Path $runDirectory ($row.id + '.log')
        if (!(Test-Path -LiteralPath $log -PathType Leaf) -or $row.logBytes -le 0 -or
            (Get-Item -LiteralPath $log).Length -ne $row.logBytes -or (Get-FileHash -LiteralPath $log).Hash -ine $row.logSha256) {
            throw "P0 evidence is missing or changed: $($row.id)"
        }
    }
    if ($Full) {
        $nestedPath = Join-Path $runDirectory 'binary-dirty/summary.json'
        $binaryResult = $summary.results | Where-Object id -eq 'binary-dirty'
        if (!(Test-Path -LiteralPath $nestedPath -PathType Leaf) -or (Get-FileHash -LiteralPath $nestedPath).Hash -ine $binaryResult.nestedSummarySha256) { throw 'Nested binary-dirty summary is missing or changed.' }
        $nested = Get-Content -LiteralPath $nestedPath -Raw | ConvertFrom-Json
        if ($nested.status -ne 'PASS' -or $nested.contour -ne 'FULL' -or $nested.runId -ne $summary.runId -or $nested.platform -ne $Identity.platform -or $nested.executableSha256 -ne $Identity.executableSha256) { throw 'Nested binary-dirty summary identity or status mismatch.' }
        Assert-FbeCompletedRunRecords -Rows $nested.results -Expected @(Get-FbeExpectedRuntimeIds 'binaryDirty') -Suite 'binaryDirty'
        foreach ($row in $nested.results) {
            $log = Join-Path (Split-Path -Parent $nestedPath) ($row.id + '.txt')
            if (!(Test-Path -LiteralPath $log -PathType Leaf) -or $row.logBytes -le 0 -or (Get-Item -LiteralPath $log).Length -ne $row.logBytes -or (Get-FileHash -LiteralPath $log).Hash -ine $row.logSha256) { throw "Binary dirty evidence is missing or changed: $($row.id)" }
            Assert-FbeBinaryDirtyState -Case $row.id -State (Get-Content -LiteralPath $log -Raw) -ExitCode $row.exitCode
        }
    }
    return [ordered]@{ contour=$contour; ids=$ids; summarySha256=(Get-FileHash -LiteralPath $files[0].FullName).Hash }
}

function Assert-FbeVerificationP0Ids {
    param([string[]]$Ids, [switch]$Full)
    $expected = @('issue72-history','issue72-normal-save-valid','issue72-normal-save-nested',
        'issue72-normal-save-as-nested','issue72-save-valid','save-timer-save-body','save-timer-save-description',
        'recovery-history','reentrant-close','description-script-save')
    if ($Full) {
        $expected += @('issue72-full','issue72-normal-save-as-valid','issue72-save-nested',
            'issue72-save-as-valid','issue72-save-as-nested','issue72-after-source','issue72-after-validate',
            'save-timer-save-as-body','save-timer-save-as-description','save-hook-body','save-hook-description',
            'recovery-binary','recovery-write-error','recovery-source-invalid','binary-dirty')
    } else {
        $expected += @('binary-save-error','binary-reentrant-save')
    }
    if ($Ids.Count -ne $expected.Count -or @(Compare-Object -ReferenceObject $expected -DifferenceObject $Ids -CaseSensitive).Count) {
        throw 'Release verification has missing, duplicated or unexpected P0 IDs.'
    }
}

function Assert-FbeVerificationReceipt {
    param([Parameter(Mandatory)][string]$Path, [Parameter(Mandatory)]$Identity,
        [Parameter(Mandatory)][string]$VerificationId, [switch]$FullValidation)

    if (!(Test-Path -LiteralPath $Path -PathType Leaf)) { throw 'Release verification receipt is missing.' }
    $receipt = Get-Content -LiteralPath $Path -Raw | ConvertFrom-Json
    $mode = if ($FullValidation) { 'FULL' } else { 'FAST' }
    $skips = @($receipt.skips)
    $expectedStatus = if ($skips.Count) { 'COMPLETE_WITH_SKIPS' } else { 'PASS' }
    if ($receipt.schemaVersion -ne 1 -or $receipt.status -cne $expectedStatus -or
        $receipt.verificationId -cne $VerificationId -or $receipt.contour -cne $mode -or
        !$receipt.completedUtc -or $receipt.reachedEnd -isnot [bool] -or !$receipt.reachedEnd) {
        throw 'Release verification did not complete the selected contour.'
    }
    foreach ($field in $Identity.Keys) {
        if (!$receipt.PSObject.Properties[$field] -or [string]$receipt.$field -ine [string]$Identity[$field]) {
            throw "Release verification receipt has mismatched ${field}."
        }
    }
    if ($FullValidation -and $skips.Count) { throw 'FULL release verification has skipped mandatory checks.' }
    if ($FullValidation -and $Identity.runId -and $receipt.hostedOleReceiptSha256 -notmatch '^[a-f0-9]{64}$') {
        throw 'FULL release verification receipt has no current hosted OLE evidence.'
    }
    if ($skips.Count -gt 1 -or @($skips | Where-Object { $_ -cne 'user COM registration smoke' }).Count) {
        throw 'Release verification receipt contains unexpected skipped checks.'
    }
    if (!$receipt.p0 -or $receipt.p0.contour -ne $mode -or
        $receipt.p0.summarySha256 -notmatch '^[0-9a-f]{64}$') {
        throw 'Release verification receipt has incomplete P0 evidence.'
    }
    Assert-FbeVerificationP0Ids -Ids @($receipt.p0.ids) -Full:$FullValidation
}

function ConvertTo-FbeChildArguments {
    param([Parameter(Mandatory)][hashtable]$Arguments)
    return @(
        foreach ($entry in $Arguments.GetEnumerator()) {
            if ($entry.Value -is [bool] -or $entry.Value -is [switch]) {
                if ($entry.Value) { "-$($entry.Key)" }
            } elseif ($null -ne $entry.Value -and [string]$entry.Value) {
                "-$($entry.Key)"
                [string]$entry.Value
            }
        }
    )
}

function Invoke-FbeCheckedScriptChild {
    param([Parameter(Mandatory)][string]$Script, [Parameter(Mandatory)][hashtable]$Arguments)
    $PSNativeCommandUseErrorActionPreference = $false
    $childArguments = @(ConvertTo-FbeChildArguments -Arguments $Arguments)
    & (Join-Path $PSHOME 'pwsh.exe') -NoLogo -NoProfile -File $Script @childArguments
    $code = $LASTEXITCODE
    if ($code -ne 0) { throw "Child script $Script failed (exit $code)." }
}

function Invoke-FbeVerifiedChild {
    param([Parameter(Mandatory)][string]$Script, [Parameter(Mandatory)][hashtable]$Arguments,
        [Parameter(Mandatory)][string]$ReceiptPath, [Parameter(Mandatory)]$Identity,
        [Parameter(Mandatory)][string]$VerificationId, [switch]$FullValidation)

    # A previous PASS is replaced even if the child exits 0 before reporting.
    Write-FbeVerificationReceipt -Path $ReceiptPath -Receipt @{
        schemaVersion=1; status='RUNNING'; verificationId=$VerificationId
    }
    $childArguments = @(ConvertTo-FbeChildArguments -Arguments $Arguments)
    $childArguments += @('-VerificationReport',$ReceiptPath,'-VerificationId',$VerificationId)
    $code = 0
    $PSNativeCommandUseErrorActionPreference = $false
    try {
        # Inspect the actual child process exit. Do not rely on powershell
        # script invocation preserving its LASTEXITCODE for later steps.
        & (Join-Path $PSHOME 'pwsh.exe') -NoLogo -NoProfile -File $Script @childArguments
        $code = $LASTEXITCODE
        if ($code -ne 0) { throw "Release verification child failed (exit $code)." }
        Assert-FbeVerificationReceipt -Path $ReceiptPath -Identity $Identity -VerificationId $VerificationId -FullValidation:$FullValidation
    } catch {
        Write-FbeVerificationReceipt -Path $ReceiptPath -Receipt @{
            schemaVersion=1; status='FAIL'; verificationId=$VerificationId; exitCode=$code; error=$_.Exception.Message
        }
        throw
    }
}
