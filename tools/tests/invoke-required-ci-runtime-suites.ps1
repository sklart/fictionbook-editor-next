<# Run the workflow's mandatory matrices locally without copying their cases. #>
[CmdletBinding()]
param([string]$FbeExe, [Parameter(Mandatory)][string]$ReportPath,
    [ValidateSet('Win32','x64')][string]$Platform='Win32')
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$exe = (Resolve-Path -LiteralPath $FbeExe).Path
$prefix = if ($Platform -eq 'x64') { 'out/x64' } else { 'out' }
$corePath = Join-Path $root "$prefix/build-provenance/CommonCore-Release.json"
$exeHash = (Get-FileHash -LiteralPath $exe).Hash
$results = @()
Write-Host ("Required runtime matrices: inherited PATH length={0}." -f $env:Path.Length)
Push-Location $root
try {
    foreach ($suite in (& (Join-Path $PSScriptRoot 'get-required-ci-runtime-suites.ps1'))) {
        if ($suite.RequiresGitHubHosted -and ($env:GITHUB_ACTIONS -ne 'true' -or $env:RUNNER_ENVIRONMENT -ne 'github-hosted')) {
            $receiptPath = Join-Path $root "$prefix/tests/required-ci-runtime/clipboard-ole.json"
            if (Test-Path -LiteralPath $receiptPath) {
                $receipt = Get-Content -LiteralPath $receiptPath -Raw | ConvertFrom-Json
                $git = Join-Path $env:ProgramFiles 'Git/cmd/git.exe'
                if (!(Test-Path -LiteralPath $git)) { $git = (Get-Command git -ErrorAction Stop).Source }
                $head = (& $git -C $root rev-parse HEAD).Trim()
                if ($LASTEXITCODE -ne 0) { throw 'Cannot determine current SHA for external OLE evidence.' }
                $hash = [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData([Text.Encoding]::UTF8.GetBytes($suite.Command)))
                if ($receipt.runId -notmatch '^\d+$' -or $receipt.runAttempt -notmatch '^\d+$') { throw 'Invalid external CI run ID or attempt.' }
                $runJson = & gh api "repos/sklart/fictionbook-editor-next/actions/runs/$($receipt.runId)"
                if ($LASTEXITCODE -ne 0) { throw 'Cannot authenticate external OLE CI evidence through GitHub.' }
                $run = $runJson | ConvertFrom-Json
                $download = Join-Path (Split-Path -Parent $ReportPath) ("ole-external-"+[guid]::NewGuid().ToString('N'))
                New-Item -ItemType Directory -Force -Path $download | Out-Null
                & gh run download $receipt.runId --repo sklart/fictionbook-editor-next --name "required-ci-runtime-$Platform-$head-$($receipt.runAttempt)" --dir $download
                if ($LASTEXITCODE -ne 0) { throw 'Cannot obtain authentic OLE artifact from GitHub.' }
                $verified=@(Get-ChildItem -LiteralPath $download -Recurse -File -Filter 'clipboard-ole.json')
                $producer=@(Get-ChildItem -LiteralPath $download -Recurse -File -Filter 'clipboard-ole-producer.json')
                $core=@(Get-ChildItem -LiteralPath $download -Recurse -File -Filter 'CommonCore-Release.json')
                if ($verified.Count -ne 1 -or $producer.Count -ne 1 -or $core.Count -ne 1 -or
                    (Get-FileHash -LiteralPath $verified[0].FullName).Hash -ne (Get-FileHash -LiteralPath $receiptPath).Hash) {
                    throw 'Local OLE receipt does not agree with the downloaded artifact.'
                }
                $producerRecord=Get-Content -LiteralPath $producer[0].FullName -Raw | ConvertFrom-Json
                if (($producerRecord | ConvertTo-Json -Depth 10 -Compress) -cne ($receipt.producer | ConvertTo-Json -Depth 10 -Compress)) {
                    throw 'Embedded OLE producer disagrees with the downloaded producer report.'
                }
                $coreHash=(Get-FileHash -LiteralPath $core[0].FullName).Hash
                if ((Get-FileHash -LiteralPath $corePath).Hash -ne $coreHash -or $receipt.executableSha256 -ne $exeHash) {
                    throw "External OLE verified a different binary or build provenance (CI $($receipt.executableSha256); local $exeHash)."
                }
                $shy=@(Get-ChildItem -LiteralPath $download -Recurse -File -Filter 'summary.json' | Where-Object { $_.Directory.Name -ceq 'shy-undo-matrix' })
                if ($shy.Count -ne 1) { throw 'External FULL OLE artifact lacks a unique SHY Undo summary.' }
                $validatorArguments=@{
                    Receipt=$receipt;Run=$run;Head=$head;CommandSha256=$hash;Platform=$Platform;ExecutableSha256=$exeHash
                    CommonCoreSha256=$coreHash;ProducerSha256=(Get-FileHash -LiteralPath $producer[0].FullName).Hash;Full=$true
                    ShyUndoSummary=(Get-Content -LiteralPath $shy[0].FullName -Raw | ConvertFrom-Json)
                    ShyUndoSummarySha256=(Get-FileHash -LiteralPath $shy[0].FullName).Hash;ShyUndoEvidenceDirectory=$shy[0].Directory.FullName
                }
                & (Join-Path $PSScriptRoot 'Assert-CiOleRuntimeEvidence.ps1') @validatorArguments
                Write-Host "Real OLE Clipboard: PASS (external CI evidence $($run.html_url)); local execution NOT RUN."
                $results += @{ id=$suite.Id; result='PASS'; execution='external CI'; url=$run.html_url }
                continue
            }
            Write-Warning 'Real OLE Clipboard: NOT RUN; requires a disposable GitHub-hosted account/window station. Full validation is incomplete.'
            $results += @{ id=$suite.Id; result='NOT RUN'; reason='disposable GitHub-hosted logon required' }
            continue
        }
        $command = '$ErrorActionPreference="Stop"' + "`n" + $suite.Command.Replace('out/Release/FBE.exe', ("'" + $exe.Replace("'", "''") + "'"))
        if ($suite.Id -eq 'clipboard-ole') {
            # The extracted run body does not include GitHub Actions step env.
            $command = '$env:FBE_FULL_NATIVE_MATRIX="true"; $env:FBE_OLE_PLATFORM="' + $Platform + '"' + "`n" + $command
        }
        & (Join-Path $PSHOME 'pwsh.exe') -NoProfile -Command $command
        if ($LASTEXITCODE -ne 0) { throw "Required runtime matrix failed: $($suite.Id), exit=$LASTEXITCODE" }
        $results += @{ id=$suite.Id; result='PASS' }
    }
} finally {
    Pop-Location
    $directory = Split-Path -Parent $ReportPath
    New-Item -ItemType Directory -Path $directory -Force | Out-Null
    @{ suites=$results; complete=($results.Count -eq 4 -and @($results | Where-Object result -ne 'PASS').Count -eq 0) } |
        ConvertTo-Json -Depth 5 | Set-Content -LiteralPath $ReportPath -Encoding utf8
}
