<#
.SYNOPSIS
Checks pinned and upstream versions of managed dependencies, dictionaries and development tools.
#>

[CmdletBinding()]
param(
    [string[]]$Dependency = @('all'),
    [switch]$WarnOnUpdate,
    [switch]$FailOnUpdate,
    [string]$ReportPath
)

$ErrorActionPreference = 'Stop'

if ($WarnOnUpdate -and $FailOnUpdate) {
    throw 'Use either -WarnOnUpdate or -FailOnUpdate, not both.'
}

. (Join-Path $PSScriptRoot 'ThirdPartySources.ps1')
. (Join-Path $PSScriptRoot 'DictionarySources.ps1')
. (Join-Path $PSScriptRoot 'ThirdPartyUpdateReport.ps1')
. (Join-Path $PSScriptRoot 'DevelopmentToolUpdates.ps1')

$repoRoot = Get-ThirdPartyRepoRoot
if (!$ReportPath) { $ReportPath = Join-Path $repoRoot 'out/third-party-updates/summary.json' }

function Resolve-ItemsToCheck {
    param([string[]]$Selected)

    $tools = @(Get-DevelopmentToolCatalog)
    if ($Selected -contains 'all') {
        return @((Get-DependencyCatalog)) + @((Get-DictionaryCatalog)) + $tools
    }

    $resolved = foreach ($name in $Selected) {
        if ($name -eq 'development-tools') { $tools | Where-Object Kind -eq 'DevelopmentTool'; continue }
        if ($name -eq 'resource-tools') { $tools | Where-Object Kind -eq 'ResourceTool'; continue }
        $tool = $tools | Where-Object Name -eq $name
        if ($tool) { $tool; continue }
        if ($name -match '^(dict-)?(en_US|ru_RU|uk_UA|de_DE)$') {
            Get-DictionaryEntry -Name $name
            continue
        }

        try {
            Get-DependencyEntry -Name $name
        }
        catch {
            try { Get-DictionaryEntry -Name $name }
            catch { throw "Unknown dependency or dictionary: $name" }
        }
    }

    return @($resolved | Sort-Object Name -Unique)
}

try {
    $items = Resolve-ItemsToCheck -Selected $Dependency
}
catch {
    $checkError = [pscustomobject]@{ DisplayName='Dependency selection'; Kind='Selection'; Status='Error'; Error=$_.Exception.Message }
    Write-ThirdPartyUpdateSummary -ByStatus @{ Error=@($checkError) }
    Write-ThirdPartyUpdateJson -Path $ReportPath -Root $repoRoot -Items @($checkError) -ExitCode 1
    Write-Error $checkError.Error -ErrorAction Continue
    exit 1
}
$releaseCache = @{}
$results = @(foreach ($entry in $items) {
    try {
        if ($entry.Kind -eq 'Dictionary') { Get-DictionaryUpdateInfo -DictionaryEntry $entry }
        elseif ($entry.Kind -in 'DevelopmentTool', 'ResourceTool') { Get-DevelopmentToolUpdateInfo $entry $releaseCache }
        else { Get-DependencyUpdateInfo -Dependency $entry }
    }
    catch {
        [pscustomobject]@{
            Name=$entry.Name; DisplayName=$entry.DisplayName; Repository=$entry.Repository; LocalPath=$entry.LocalPath
            LocalVersion=$null; LocalCommit=$null; RemoteVersion=$null; RemoteTag=$null; RemoteCommit=$null
            RemoteZipUrl=$null; RemoteSource=$null; Status='Error'; Kind=$entry.Kind; UpdateMode=$entry.UpdateMode; Error=$_.Exception.Message
        }
    }
})

$results |
    Select-Object `
        @{Name='Dependency';Expression={$_.DisplayName}}, `
        @{Name='Local';Expression={$_.LocalVersion}}, `
        @{Name='Latest';Expression={$_.RemoteVersion}}, `
        @{Name='Status';Expression={Get-DependencyStatusDisplay -Status $_.Status}}, `
        @{Name='Tag';Expression={$_.RemoteTag}}, `
        @{Name='Source';Expression={$_.RemoteSource}} |
    Format-Table -AutoSize

$byStatus = $results | Group-Object -Property Status -AsHashTable -AsString
if ($null -eq $byStatus) { $byStatus = @{} }
$errors = $byStatus['Error']
$updates = $byStatus['UpdateAvailable']
$reviews = $byStatus['NeedsReview']
$blocked = $byStatus['UpdateBlocked']
$reviewed = $byStatus['ReviewedPin']
$notInstalled = $byStatus['NotInstalled']

Write-Host ''
if ($updates.Count -gt 0) { Write-Host ('Updates available: {0}' -f (($updates.DisplayName) -join ', ')) }
elseif (!$errors.Count -and !$reviews.Count -and !$blocked.Count) { Write-Host 'No upstream updates found for installed dependencies.' }

if ($reviews.Count -gt 0) {
    $reviewSummary = 'Manual review required: {0}' -f (($reviews.DisplayName) -join ', ')
    if ($WarnOnUpdate -or $FailOnUpdate) { Write-Host $reviewSummary }
    else { Write-Warning $reviewSummary }
}

foreach ($item in $blocked) { Write-Host ("Update blocked: {0}: {1}" -f $item.DisplayName,$item.Compatibility) }
foreach ($item in $reviewed) { Write-Host ("Reviewed pin: {0}: {1}" -f $item.DisplayName,$item.Compatibility) }

if ($notInstalled.Count -gt 0) {
    Write-Host ('Optional/not installed: {0}' -f (($notInstalled.DisplayName) -join ', '))
}

if ($Dependency -contains 'all') {
    Write-Host 'Not version-checked snapshot: UAC plugin helper (https://nsis.sourceforge.io/UAC_plug-in).'
}

if ($WarnOnUpdate -or $FailOnUpdate) {
    foreach ($item in $updates) {
        Write-ThirdPartyUpdateNotice -Item $item
    }

    foreach ($item in $reviews) {
        Write-ThirdPartyUpdateNotice -Item $item -ManualReview
    }
}

Write-ThirdPartyUpdateSummary -ByStatus $byStatus

if ($errors.Count -gt 0) {
    Write-Host 'Check errors:'
    foreach ($item in $errors) { Write-Warning ("{0}: {1}" -f $item.DisplayName,$item.Error) }
}

$code = if ($errors.Count) { 1 } elseif ($FailOnUpdate -and ($updates.Count -or $reviews.Count)) { 2 } else { 0 }
Write-ThirdPartyUpdateJson -Path $ReportPath -Root $repoRoot -Items $results -ExitCode $code
exit $code
