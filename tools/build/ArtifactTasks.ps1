function Get-FbeArtifactPolicy {
    $repository = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../..'))
    $paths = @{
        Repository = $repository
        Out = Join-Path $repository 'out'
        Tasks = Join-Path $repository 'out/t'
        Runtime = Join-Path $repository 'out/r'
        Logs = Join-Path $repository 'out/logs/artifact-tasks'
        Diagnostics = Join-Path $repository 'out/tests/managed-diagnostics'
        Cache = Join-Path $repository 'out/cache/managed'
    }
    foreach ($path in $paths.Values) { Assert-FbeArtifactPath $path }
    [pscustomobject]@{
        Paths = $paths
        Limits = Import-PowerShellDataFile -LiteralPath (Join-Path $PSScriptRoot 'ArtifactPolicy.psd1')
    }
}

function Assert-FbeArtifactPath([string]$Path) {
    $current = [IO.Path]::GetFullPath($Path)
    while ($current) {
        try { $item = Get-Item -LiteralPath $current -Force -ErrorAction Stop }
        catch [System.Management.Automation.ItemNotFoundException] { $item = $null }
        if ($item -and ($item.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
            throw "Artifact path contains a reparse point: $current"
        }
        $current = [IO.Path]::GetDirectoryName($current)
    }
}

function Assert-FbeArtifactSpace($Policy, [string]$Kind) {
    $required = [long]$Policy.Limits.MinimumFreeBytes[$Kind]
    if ($env:FBE_ARTIFACT_MIN_FREE_BYTES) {
        if ($env:FBE_ARTIFACT_MIN_FREE_BYTES -notmatch '^\d{1,19}$' -or
            -not [long]::TryParse($env:FBE_ARTIFACT_MIN_FREE_BYTES, [ref]$required)) {
            throw 'FBE_ARTIFACT_MIN_FREE_BYTES must be a nonnegative byte count.'
        }
    }
    $available = [IO.DriveInfo]::new([IO.Path]::GetPathRoot($Policy.Paths.Out)).AvailableFreeSpace
    if ($available -lt $required) {
        throw "Insufficient artifact disk space: required=$required bytes; available=$available bytes; path=$($Policy.Paths.Out)"
    }
}

function Get-FbeArtifactOwner([string]$Directory) {
    $marker = Join-Path $Directory '.fbe-task.json'
    Assert-FbeArtifactPath $marker
    if (![IO.File]::Exists($marker)) { return }
    $owner = [IO.File]::ReadAllText($marker) | ConvertFrom-Json -ErrorAction Stop
    if ($owner.version -ne 1 -or $owner.id -cne [IO.Path]::GetFileName($Directory) -or
        $owner.token -cnotmatch '^[a-f0-9]{32}$' -or $owner.pid -le 0 -or $owner.startTicks -le 0) {
        throw "Invalid artifact owner marker: $marker"
    }
    $owner
}

function Test-FbeArtifactOwnerAlive($Owner) {
    $process = Get-Process -Id $Owner.pid -ErrorAction SilentlyContinue
    if (!$process) { return $false }
    try { return $process.StartTime.ToUniversalTime().Ticks -eq [long]$Owner.startTicks }
    catch { return $true }
}

function Get-FbeActiveArtifactTask($Policy) {
    if ($env:FBE_ARTIFACT_TASK_ID -cnotmatch '^[0-9a-f]{12}$' -or !$env:FBE_ARTIFACT_TASK_TOKEN) { return }
    $directory = Join-Path $Policy.Paths.Tasks $env:FBE_ARTIFACT_TASK_ID
    $owner = Get-FbeArtifactOwner $directory
    if ($owner -and $env:FBE_ARTIFACT_TASK_TOKEN -ceq $owner.token -and (Test-FbeArtifactOwnerAlive $owner)) {
        [pscustomobject]@{ Directory = $directory; Owner = $owner }
    }
}

function Test-FbeArtifactEntryActive([switch]$ExclusiveBuild) {
    $active = Get-FbeActiveArtifactTask (Get-FbeArtifactPolicy)
    return ($null -ne $active -and (!$ExclusiveBuild -or $env:FBE_ARTIFACT_BUILD_LOCK -ceq $active.Owner.token))
}

function Enter-FbeArtifactLock([string]$Path, [int]$Attempts = 20) {
    Assert-FbeArtifactPath $Path
    [IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($Path)) | Out-Null
    for ($attempt = 0; $attempt -lt $Attempts; $attempt++) {
        try { return [IO.File]::Open($Path, 'OpenOrCreate', 'ReadWrite', 'None') }
        catch [IO.IOException] {
            if ($attempt + 1 -eq $Attempts) { throw }
            Start-Sleep -Milliseconds 100
        }
    }
}

function Get-FbeArtifactTree([string]$Directory) {
    Assert-FbeArtifactPath $Directory
    $pending = [Collections.Generic.Stack[string]]::new()
    $pending.Push($Directory)
    while ($pending.Count) {
        $parent = $pending.Pop()
        Assert-FbeArtifactPath $parent
        foreach ($entry in Get-ChildItem -LiteralPath $parent -Force -ErrorAction Stop) {
            if ($entry.Attributes -band [IO.FileAttributes]::ReparsePoint) {
                throw "Artifact tree contains a reparse point: $($entry.FullName)"
            }
            $entry
            if ($entry.PSIsContainer) { $pending.Push($entry.FullName) }
        }
    }
}

function Get-FbeArtifactFileBytes($Files) {
    $bytes = 0L
    foreach ($file in $Files) { $bytes += [long]$file.Length }
    $bytes
}

function Remove-FbeArtifactTreeItems($Entries) {
    foreach ($entry in $Entries) {
        if ($entry.PSIsContainer) { continue }
        Assert-FbeArtifactPath $entry.FullName
        [IO.File]::SetAttributes($entry.FullName, ($entry.Attributes -band (-bnot [IO.FileAttributes]::ReadOnly)))
        [IO.File]::Delete($entry.FullName)
    }
    foreach ($entry in ($Entries | Where-Object PSIsContainer | Sort-Object { $_.FullName.Length } -Descending)) {
        Assert-FbeArtifactPath $entry.FullName
        [IO.Directory]::Delete($entry.FullName, $false)
    }
}

function Remove-FbeOwnedArtifactTask($Policy, [string]$Id, [string]$Token) {
    if ($Id -cnotmatch '^[0-9a-f]{12}$') { throw 'Invalid artifact task ID.' }
    $directory = Join-Path $Policy.Paths.Tasks $Id
    Assert-FbeArtifactPath $directory
    if (![IO.Directory]::Exists($directory)) { return @{ files = 0; bytes = 0 } }
    $owner = Get-FbeArtifactOwner $directory
    if (!$owner -or $owner.token -cne $Token) { throw "Artifact task ownership mismatch: $directory" }
    $marker = Join-Path $directory '.fbe-task.json'
    # Validate the entire tree first. Keep the owner marker until all other
    # entries are gone so recovery can retry after a sharing violation.
    $entries = @(Get-FbeArtifactTree $directory | Where-Object FullName -NE $marker)
    if (@($entries | Where-Object { $_.Name -in '.fbe-runtime-owner.json','.git' }).Count) {
        throw "Task contains a test runtime or Git checkout that requires its own finalizer: $directory"
    }
    $files = @($entries | Where-Object { !$_.PSIsContainer })
    $bytes = Get-FbeArtifactFileBytes $files
    Remove-FbeArtifactTreeItems $entries
    [IO.File]::Delete($marker)
    try { [IO.Directory]::Delete($directory, $false) }
    catch {
        Assert-FbeArtifactPath $directory
        if ([IO.Directory]::Exists($directory)) {
            [IO.File]::WriteAllText($marker, ($owner | ConvertTo-Json -Compress))
        }
        throw
    }
    @{ files = $files.Count; bytes = $bytes }
}

function Test-FbeAbandonedArtifactWorkers($Owner, [string]$Directory) {
    # A worker may outlive its parent after forced termination. Refuse recovery
    # if process inspection fails or a worker can still own the directory.
    try {
        $processes = @(Get-CimInstance Win32_Process -ErrorAction Stop)
        foreach ($process in $processes) {
            if ($process.ProcessId -eq $PID) { continue }
            if ($process.ParentProcessId -eq $Owner.pid -and
                $process.CreationDate.ToUniversalTime().Ticks -ge [long]$Owner.startTicks) { return $true }
            if ($process.CommandLine -and $process.CommandLine.IndexOf($Directory, [StringComparison]::OrdinalIgnoreCase) -ge 0) {
                return $true
            }
            if ($process.Name -match '^(msbuild|cl|clang-cl|cmake|ninja|link|lld-link|makensis|FBE|FBEConvertCLI|cdb|7z)\.exe$') {
                return $true
            }
        }
        return $false
    } catch { return $true }
}

function Invoke-FbeArtifactRecovery($Policy, [switch]$DryRun) {
    $results = [Collections.Generic.List[object]]::new()
    if (![IO.Directory]::Exists($Policy.Paths.Tasks)) { return }
    $lock = Enter-FbeArtifactLock (Join-Path $Policy.Paths.Tasks '.registry.lock')
    try {
        foreach ($entry in Get-ChildItem -LiteralPath $Policy.Paths.Tasks -Directory -Force -ErrorAction Stop) {
            if ($entry.Name -cnotmatch '^[0-9a-f]{12}$') { continue }
            try {
                $owner = Get-FbeArtifactOwner $entry.FullName
                if (!$owner) {
                    $results.Add(@{ id = $entry.Name; status = 'DEFERRED'; reason = 'Missing owner marker' })
                    continue
                }
                if (Test-FbeArtifactOwnerAlive $owner) { continue }
                if (Test-FbeAbandonedArtifactWorkers $owner $entry.FullName) {
                    $results.Add(@{ id = $entry.Name; status = 'DEFERRED'; reason = 'Worker still active or inaccessible' })
                    continue
                }
                if ($DryRun) {
                    $results.Add(@{ id = $entry.Name; status = 'WOULD_CLEAN'; path = $entry.FullName })
                    continue
                }
                $result = Remove-FbeOwnedArtifactTask $Policy $owner.id $owner.token
                $results.Add(@{ id = $entry.Name; status = 'PASS'; files = $result.files; bytes = $result.bytes })
            } catch {
                $results.Add(@{ id = $entry.Name; status = 'DEFERRED'; reason = $_.Exception.Message })
            }
        }
    } finally { $lock.Dispose() }
    $results.ToArray()
}

function Limit-FbeArtifactFiles([string]$Directory, [string]$Pattern, [long]$MaxBytes, [int]$Days) {
    if (![IO.Directory]::Exists($Directory)) { return }
    Assert-FbeArtifactPath $Directory
    $files = @(Get-ChildItem -LiteralPath $Directory -File -Filter $Pattern -Force -ErrorAction Stop |
        Where-Object { !($_.Attributes -band [IO.FileAttributes]::ReparsePoint) } |
        Sort-Object LastWriteTimeUtc, Name)
    $total = Get-FbeArtifactFileBytes $files
    $cutoff = if ($Days -gt 0) { [DateTime]::UtcNow.AddDays(-$Days) } else { [DateTime]::MinValue }
    foreach ($file in $files) {
        if ($file.LastWriteTimeUtc -ge $cutoff -and $total -le $MaxBytes) { break }
        Assert-FbeArtifactPath $file.FullName
        [IO.File]::Delete($file.FullName)
        $total -= $file.Length
    }
}

function Write-FbeArtifactReceipt($Policy, $Receipt) {
    Assert-FbeArtifactPath $Policy.Paths.Logs
    $lock = Enter-FbeArtifactLock (Join-Path $Policy.Paths.Logs '.receipts.lock')
    try {
        $name = $Receipt.id + '.json'
        $path = Join-Path $Policy.Paths.Logs $name
        Assert-FbeArtifactPath $path
        [IO.File]::WriteAllText($path, ($Receipt | ConvertTo-Json -Compress -Depth 4))
        Limit-FbeArtifactFiles $Policy.Paths.Logs '????????????.json' $Policy.Limits.LogBytes $Policy.Limits.LogDays
    } finally { $lock.Dispose() }
}

function Limit-FbeRuntimeDiagnostics($Policy, [long]$ReserveBytes = 0) {
    $directory = $Policy.Paths.Diagnostics
    if (![IO.Directory]::Exists($directory)) { return }
    Assert-FbeArtifactPath $directory
    $cutoff = [DateTime]::UtcNow.AddDays(-$Policy.Limits.DiagnosticDays)
    $bundles = @(foreach ($entry in Get-ChildItem -LiteralPath $directory -Directory -Force -ErrorAction Stop) {
        if ($entry.Name -cnotmatch '^fr-(?:[0-9a-f]{16}|[0-9a-f]{32})$' -or
            ($entry.Attributes -band [IO.FileAttributes]::ReparsePoint)) { continue }
        $marker = Join-Path $entry.FullName 'artifact-summary.txt'
        if (![IO.File]::Exists($marker)) { continue }
        Assert-FbeArtifactPath $marker
        $items = @(Get-FbeArtifactTree $entry.FullName)
        $size = Get-FbeArtifactFileBytes @($items | Where-Object { !$_.PSIsContainer })
        [pscustomobject]@{ Path = $entry.FullName; Marker = $marker; Items = $items; Bytes = $size; Finished = [IO.File]::GetLastWriteTimeUtc($marker) }
    })
    $total = 0L
    foreach ($bundle in $bundles) { $total += $bundle.Bytes }
    foreach ($bundle in ($bundles | Sort-Object Finished,Path)) {
        if ($bundle.Finished -ge $cutoff -and $total + $ReserveBytes -le $Policy.Limits.DiagnosticBytes) { break }
        Remove-FbeArtifactTreeItems @($bundle.Items | Where-Object FullName -NE $bundle.Marker)
        [IO.File]::Delete($bundle.Marker)
        [IO.Directory]::Delete($bundle.Path, $false)
        $total -= $bundle.Bytes
    }
}

function Invoke-FbeArtifactRetention($Policy) {
    if (![IO.Directory]::Exists($Policy.Paths.Tasks)) { return }
    if ([IO.Directory]::Exists($Policy.Paths.Cache)) {
        $lock = $null
        try { $lock = Enter-FbeArtifactLock (Join-Path $Policy.Paths.Cache '.use.lock') -Attempts 1 }
        catch [IO.IOException] { Write-Verbose 'Archive cache is in use, its producer enforces the limit.' }
        if ($lock) {
            try { Limit-FbeArtifactFiles $Policy.Paths.Cache 'fbe-cache-*' $Policy.Limits.CacheBytes 0 }
            finally { $lock.Dispose() }
        }
    }
    if ([IO.Directory]::Exists($Policy.Paths.Diagnostics)) {
        $mutex = [Threading.Mutex]::new($false, 'Local\FbeRuntimeEvidenceBudget')
        $acquired = $false
        try {
            try { $acquired = $mutex.WaitOne(0) }
            catch [Threading.AbandonedMutexException] { $acquired = $true }
            if ($acquired) { Limit-FbeRuntimeDiagnostics $Policy }
        } finally {
            if ($acquired) { $mutex.ReleaseMutex() }
            $mutex.Dispose()
        }
    }
}

function Invoke-FbeArtifactTask {
    param([string]$Name, [string]$Kind, [scriptblock]$Operation, [switch]$ExclusiveBuild)
    $policy = Get-FbeArtifactPolicy
    Assert-FbeArtifactSpace $policy $Kind
    $active = Get-FbeActiveArtifactTask $policy
    if ($active) {
        if (!$ExclusiveBuild -or $env:FBE_ARTIFACT_BUILD_LOCK -ceq $active.Owner.token) {
            & $Operation
            return
        }
        $previousLock = $env:FBE_ARTIFACT_BUILD_LOCK
        $nestedLock = Enter-FbeArtifactLock (Join-Path $policy.Paths.Out '.build-output.lock')
        try {
            $env:FBE_ARTIFACT_BUILD_LOCK = $active.Owner.token
            & $Operation
        } finally {
            $env:FBE_ARTIFACT_BUILD_LOCK = $previousLock
            $nestedLock.Dispose()
        }
        return
    }

    $old = @{}
    foreach ($nameToSave in 'TEMP','TMP','FBE_ARTIFACT_TASK_ID','FBE_ARTIFACT_TASK_TOKEN','FBE_ARTIFACT_BUILD_LOCK','PYTHONDONTWRITEBYTECODE') {
        $old[$nameToSave] = [Environment]::GetEnvironmentVariable($nameToSave, 'Process')
    }
    $id = [guid]::NewGuid().ToString('N').Substring(0,12)
    $directory = Join-Path $policy.Paths.Tasks $id
    Assert-FbeArtifactPath $directory
    $buildLock = $null
    $registered = $false
    $receipt = [ordered]@{
        id = $id; task = $Name; pid = $PID; kind = $Kind; cleanup = 'DEFERRED'
        exitCode = 1; files = 0; bytes = 0; finishedUtc = $null
    }
    try {
        $recovered = @(Invoke-FbeArtifactRecovery $policy)
        if ($recovered.Count) { Write-Verbose ($recovered | ConvertTo-Json -Compress) }
        Invoke-FbeArtifactRetention $policy
        if ($ExclusiveBuild) { $buildLock = Enter-FbeArtifactLock (Join-Path $policy.Paths.Out '.build-output.lock') }
        $registryLock = Enter-FbeArtifactLock (Join-Path $policy.Paths.Tasks '.registry.lock')
        try {
            if ([IO.Directory]::Exists($directory)) { throw "Artifact task already exists: $directory" }
            [IO.Directory]::CreateDirectory($directory) | Out-Null
            $owner = @{
                version = 1; id = $id; token = [guid]::NewGuid().ToString('N')
                pid = $PID; startTicks = (Get-Process -Id $PID).StartTime.ToUniversalTime().Ticks
            }
            [IO.File]::WriteAllText((Join-Path $directory '.fbe-task.json'), ($owner | ConvertTo-Json -Compress))
            $registered = $true
        } finally { $registryLock.Dispose() }
        $env:TEMP = $directory
        $env:TMP = $directory
        $env:FBE_ARTIFACT_TASK_ID = $id
        $env:FBE_ARTIFACT_TASK_TOKEN = $owner.token
        if ($buildLock) { $env:FBE_ARTIFACT_BUILD_LOCK = $owner.token }
        $env:PYTHONDONTWRITEBYTECODE = '1'
        $global:LASTEXITCODE = 0
        & $Operation
        $receipt.exitCode = $global:LASTEXITCODE
    } finally {
        foreach ($key in $old.Keys) { [Environment]::SetEnvironmentVariable($key, $old[$key], 'Process') }
        if ($registered) {
            try {
                for ($attempt = 0; $attempt -lt 3; $attempt++) {
                    try {
                        $removed = Remove-FbeOwnedArtifactTask $policy $id $owner.token
                        break
                    } catch {
                        if ($attempt -eq 2) { throw }
                        Start-Sleep -Milliseconds 200
                    }
                }
                $receipt.cleanup = if ($removed.files) { 'PASS' } else { 'NOTHING_TO_CLEAN' }
                $receipt.files = $removed.files
                $receipt.bytes = $removed.bytes
            } catch {
                $receipt.reason = $_.Exception.Message
                Write-Warning "Artifact cleanup DEFERRED for ${id}: $($receipt.reason)"
            }
            $receipt.finishedUtc = [DateTime]::UtcNow.ToString('o')
            try { Write-FbeArtifactReceipt $policy $receipt }
            catch { Write-Warning "Could not write artifact cleanup receipt for ${id}: $_" }
        }
        if ($buildLock) { $buildLock.Dispose() }
    }
    $global:LASTEXITCODE = $receipt.exitCode
}

function Invoke-FbeArtifactEntry([string]$Path, [System.Collections.IDictionary]$Arguments, [string]$Kind, [switch]$ExclusiveBuild) {
    # Re-enter the normal parameter binder with the original arguments. The
    # active scope is inherited by downstream scripts and native tools.
    Invoke-FbeArtifactTask -Name ([IO.Path]::GetFileNameWithoutExtension($Path)) -Kind $Kind -ExclusiveBuild:$ExclusiveBuild -Operation {
        & $Path @Arguments
    }
}
