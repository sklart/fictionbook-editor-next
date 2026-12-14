[CmdletBinding()]
param(
    [string]$EventName = $env:GITHUB_EVENT_NAME,
    [string]$RefType = $env:GITHUB_REF_TYPE,
    [string]$Requested = 'STANDARD',
    [string[]]$ChangedPath = @()
)
$ErrorActionPreference = 'Stop'

if ($RefType -eq 'tag' -or $EventName -eq 'schedule') {
    return 'FULL'
}
if ($EventName -eq 'workflow_dispatch') {
    if ($Requested -cnotin @('FAST', 'STANDARD', 'FULL', 'DIAGNOSTIC')) {
        throw "Unknown CI contour: $Requested"
    }
    return $Requested
}

# These Markdown files are outside both the runtime and package inputs.
# A missing, empty or undecodable diff keeps all normal checks enabled.
if ($EventName -in @('pull_request', 'push') -and $ChangedPath.Count) {
    $other = @($ChangedPath | Where-Object {
        $_ -cne 'README.md' -and $_ -cne 'CHANGELOG.md' -and
        ($_ -cnotmatch '^docs/[^\x00-\x1f\x7f]+\.md$' -or $_ -cmatch '^docs/(scripting-api\.md$|reference/|release-notes/)')
    })
    if (-not $other.Count) { return 'DOCUMENTATION' }
}
return 'STANDARD'
