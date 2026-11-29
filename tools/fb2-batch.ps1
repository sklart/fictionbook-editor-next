#requires -Version 5.1
[CmdletBinding(DefaultParameterSetName = 'Profile')]
param(
    [Parameter(Mandatory, ParameterSetName = 'Plan')][string]$PlanFile,
    [Parameter(Mandatory, ParameterSetName = 'Profile')][string]$ProfilesFile,
    [Parameter(Mandatory, ParameterSetName = 'Profile')][string]$Profile,
    [Parameter(Mandatory, ParameterSetName = 'Profile')]
    [ValidateSet('folders', 'series', 'split')][string]$Grouping,
    [Parameter(Mandatory, ParameterSetName = 'Profile')][string]$SourceFolder,
    [Parameter(Mandatory, ParameterSetName = 'Profile')][string]$Destination,
    [string]$FbeExe = (Join-Path $PSScriptRoot '..\out\Release\FBE.exe'),
    [switch]$Run
)

$ErrorActionPreference = 'Stop'

function Resolve-PlanPath([string]$Path, [string]$PlanFolder) {
    if (-not [IO.Path]::IsPathRooted($Path)) {
        return [IO.Path]::GetFullPath((Join-Path $PlanFolder $Path))
    }
    if ($Path -notmatch '^(?:[A-Za-z]:[\\/]|[\\/]{2})') {
        throw "Use an absolute path or a path relative to the plan folder. Invalid path '$Path'."
    }
    return [IO.Path]::GetFullPath($Path)
}

try {
    if ($PSCmdlet.ParameterSetName -eq 'Plan') {
        $planPath = (Resolve-Path -LiteralPath $PlanFile).ProviderPath
        $planText = Get-Content -LiteralPath $planPath -Raw -Encoding UTF8
        $plan = ConvertFrom-Json -InputObject $planText
        if (-not $planText.TrimStart().StartsWith('{') -or $plan -isnot [pscustomobject] -or
            ($plan.schemaVersion -isnot [int] -and $plan.schemaVersion -isnot [long]) -or $plan.schemaVersion -ne 1) {
            throw 'The FB2 batch plan requires schemaVersion 1.'
        }
        foreach ($key in 'profilesFile', 'profile', 'grouping', 'sourceFolder', 'destination') {
            if ($plan.$key -isnot [string] -or [string]::IsNullOrWhiteSpace($plan.$key)) {
                throw "The FB2 batch plan requires a non-empty '$key' string."
            }
        }
        $planFolder = Split-Path -LiteralPath $planPath
        $ProfilesFile = Resolve-PlanPath $plan.profilesFile $planFolder
        $Profile = $plan.profile
        $Grouping = $plan.grouping
        $SourceFolder = Resolve-PlanPath $plan.sourceFolder $planFolder
        $Destination = Resolve-PlanPath $plan.destination $planFolder
    } else {
        $ProfilesFile = (Resolve-Path -LiteralPath $ProfilesFile).ProviderPath
        $SourceFolder = (Resolve-Path -LiteralPath $SourceFolder).ProviderPath
        $Destination = (Resolve-Path -LiteralPath $Destination).ProviderPath
    }

    $start = [Diagnostics.ProcessStartInfo]::new((Resolve-Path -LiteralPath $FbeExe).ProviderPath)
    $start.UseShellExecute = $false
    $start.CreateNoWindow = $true
    $start.RedirectStandardOutput = $true
    $start.RedirectStandardError = $true
    $start.StandardOutputEncoding = [Text.Encoding]::UTF8
    $start.StandardErrorEncoding = [Text.Encoding]::UTF8
    $action = if ($Run) { 'run' } else { 'preview' }
    $stopName = 'Local\FBE.Fb2Batch.' + [Guid]::NewGuid().ToString('N')
    $arguments = '--fb2-batch', $ProfilesFile, $Profile, $Grouping.ToLowerInvariant(), $SourceFolder, $Destination, $action, $stopName
    # Quote for CommandLineToArgvW, including backslashes before quotes and at the end.
    $start.Arguments = ($arguments | ForEach-Object { '"' + ($_ -replace '(\\*)"', '$1$1\"' -replace '(\\+)$', '$1$1') + '"' }) -join ' '

    $stop = [Threading.EventWaitHandle]::new($false, [Threading.EventResetMode]::ManualReset, $stopName)
    $process = $null
    try {
        $process = [Diagnostics.Process]::Start($start)
        $report = $process.StandardOutput.ReadToEndAsync()
        $errors = $process.StandardError.ReadToEndAsync()
        while (-not $process.WaitForExit(200)) {}
        if ($report.Result) { Write-Output -NoEnumerate ($report.Result.TrimEnd("`r", "`n")) }
        if ($errors.Result) { [Console]::Error.Write($errors.Result) }
        exit $process.ExitCode
    } finally {
        if ($process) {
            if (-not $process.HasExited) {
                $null = $stop.Set()
                $null = $process.WaitForExit(5000)
            }
            $process.Dispose()
        }
        $stop.Dispose()
    }
} catch {
    [Console]::Error.WriteLine($_.Exception.Message)
    exit 2
}
