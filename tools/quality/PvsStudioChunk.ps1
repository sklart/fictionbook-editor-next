function Get-FbePvsChunkResult {
    param([string]$Root, [object[]]$Commands, [string[]]$ProgressLines,
        [AllowEmptyCollection()][string[]]$DiagnosticLines, [int]$ExitCode, [bool]$HasReport)

    function New-PathCounter {
        [Collections.Generic.Dictionary[string, int]]::new([StringComparer]::OrdinalIgnoreCase)
    }
    function Add-PathCount($Counts, [string]$Path) {
        $full = [IO.Path]::GetFullPath($Path, $Root).Replace('\', '/')
        if (!$Counts.ContainsKey($full)) { $Counts.Add($full, 0) }
        $Counts[$full]++
    }

    $expected = New-PathCounter
    foreach ($command in $Commands) { Add-PathCount $expected $command.file }
    $started = New-PathCounter
    foreach ($line in $ProgressLines) {
        if ($line -match '^\[\s*\d+%\]\s+Analyzing:\s+(.+)$') { Add-PathCount $started $Matches[1].Trim() }
    }

    $unmatched = @(
        foreach ($path in $expected.Keys) {
            if ($started[$path] -ne $expected[$path]) {
                [ordered]@{ file = [IO.Path]::GetRelativePath($Root, $path).Replace('\', '/')
                    expected = $expected[$path]; started = [int]$started[$path] }
            }
        }
        foreach ($path in $started.Keys) {
            if (!$expected.ContainsKey($path)) {
                [ordered]@{ file = [IO.Path]::GetRelativePath($Root, $path).Replace('\', '/')
                    expected = 0; started = $started[$path] }
            }
        }
    )
    $infrastructure = [Collections.Generic.List[object]]::new()
    $unreadable = 0
    $diagnosticCount = 0
    foreach ($line in $DiagnosticLines) {
        if (!$line.Trim()) { continue }
        try {
            $diagnostic = $line | ConvertFrom-Json -ErrorAction Stop
            if (!$diagnostic.code) { throw 'Diagnostic without rule identifier.' }
            $diagnosticCount++
            if ($diagnostic.code -eq 'V006' -or $diagnostic.level -eq 0) {
                $infrastructure.Add([ordered]@{ rule = $diagnostic.code; path = @($diagnostic.positions.file); message = $diagnostic.message })
            }
        } catch { $unreadable++ }
    }
    $complete = $ExitCode -in 0, 2 -and $HasReport -and !$infrastructure.Count -and !$unreadable -and !$unmatched.Count
    [ordered]@{
        status = if ($complete) { 'PASS' } else { 'FAIL' }
        exitCode = $ExitCode
        units = $Commands.Count
        started = [int](($started.Values | Measure-Object -Sum).Sum)
        analyzedFiles = @($expected.Keys | Where-Object { $started[$_] -eq $expected[$_] } |
            ForEach-Object { [IO.Path]::GetRelativePath($Root, $_).Replace('\', '/') } | Sort-Object)
        unmatched = $unmatched
        infrastructureDiagnostics = @($infrastructure)
        unreadableDiagnostics = $unreadable
        diagnostics = $diagnosticCount
    }
}
