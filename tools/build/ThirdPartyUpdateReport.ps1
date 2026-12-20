function Get-ThirdPartyUpdatesPage {
    param([Parameter(Mandatory)]$Item)

    $repository = [string]$Item.Repository
    if ($Item.RemoteSource -match '^https://') { return $Item.RemoteSource }
    if ($Item.Name -eq 'fluent-pin') { return 'https://github.com/microsoft/fluentui-system-icons/tree/main/assets/Pin/SVG' }
    if ($Item.Name -eq 'scintilla') { return 'https://www.scintilla.org/ScintillaDownload.html' }
    if ($Item.Name -eq 'wtl') { return 'https://sourceforge.net/projects/wtl/files/' }
    if ($Item.Name -eq 'dict-de_DE') { return 'https://github.com/LibreOffice/dictionaries/commits/master/de' }
    if ($repository -match '^[^/]+/[^/]+$') { return 'https://github.com/' + $repository + '/releases' }
    if ($repository -match '^https://github\.com/') {
        return ($repository.TrimEnd('/') -replace '\.git$', '') + '/releases'
    }
    if ($repository -match '^https://[^/]+\.googlesource\.com/') {
        return $repository.TrimEnd('/') + '/+refs'
    }
    if ($repository -match '^https://') { return $repository }
    return $null
}

function Write-ThirdPartyUpdateNotice {
    param(
        [Parameter(Mandatory)]$Item,
        [switch]$ManualReview
    )

    if ($Item.Name -eq 'fluent-pin') {
        $message = '{0}: upstream SVGs changed ({1}); pinned {2}' -f $Item.DisplayName,($Item.ChangedFiles -join ', '),$Item.LocalCommit
        $title = 'Third-party update available'
    }
    elseif ($ManualReview) {
        $message = '{0}: manual review required (local {1}, upstream {2}, tag {3})' -f $Item.DisplayName,$Item.LocalVersion,$Item.RemoteVersion,$Item.RemoteTag
        $title = 'Third-party manual review'
    }
    else {
        $message = '{0}: local {1}, latest {2} ({3})' -f $Item.DisplayName,$Item.LocalVersion,$Item.RemoteVersion,$Item.RemoteTag
        $title = 'Third-party update available'
    }

    $updatesPage = Get-ThirdPartyUpdatesPage -Item $Item
    if ($updatesPage) { $message += ' ' + $updatesPage }
    if ($Item.Compatibility) { $message += ' ' + $Item.Compatibility }

    if ($env:GITHUB_ACTIONS -eq 'true') {
        Write-Host ('::warning title={0}::{1}' -f $title,$message)
    }
    else {
        Write-Warning $message
    }
}

function ConvertTo-ThirdPartySummaryCell {
    param([string]$Text)

    if ([string]::IsNullOrWhiteSpace($Text)) { return '-' }
    $encoded = [System.Net.WebUtility]::HtmlEncode(($Text -replace '[\r\n]+', ' '))
    return $encoded.Replace('|', '&#124;').Replace('[', '&#91;').Replace(']', '&#93;').Replace('`', '&#96;')
}

function Write-ThirdPartyUpdateJson {
    param([string]$Path, [string]$Root, [object[]]$Items, [int]$ExitCode)

    $revision = (& git -C $Root rev-parse HEAD)
    if ($LASTEXITCODE) { throw 'Cannot identify the repository revision for the update report.' }
    $absolute = [IO.Path]::GetFullPath($Path)
    New-Item -ItemType Directory -Force -Path (Split-Path -Parent $absolute) | Out-Null
    [ordered]@{
        schemaVersion = 1; checkedAt = [DateTimeOffset]::UtcNow.ToString('o'); revision = $revision
        exitCode = $ExitCode; results = @($Items)
    } | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath $absolute -Encoding utf8
}

function Write-ThirdPartyUpdateSummary {
    param([Parameter(Mandatory)][hashtable]$ByStatus)

    if (!$env:GITHUB_STEP_SUMMARY) { return }

    $updates = $ByStatus['UpdateAvailable']
    $reviews = $ByStatus['NeedsReview']
    $blocked = $ByStatus['UpdateBlocked']
    $reviewed = $ByStatus['ReviewedPin']
    $errors = $ByStatus['Error']
    $notInstalled = $ByStatus['NotInstalled']
    $current = $ByStatus['UpToDate'].Count
    $localNewer = $ByStatus['LocalNewer'].Count
    $total = $updates.Count + $reviews.Count + $blocked.Count + $reviewed.Count + $errors.Count + $notInstalled.Count + $current + $localNewer

    $summary = @(
        if ($errors.Count) { '## {0} Third-party update check failed' -f [char]0x274C }
        elseif ($updates.Count) { '## {0}{1} Third-party updates available' -f [char]0x26A0,[char]0xFE0F }
        elseif ($reviews.Count) { '## {0}{1} Manual review required' -f [char]0x26A0,[char]0xFE0F }
        elseif ($blocked.Count) { '## Third-party updates blocked' }
        elseif ($reviewed.Count) { '## Third-party pins reviewed' }
        else { '## {0} All dependencies are up to date' -f [char]0x2705 }
        ''
        "Processed: **$total** | Up to date: **$current** | Local newer: **$localNewer** | Blocked: **$($blocked.Count)** | Reviewed pins: **$($reviewed.Count)** | Optional/not installed: **$($notInstalled.Count)**"
        ''
        $items = @($ByStatus.Values | ForEach-Object { $_ } | Sort-Object DisplayName)
        foreach ($section in @(
            @{ Title='Runtime libraries'; Items=@($items | Where-Object Kind -notin 'Dictionary','DevelopmentTool','ResourceTool','Selection') },
            @{ Title='Dictionaries'; Items=@($items | Where-Object Kind -eq 'Dictionary') },
            @{ Title='Development and diagnostic tools'; Items=@($items | Where-Object Kind -eq 'DevelopmentTool') },
            @{ Title='Resource generation tools'; Items=@($items | Where-Object Kind -eq 'ResourceTool') }
        )) {
            if (!$section.Items.Count) { continue }
            '### ' + $section.Title
            ''
            '| Component | Pinned | Latest stable | Status | Official source | Notes |'
            '| --- | --- | --- | --- | --- | --- |'
            foreach ($item in $section.Items) {
                $name = ConvertTo-ThirdPartySummaryCell $item.DisplayName
                $local = ConvertTo-ThirdPartySummaryCell $item.LocalVersion
                $latest = ConvertTo-ThirdPartySummaryCell $item.RemoteVersion
                $page = Get-ThirdPartyUpdatesPage -Item $item
                $versionPage = if ($item.ReleaseUrl -match '^https://[^\s()]+$') { $item.ReleaseUrl } else { $page }
                if ($item.RemoteVersion -and $versionPage) { $latest = "[$latest]($versionPage)" }
                $source = if ($page) { "[Upstream]($page)" } else { '-' }
                $status = if ($item.CompatibilityStatus -and $item.CompatibilityStatus -ne $item.Status) { "$($item.Status) / $($item.CompatibilityStatus)" } else { $item.Status }
                '| {0} | {1} | {2} | {3} | {4} | {5} |' -f $name,$local,$latest,$status,$source,(ConvertTo-ThirdPartySummaryCell $item.Compatibility)
            }
            ''
        }
        if ($reviews.Count) {
            "### Manual review required: **$($reviews.Count)**"
            ''
        }
        if ($errors.Count) {
            "### Check errors: **$($errors.Count)**"
            ''
            '| Dependency | Error |'
            '| --- | --- |'
            foreach ($item in $errors) {
                '| {0} | {1} |' -f (ConvertTo-ThirdPartySummaryCell $item.DisplayName),(ConvertTo-ThirdPartySummaryCell $item.Error)
            }
            ''
        }
        if ($notInstalled.Count) {
            'Optional/not installed: ' + (($notInstalled | ForEach-Object { ConvertTo-ThirdPartySummaryCell $_.DisplayName }) -join ', ')
        }
    )
    Add-Content -LiteralPath $env:GITHUB_STEP_SUMMARY -Value $summary -Encoding utf8
}
