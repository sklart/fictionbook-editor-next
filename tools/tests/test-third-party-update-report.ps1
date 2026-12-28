[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
. (Join-Path $root 'tools\build\ThirdPartyUpdateReport.ps1')
. (Join-Path $root 'tools\build\ThirdPartySources.ps1')
. (Join-Path $root 'tools\build\DictionarySources.ps1')

& {
    function Get-GitRemoteTagRecords {
        param($RepositoryUrl)
        if ($RepositoryUrl -ne 'https://github.com/bfabiszewski/libmobi.git') { throw 'Unexpected libmobi repository.' }
        [pscustomobject]@{ Tag='v0.13'; Commit='aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa' }
        [pscustomobject]@{ Tag='v0.14-rc1'; Commit='bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb' }
    }
    $entry = Get-DependencyEntry -Name libmobi
    $pin = Get-Content -LiteralPath $entry.LocalPath -Raw | ConvertFrom-Json
    $item = Get-DependencyUpdateInfo -Dependency $entry
    if ($item.LocalVersion -ne $pin.version -or $item.RemoteTag -ne 'v0.13' -or
        $item.Status -ne 'UpdateAvailable' -or $item.UpdateMode -ne 'Manual') {
        throw 'libmobi update reporting did not use the build pin and stable tag.'
    }
}
& {
    function Get-RemoteTextContent {
        param($Uri)
        if ($Uri -ne 'https://www.cairographics.org/releases/') { throw 'Unexpected archive index.' }
        @'
<a href="cairo-1.18.6.tar.xz">current Cairo</a>
<a href="cairo-1.18.10.tar.xz">newer Cairo</a>
<a href="cairo-1.19.2.tar.xz">development Cairo</a>
<a href="cairo-1.20.0.tar.xz.sha256sum">checksum only</a>
<a href="pixman-0.46.4.tar.gz">current Pixman</a>
<a href="pixman-0.48.0-rc1.tar.gz">prerelease Pixman</a>
'@
    }
    $cairo = Get-DependencyUpdateInfo -Dependency (Get-DependencyEntry -Name cairo)
    $pixman = Get-DependencyUpdateInfo -Dependency (Get-DependencyEntry -Name pixman)
    if ($cairo.RemoteVersion -ne '1.18.10' -or $cairo.Status -ne 'UpdateAvailable' -or
        $pixman.RemoteVersion -ne '0.46.4' -or $pixman.Status -ne 'UpToDate' -or
        $cairo.UpdateMode -ne 'Manual' -or $pixman.UpdateMode -ne 'Manual') {
        throw 'Archive update reporting did not use the build pins and stable releases.'
    }
}

foreach ($entry in @((Get-DependencyCatalog)) + @((Get-DictionaryCatalog))) {
    if (-not (Get-ThirdPartyUpdatesPage -Item $entry)) { throw "Missing update page for $($entry.Name)." }
}

$catalogPaths = @(Get-DependencyCatalog | ForEach-Object { $_.RelativePath -replace '\\', '/' })
$submodules = Get-Content -Raw -LiteralPath (Join-Path $root '.gitmodules')
foreach ($match in [regex]::Matches($submodules, '(?m)^\s*path\s*=\s*(third_party/\S+)')) {
    if ($catalogPaths -notcontains $match.Groups[1].Value) { throw "Unmonitored submodule: $($match.Groups[1].Value)" }
}
$unmonitoredDirectories = @(Get-ChildItem -LiteralPath (Join-Path $root 'third_party') -Directory |
    Where-Object { $catalogPaths -notcontains ('third_party/' + $_.Name) } |
    Select-Object -ExpandProperty Name)
if ($unmonitoredDirectories.Count -ne 1 -or $unmonitoredDirectories[0] -ne 'uac') {
    throw "Unexpected unmonitored third_party directories: $($unmonitoredDirectories -join ', ')"
}

$reviewedCommit = 'd33cbecc148d3affcdf403211fddc2cc5d442379'
$reviewedRemote = @{ Commit='6c4a29b00211eb0430fa0e5e890f1ce5c80f409f'; Tag='v2.5.4' }
if (!(Get-ReviewedDependencyPin -Name openjpeg -LocalCommit $reviewedCommit -Remote $reviewedRemote)) { throw 'Expected reviewed pin.' }
if (Get-ReviewedDependencyPin -Name openjpeg -LocalCommit ('0' * 40) -Remote $reviewedRemote) { throw 'Changed local SHA must reopen review.' }
$reviewedRemote.Commit = '0' * 40
if (Get-ReviewedDependencyPin -Name openjpeg -LocalCommit $reviewedCommit -Remote $reviewedRemote) { throw 'Changed upstream SHA must reopen review.' }
$reviewedRemote.Commit = '6c4a29b00211eb0430fa0e5e890f1ce5c80f409f'
$reviewedRemote.Tag = 'v2.5.5'
if (Get-ReviewedDependencyPin -Name openjpeg -LocalCommit $reviewedCommit -Remote $reviewedRemote) { throw 'New upstream tag must reopen review.' }

$zlib = Get-DependencyEntry -Name zlib
$zlibCommit = '2' * 40
$script:GitRemoteTagCache[$zlib.RepositoryUrl] = @(
    [pscustomobject]@{ Tag = 'v1.3.2'; Commit = ('1' * 40) }
    [pscustomobject]@{ Tag = 'v1.4'; Commit = $zlibCommit }
    [pscustomobject]@{ Tag = 'v1.5-rc.1'; Commit = ('3' * 40) }
)
try {
    $currentZlib = Get-StableTagForCommit -RepositoryUrl $zlib.RepositoryUrl -TagPattern $zlib.TagPattern -Commit $zlibCommit
    $latestZlib = Get-RemoteDependencyRelease -Dependency $zlib
    if ($currentZlib.Version -ne '1.4' -or $latestZlib.Version -ne '1.4' -or $latestZlib.Commit -ne $zlibCommit) {
        throw 'The dependency monitor must recognize the stable two-component zlib 1.4 tag.'
    }
}
finally {
    $script:GitRemoteTagCache.Remove($zlib.RepositoryUrl)
}

$pin = Get-DependencyEntry -Name 'fluent-pin'
$pinFiles = @(foreach ($name in $pin.AssetFiles) {
    [pscustomobject]@{ name=$name; sha=(Get-GitBlobSha1 -Bytes ([IO.File]::ReadAllBytes((Join-Path $pin.LocalPath $name)))) }
})
if ($pinFiles.Count -ne 10) { throw 'Fluent Pin catalog must cover all ten used SVGs.' }
$pinCurrent = Get-FluentPinUpdateInfo -Dependency $pin -RemoteFiles $pinFiles
if ($pinCurrent.Status -ne 'UpToDate') { throw 'Identical Fluent Pin SVGs must be current.' }
$pinFiles[0].sha = '0000000000000000000000000000000000000000'
$pinChanged = Get-FluentPinUpdateInfo -Dependency $pin -RemoteFiles $pinFiles
if ($pinChanged.Status -ne 'UpdateAvailable' -or $pinChanged.ChangedFiles.Count -ne 1 -or $pinChanged.ChangedFiles[0] -ne $pinFiles[0].name) {
    throw 'A changed Fluent Pin SVG must produce a precise update report.'
}
if ((Get-ThirdPartyUpdatesPage -Item $pinChanged) -ne 'https://github.com/microsoft/fluentui-system-icons/tree/main/assets/Pin/SVG') {
    throw 'Wrong Fluent Pin upstream link.'
}

$item = [pscustomobject]@{
    Name = 'libarchive'; DisplayName = 'libarchive'; Repository = 'https://github.com/libarchive/libarchive.git'
    LocalVersion = '3.8.9'; RemoteVersion = '3.8.10'; RemoteTag = 'v3.8.10'
}
$expected = 'libarchive: local 3.8.9, latest 3.8.10 (v3.8.10) https://github.com/libarchive/libarchive/releases'
if ((Get-ThirdPartyUpdatesPage -Item $item) -ne 'https://github.com/libarchive/libarchive/releases') { throw 'Wrong libarchive releases link.' }
foreach ($case in @(
    @{ Name='upx'; Repository='upx/upx'; Expected='https://github.com/upx/upx/releases' },
    @{ Name='dict-de_DE'; Repository='https://github.com/LibreOffice/dictionaries'; Expected='https://github.com/LibreOffice/dictionaries/commits/master/de' },
    @{ Name='aom'; Repository='https://aomedia.googlesource.com/aom'; Expected='https://aomedia.googlesource.com/aom/+refs' },
    @{ Name='scintilla'; Repository='https://www.scintilla.org/'; Expected='https://www.scintilla.org/ScintillaDownload.html' },
    @{ Name='wtl'; Repository='https://sourceforge.net/projects/wtl/'; Expected='https://sourceforge.net/projects/wtl/files/' }
)) {
    $entry = [pscustomobject]@{ Name=$case.Name; Repository=$case.Repository }
    if ((Get-ThirdPartyUpdatesPage -Item $entry) -ne $case.Expected) { throw "Wrong update link for $($case.Name)." }
}

$previousActions = $env:GITHUB_ACTIONS
try {
    $env:GITHUB_ACTIONS = 'true'
    $ciRecords = @(Write-ThirdPartyUpdateNotice -Item $item 6>&1 3>&1)
    if ($ciRecords.Count -ne 1 -or [string]$ciRecords[0] -ne ('::warning title=Third-party update available::' + $expected)) {
        throw 'CI must emit exactly one linked update annotation.'
    }
    $reviewRecords = @(Write-ThirdPartyUpdateNotice -Item $item -ManualReview 6>&1 3>&1)
    if ($reviewRecords.Count -ne 1 -or [string]$reviewRecords[0] -notmatch '^::warning title=Third-party manual review::libarchive: manual review required .* https://github.com/libarchive/libarchive/releases$') {
        throw 'CI must emit exactly one linked manual-review annotation.'
    }
    $pinRecords = @(Write-ThirdPartyUpdateNotice -Item $pinChanged 6>&1 3>&1)
    if ($pinRecords.Count -ne 1 -or [string]$pinRecords[0] -notmatch '::warning title=Third-party update available::Fluent Pin SVGs: upstream SVGs changed \(ic_fluent_pin_16_regular.svg\); pinned .* https://github.com/microsoft/fluentui-system-icons/tree/main/assets/Pin/SVG$') {
        throw 'CI must emit one linked Fluent Pin asset warning.'
    }

    $env:GITHUB_ACTIONS = 'false'
    $localRecords = @(Write-ThirdPartyUpdateNotice -Item $item 3>&1)
    if ($localRecords.Count -ne 1 -or [string]$localRecords[0] -ne $expected) {
        throw 'Local run must emit exactly one linked warning.'
    }
}
finally {
    $env:GITHUB_ACTIONS = $previousActions
}

Write-Host 'Third-party update report links and single-warning output passed.'

# Exercise the command and its process exit code with deterministic source results.
$testRoot = Join-Path $root ('build/tests/update-report-' + [Guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $testRoot | Out-Null
$script = Join-Path $testRoot 'check-third-party-updates.ps1'
$step = Join-Path $testRoot 'step.ps1'
$summary = Join-Path $testRoot 'summary.md'
$hostExe = (Get-Process -Id $PID).Path
$previousSummary = $env:GITHUB_STEP_SUMMARY
try {
    foreach ($file in 'check-third-party-updates.ps1', 'ThirdPartyUpdateReport.ps1') {
        Copy-Item -LiteralPath (Join-Path $root "tools/build/$file") -Destination $testRoot
    }
    @'
function Get-ThirdPartyRepoRoot { $PSScriptRoot }
function Get-DependencyEntry([string]$Name) {
    [pscustomobject]@{ Name=$Name; DisplayName=$Name; Repository='ScintillaOrg/lexilla'; Kind='Library' }
}
function Get-DependencyStatusDisplay([string]$Status) { $Status }
function Get-DependencyUpdateInfo($Dependency) {
    if ($Dependency.Name -eq 'Error') { throw 'Synthetic network error | timed out' }
    [pscustomobject]@{
        Name=$Dependency.Name; DisplayName=$Dependency.DisplayName; Repository=$Dependency.Repository
        LocalVersion='5.5.5'; RemoteVersion='5.6.0'; RemoteTag='rel-5-6-0'; Status=$Dependency.Name
    }
}
'@ | Set-Content -LiteralPath (Join-Path $testRoot 'ThirdPartySources.ps1') -Encoding UTF8
    Set-Content -LiteralPath (Join-Path $testRoot 'DictionarySources.ps1') -Value ''
    Set-Content -LiteralPath (Join-Path $testRoot 'DevelopmentToolUpdates.ps1') -Value 'function Get-DevelopmentToolCatalog {}'
    $env:GITHUB_ACTIONS = 'true'
    $env:GITHUB_STEP_SUMMARY = $summary

    $successHeading = '## {0} All dependencies are up to date' -f [char]0x2705
    $updatesHeading = '## {0}{1} Third-party updates available' -f [char]0x26A0,[char]0xFE0F
    $reviewHeading = '## {0}{1} Manual review required' -f [char]0x26A0,[char]0xFE0F
    $errorHeading = '## {0} Third-party update check failed' -f [char]0x274C
    $versionLink = '[5.6.0](https://github.com/ScintillaOrg/lexilla/releases)'
    foreach ($case in @(
        @{ Items='UpToDate,NotInstalled'; Mode='-FailOnUpdate'; Exit=0; Notices=0; Heading=$successHeading; Expected='Optional/not installed: NotInstalled' },
        @{ Items='UpdateBlocked,ReviewedPin'; Mode='-FailOnUpdate'; Exit=0; Notices=0; Heading='## Third-party updates blocked'; Expected=@('Blocked: **1**','Reviewed pins: **1**') },
        @{ Items='UpdateAvailable'; Mode='-FailOnUpdate'; Exit=2; Notices=1; Heading=$updatesHeading; Expected=$versionLink },
        @{ Items='NeedsReview'; Mode='-FailOnUpdate'; Exit=2; Notices=1; Heading=$reviewHeading; Expected='### Manual review required: **1**' },
        @{ Items='Error'; Mode='-FailOnUpdate'; Exit=1; Notices=0; Heading=$errorHeading; Expected='Synthetic network error &#124; timed out' },
        @{ Items='UpdateAvailable,Error'; Mode='-FailOnUpdate'; Exit=1; Notices=1; Heading=$errorHeading; Expected=@($versionLink,'### Check errors: **1**') },
        @{ Items='UpdateAvailable,NeedsReview'; Mode='-WarnOnUpdate'; Exit=0; Notices=2; Heading=$updatesHeading; Expected='### Manual review required: **1**' }
    )) {
        Set-Content -LiteralPath $summary -Value '' -NoNewline
        # Use the same -File runner as Actions so exit 2 reaches the caller unchanged.
        $reportPath = (Join-Path $testRoot 'summary.json').Replace("'", "''")
        $command = "& '$($script.Replace("'", "''"))' $($case.Mode) -Dependency $($case.Items) -ReportPath '$reportPath'"
        Set-Content -LiteralPath $step -Value @($command, 'exit $LASTEXITCODE')
        $output = @(& $hostExe -NoProfile -File $step)
        $exitCode = $LASTEXITCODE
        if ($exitCode -ne $case.Exit) { throw "Wrong exit code for $($case.Items): $exitCode." }
        if (@($output | Where-Object { $_ -like '::warning title=Third-party *' }).Count -ne $case.Notices) {
            throw "Wrong annotations for $($case.Items)."
        }
        $markdown = Get-Content -LiteralPath $summary -Encoding UTF8 -Raw
        if (!$markdown.StartsWith($case.Heading)) { throw "Wrong Summary heading for $($case.Items)." }
        foreach ($expectedText in $case.Expected) {
            if (!$markdown.Contains($expectedText)) { throw "Missing Summary text for $($case.Items): $expectedText" }
        }
        Write-Host "$($case.Mode) $($case.Items): exit $exitCode, annotations and Summary passed."
    }
}
finally {
    $env:GITHUB_ACTIONS = $previousActions
    $env:GITHUB_STEP_SUMMARY = $previousSummary
    Get-ChildItem -LiteralPath $testRoot -File | Remove-Item
    Remove-Item -LiteralPath $testRoot
}
