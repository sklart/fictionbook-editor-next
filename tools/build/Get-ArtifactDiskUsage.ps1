[CmdletBinding()]
param([string[]]$Directory = @())

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'ArtifactTasks.ps1')
$policy = Get-FbeArtifactPolicy
$disks = @([IO.DriveInfo]::GetDrives() | Where-Object { $_.IsReady -and $_.Name -match '^[C-F]:\\$' } |
    ForEach-Object {
        @{ disk = $_.Name; freeBytes = $_.AvailableFreeSpace; usedBytes = $_.TotalSize - $_.TotalFreeSpace; totalBytes = $_.TotalSize }
    })
$usage = @(foreach ($path in $Directory) {
    $resolved = (Resolve-Path -LiteralPath $path).Path
    $allowed = @($policy.Paths.Out, (Join-Path $policy.Paths.Repository 'build'))
    $withinRoot = @($allowed | Where-Object {
        $resolved -eq $_ -or $resolved.StartsWith($_ + [IO.Path]::DirectorySeparatorChar, [StringComparison]::OrdinalIgnoreCase)
    })
    if (!$withinRoot.Count) { throw "Directory is outside the managed build and output roots: $resolved" }
    $files = @(Get-FbeArtifactTree $resolved | Where-Object { !$_.PSIsContainer })
    @{ path = $resolved; files = $files.Count; bytes = (Get-FbeArtifactFileBytes $files) }
})
@{ measuredUtc = [DateTime]::UtcNow.ToString('o'); disks = $disks; directories = $usage } |
    ConvertTo-Json -Depth 4 -Compress
