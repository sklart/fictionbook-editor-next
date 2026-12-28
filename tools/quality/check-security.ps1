[CmdletBinding()]
param([string]$Scanner, [string]$OutputDirectory, [switch]$VerifyCanary)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
if (!$OutputDirectory) { $OutputDirectory = Join-Path $root 'out/tests/third-party-security' }
$out = (New-Item -ItemType Directory -Force $OutputDirectory).FullName
. (Join-Path $PSScriptRoot 'SecurityReport.ps1')
$commit = & git -C $root rev-parse HEAD
$scannerVersion = ''
try {
    if (!$Scanner) { $Scanner = & (Join-Path $PSScriptRoot 'prepare-tool.ps1') -Tool osv }
    $scannerVersion = (& $Scanner --version) -join [Environment]::NewLine
    if ($LASTEXITCODE) { throw 'Cannot determine OSV-Scanner version.' }
} catch {
    exit (Write-FbeSecurityReport -Directory $out -Commit $commit -ScannerVersion $scannerVersion `
        -Canary 'NOT RUN' -Errors @($_.Exception.Message))
}

function Invoke-NpmScan([string]$Lockfile, [string]$Stem) {
    $target = Join-Path $out "$Stem.json"
    & $Scanner scan source -L $Lockfile --all-packages --format json --output-file $target 2> (Join-Path $out "$Stem.log")
    $code = $LASTEXITCODE
    if ($code -notin 0,1 -or !(Test-Path -LiteralPath $target)) { throw "OSV-Scanner failed for $Stem with exit $code." }
    $report = Get-Content -Raw -LiteralPath $target | ConvertFrom-Json
    $packages = @($report.results | ForEach-Object { $_.packages })
    if (!$packages.Count -or ($code -eq 1 -and !($packages | Where-Object vulnerabilities))) {
        throw "No usable package result for $Stem with exit $code."
    }
    return $packages
}

function Convert-Vulnerability($Issue) {
    $fixed = @($Issue.affected | ForEach-Object {
        $_.ranges | ForEach-Object { $_.events | Where-Object fixed | ForEach-Object { $_.fixed } }
    } | Sort-Object -Unique)
    [ordered]@{
        id=$Issue.id; aliases=@($Issue.aliases | Where-Object { $_ })
        summary=if ($Issue.summary) { $Issue.summary } else { $Issue.details }
        severity=@($Issue.severity | Where-Object { $_ }); fixed=$fixed
        source="https://osv.dev/vulnerability/$($Issue.id)"
        applicability='Known advisory match. Application reachability has not been assessed.'
    }
}

$errors = [Collections.Generic.List[string]]::new()
$components = [Collections.Generic.List[object]]::new()
$canary = 'NOT RUN'
if ($VerifyCanary) {
    try {
        # Only a synthetic lockfile is written. npm is not run and the package
        # is never installed or added to the application's dependency tree.
        $fixtureDirectory = (New-Item -ItemType Directory -Force (Join-Path $out 'control-fixture')).FullName
        $fixture = Join-Path $fixtureDirectory 'package-lock.json'
        @{
            name='fbe-osv-control'; lockfileVersion=3
            packages=@{
                ''=@{name='fbe-osv-control';dependencies=@{lodash='4.17.20'}}
                'node_modules/lodash'=@{version='4.17.20'}
            }
        } | ConvertTo-Json -Depth 7 | Set-Content -LiteralPath $fixture -Encoding utf8
        $candidate = @(Invoke-NpmScan $fixture 'control')
        if (!($candidate | Where-Object { $_.package.name -eq 'lodash' -and $_.vulnerabilities.Count })) {
            throw 'The known vulnerable package did not produce an advisory.'
        }
        $canary = 'PASS'
    } catch { $errors.Add($_.Exception.Message); $canary = 'FAIL' }
}

try {
    foreach ($package in Invoke-NpmScan (Join-Path $root 'package-lock.json') 'npm') {
        $issues = @($package.vulnerabilities | Where-Object { $_ } | ForEach-Object { Convert-Vulnerability $_ })
        $components.Add([ordered]@{
            component=$package.package.name; installedVersion=$package.package.version; revision=$null
            origin='package-lock.json'; method='OSV-Scanner npm lockfile'; required=$true
            status=if ($issues.Count) { 'vulnerable' } else { 'checked' }; issues=$issues
        })
    }
} catch { $errors.Add($_.Exception.Message) }

. (Join-Path $root 'tools/build/ThirdPartySources.ps1')
$catalog = @(Get-DependencyCatalog)
$gitchecks = [Collections.Generic.List[object]]::new()
$links = @(& git -C $root submodule status --recursive)
if ($LASTEXITCODE) { $errors.Add('Cannot enumerate all Git dependency revisions.') }
foreach ($line in $links) {
    if ($line -notmatch '^(?<state>[ +-U])(?<sha>[0-9a-f]{40}) (?<path>[^ ]+)(?: \((?<label>.*)\))?$') {
        $errors.Add("Unexpected submodule status: $line")
        continue
    }
    $path = $Matches.path
    $sha = $Matches.sha
    $state = $Matches.state
    $label = $Matches.label
    $component = $catalog | Where-Object { $_.RelativePath.Replace('\','/') -eq $path } | Select-Object -First 1
    $record = [ordered]@{
        component=if ($component) { $component.DisplayName } else { $path }
        installedVersion=if ($label -match '^(?:v|pcre2-)?[0-9]+(?:\.[0-9]+)+$') { $label } else { $null }
        revision=$sha; origin=$path; method='OSV API exact Git revision'; required=$true
        status='not checked'; issues=@()
    }
    $components.Add($record)
    if ($state -ne ' ') {
        $record.status = 'insufficient'
        $record.reason = 'The checked-out dependency does not match the recorded Git link.'
    } else { $gitchecks.Add($record) }
}

foreach ($component in $catalog | Where-Object Kind -ne 'GitSubmodule') {
    try {
        $version = if ($component.VersionReader) { & $component.VersionReader $component } else { $null }
    } catch { $version = $null; $errors.Add($_.Exception.Message) }
    $path = $component.RelativePath.Replace('\','/')
    $pin = Get-FbeVendoredGitIdentity -Root $root -Path $path -Version $version
    $record = [ordered]@{
        component=$component.DisplayName; installedVersion=$version; revision=$component.PinnedCommit
        origin=$component.RelativePath; method='Vendored inventory'; required=$component.Kind -ne 'AssetSet'
        status='unrecognized'; issues=@()
        reason='No verified Git revision or matching OSV package identity for this vendored snapshot.'
    }
    if ($component.Kind -eq 'PinnedArchive') {
        $record.method = 'Pinned source archive inventory'
        $record.reason = 'No verified upstream Git revision for the pinned archive.'
        try {
            $archive = Get-Content -LiteralPath $component.LocalPath -Raw | ConvertFrom-Json
            if (!$version -or $archive.url -notmatch '^https://' -or $archive.sha256 -notmatch '^[0-9a-f]{64}$') {
                throw "Invalid source archive pin for $($component.DisplayName)."
            }
            $record.upstream = $archive.url
            $record.archiveSha256 = $archive.sha256
            if ($archive.revision -match '^[0-9a-f]{40}$') {
                $record.revision = $archive.revision
                $record.method = 'OSV API exact upstream Git revision (pinned source archive)'
                $record.status = 'not checked'
                $record.reason = $null
                $gitchecks.Add($record)
            }
        } catch { $errors.Add($_.Exception.Message) }
    } elseif ($pin) {
        $record.revision = $pin.revision
        $record.method = 'OSV API exact upstream Git revision (verified vendor tree)'
        $record.status = 'not checked'
        $record.reason = $null
        $record.upstream = $pin.upstream
        $record.vendorTree = $pin.tree
        $gitchecks.Add($record)
    } else {
        $source = Get-FbeVendoredSourceIdentity -Root $root -Path $path -Version $version
        if ($source) {
            $record.sourceIdentity = $source
            $record.reason = $source.reason
        }
    }
    $components.Add($record)
}

$apiOptions = @{Headers=@{'User-Agent'='FBE-Next-Engineering-Quality'}; TimeoutSec=60; MaximumRetryCount=2}
if ($gitchecks.Count) {
    try {
        $queries = @($gitchecks | ForEach-Object { @{ commit=$_.revision } })
        $payload = ConvertTo-Json -InputObject @{ queries=$queries } -Depth 5 -Compress
        $batch = Invoke-RestMethod @apiOptions -Method Post -Uri 'https://api.osv.dev/v1/querybatch' -ContentType 'application/json' -Body $payload
        if (@($batch.results).Count -ne $gitchecks.Count) { throw 'Incomplete OSV Git response.' }
        $cache = @{}
        for ($i=0; $i -lt $gitchecks.Count; $i++) {
            $record = $gitchecks[$i]
            $response = $batch.results[$i]
            $issues = [Collections.Generic.List[object]]::new()
            while ($true) {
                foreach ($match in @($response.vulns | Where-Object { $_ })) {
                    if ($match.id -notmatch '^[A-Za-z0-9_-]+$') { throw 'Unexpected OSV advisory ID.' }
                    if (!$cache.ContainsKey($match.id)) {
                        $issue = Invoke-RestMethod @apiOptions -Uri "https://api.osv.dev/v1/vulns/$($match.id)"
                        $cache[$match.id] = Convert-Vulnerability $issue
                    }
                    $issues.Add($cache[$match.id])
                }
                if (!$response.nextPageToken) { break }
                $body = ConvertTo-Json -InputObject @{commit=$record.revision;page_token=$response.nextPageToken} -Compress
                $response = Invoke-RestMethod @apiOptions -Method Post -Uri 'https://api.osv.dev/v1/query' -ContentType 'application/json' -Body $body
            }
            $record.issues = @($issues)
            $record.status = if ($issues.Count) { 'vulnerable' } else { 'checked' }
        }
    } catch { $errors.Add($_.Exception.Message) }
}
$uac = [ordered]@{
    component='NSIS UAC (FBE fork)'; installedVersion='0.2.4c (upstream baseline)'
    revision=$null; origin='third_party/uac/FBE-REVISION.md'; method='Vendored inventory'
    required=$true; status='unrecognized'; issues=@()
    reason='The upstream snapshot and the FBE fork lack a verified OSV package identity.'
}
$uacSource = Get-FbeVendoredSourceIdentity -Root $root -Path 'third_party/uac' -Version $uac.installedVersion
if ($uacSource) {
    $uac.sourceIdentity = $uacSource
    $uac.reason = $uacSource.reason
}
$components.Add($uac)
foreach ($item in (Get-Content -Raw (Join-Path $PSScriptRoot 'toolchain.json') | ConvertFrom-Json -AsHashtable).GetEnumerator()) {
    $components.Add([ordered]@{
        component=$item.Key; installedVersion=$item.Value.version; revision=$null; origin=$item.Value.url
        method='Pinned diagnostic asset'; required=$false; status='insufficient'; issues=@()
        reason='Release asset checksum is pinned. An applicable OSV identity has not been verified.'
    })
}
$history = $null
try {
    $history = Get-Content -Raw (Join-Path $root 'docs/engineering-quality-2.0-vex.json') | ConvertFrom-Json
    if (-not $history.statements) { throw 'No historical statements found.' }
} catch {
    $history = $null
    Write-Warning "Cannot annotate advisory history: $($_.Exception.Message)"
}
exit (Write-FbeSecurityReport -Directory $out -Commit $commit -ScannerVersion $scannerVersion `
    -Canary $canary -Components @($components) -Errors @($errors) -PreviousTriage $history)
