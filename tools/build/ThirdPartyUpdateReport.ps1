function Get-ThirdPartyUpdatesPage {
    param([Parameter(Mandatory)]$Item)

    $repository = [string]$Item.Repository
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

function Write-ThirdPartyUpdateSummary {
    param([Parameter(Mandatory)][hashtable]$ByStatus)

    if (!$env:GITHUB_STEP_SUMMARY) { return }

    $updates = $ByStatus['UpdateAvailable']
    $reviews = $ByStatus['NeedsReview']
    $errors = $ByStatus['Error']
    $notInstalled = $ByStatus['NotInstalled']
    $current = $ByStatus['UpToDate'].Count
    $localNewer = $ByStatus['LocalNewer'].Count
    $total = $updates.Count + $reviews.Count + $errors.Count + $notInstalled.Count + $current + $localNewer

    $summary = @(
        if ($errors.Count) { '## {0} Third-party update check failed' -f [char]0x274C }
        elseif ($updates.Count) { '## {0}{1} Third-party updates available' -f [char]0x26A0,[char]0xFE0F }
        elseif ($reviews.Count) { '## {0}{1} Manual review required' -f [char]0x26A0,[char]0xFE0F }
        else { '## {0} All dependencies are up to date' -f [char]0x2705 }
        ''
        "Processed: **$total** | Up to date: **$current** | Local newer: **$localNewer** | Optional/not installed: **$($notInstalled.Count)**"
        ''
        foreach ($section in @(
            @{ Title='Updates available'; Items=$updates },
            @{ Title='Manual review required'; Items=$reviews }
        )) {
            if (!$section.Items.Count) { continue }
            '### {0}: **{1}**' -f $section.Title,$section.Items.Count
            ''
            '| Dependency | Local | Latest |'
            '| --- | --- | --- |'
            foreach ($item in $section.Items) {
                $name = ConvertTo-ThirdPartySummaryCell $item.DisplayName
                $local = ConvertTo-ThirdPartySummaryCell $item.LocalVersion
                $latest = ConvertTo-ThirdPartySummaryCell $item.RemoteVersion
                $page = Get-ThirdPartyUpdatesPage -Item $item
                if ($page) { $latest = "[$latest]($page)" }
                '| {0} | {1} | {2} |' -f $name,$local,$latest
            }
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
