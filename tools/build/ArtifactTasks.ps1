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

function Assert-FbeArtifactSpace {
    param($Policy, [string]$Kind, [string[]]$Destinations = @(), [switch]$Checkpoint,
        [string]$SystemPath = [Environment]::GetFolderPath([Environment+SpecialFolder]::Windows),
        [scriptblock]$ReadVolume = {
            param($Root)
            $drive = [IO.DriveInfo]::new($Root)
            if (!$drive.IsReady) { throw 'Volume is not ready.' }
            $drive.AvailableFreeSpace
        })

    if (!$Policy.Limits.EstimatedWriteBytes.ContainsKey($Kind)) { throw "Unknown artifact operation: $Kind" }
    if ($Kind -eq 'Scratch') { return }
    if (!$SystemPath) { throw 'Cannot determine the Windows system volume.' }
    $systemVolume = [IO.Path]::GetPathRoot([IO.Path]::GetFullPath($SystemPath))
    $volumes = @{}
    $volumes[$systemVolume] = @{ reserve = [long]$Policy.Limits.SystemReserveBytes; warning = [long]$Policy.Limits.SystemWarningBytes; estimate = 0L; system = $true }
    $estimate = if ($Checkpoint) { 0L } else { [long]$Policy.Limits.EstimatedWriteBytes[$Kind] }
    foreach ($path in @($Policy.Paths.Out) + $Destinations) {
        if (!$path) { continue }
        Assert-FbeArtifactPath $path
        $volume = [IO.Path]::GetPathRoot([IO.Path]::GetFullPath($path))
        if (!$volumes.ContainsKey($volume)) {
            $volumes[$volume] = @{ reserve = [long]$Policy.Limits.WorkReserveBytes; warning = [long]$Policy.Limits.WorkWarningBytes; estimate = 0L; system = $false }
        }
        $volumes[$volume].estimate = $estimate
    }

    $override = 0L
    if ($env:FBE_ARTIFACT_MIN_FREE_BYTES) {
        if ($env:FBE_ARTIFACT_MIN_FREE_BYTES -notmatch '^\d{1,19}$' -or
            -not [long]::TryParse($env:FBE_ARTIFACT_MIN_FREE_BYTES, [ref]$override)) {
            throw 'FBE_ARTIFACT_MIN_FREE_BYTES must be a nonnegative byte count.'
        }
    }

    $failures = @(foreach ($volume in ($volumes.Keys | Sort-Object)) {
        $limit = $volumes[$volume]
        $role = if ($limit.system) { 'system' } else { 'destination' }
        $required = [Math]::Max($override, $limit.reserve + $limit.estimate)
        try {
            $reading = & $ReadVolume $volume
            if ($null -eq $reading -or [long]$reading -lt 0) { throw 'No available-space measurement.' }
            $available = [long]$reading
        } catch {
            "volume=$volume ($role), available=unknown, reserve=$($limit.reserve), estimatedWrite=$($limit.estimate), required=$required bytes ($($_.Exception.Message))"
            continue
        }
        if ($available -lt $required) {
            "volume=$volume ($role), available=$available, reserve=$($limit.reserve), estimatedWrite=$($limit.estimate), required=$required bytes"
        } elseif ($available - $limit.estimate -lt $limit.warning) {
            Write-Warning "Low disk space on $volume ($role): available=$available, reserve=$($limit.reserve), estimatedWrite=$($limit.estimate) bytes."
        }
    })
    if ($failures.Count) {
        throw "Insufficient artifact disk space: $($failures -join ' | '). Run Complete-ArtifactTask.ps1 and recheck free space before retrying."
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

function Test-FbeArtifactEntryActive([switch]$ExclusiveBuild, [string]$Kind, [System.Collections.IDictionary]$Arguments = @{}) {
    $policy = Get-FbeArtifactPolicy
    $active = Get-FbeActiveArtifactTask $policy
    if (!$active -or ($ExclusiveBuild -and $env:FBE_ARTIFACT_BUILD_LOCK -cne $active.Owner.token)) { return $false }
    if ($Kind) { Assert-FbeArtifactSpace $policy $Kind -Destinations @(Get-FbeArtifactDestinations $Arguments $Kind) }
    return $true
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
        Assert-FbeArtifactCleanupTime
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

function Assert-FbeArtifactCleanupTime {
    $deadline = Get-Variable -Name 'FbeArtifactDeadlineUtc' -Scope Script -ValueOnly -ErrorAction SilentlyContinue
    if ($deadline -and [DateTime]::UtcNow -ge $deadline) {
        throw 'Artifact cleanup reached its time budget. Run Complete-ArtifactTask.ps1 manually to continue.'
    }
}

function Get-FbeArtifactFileBytes($Files) {
    $bytes = 0L
    foreach ($file in $Files) { $bytes += [long]$file.Length }
    $bytes
}

function Remove-FbeArtifactTreeItems($Entries, [hashtable]$Tally) {
    foreach ($entry in $Entries) {
        if ($entry.PSIsContainer) { continue }
        Assert-FbeArtifactCleanupTime
        Assert-FbeArtifactPath $entry.FullName
        [IO.File]::SetAttributes($entry.FullName, ($entry.Attributes -band (-bnot [IO.FileAttributes]::ReadOnly)))
        [IO.File]::Delete($entry.FullName)
        if ($null -ne $Tally) { $Tally.files++; $Tally.bytes += $entry.Length }
    }
    foreach ($entry in ($Entries | Where-Object PSIsContainer | Sort-Object { $_.FullName.Length } -Descending)) {
        Assert-FbeArtifactCleanupTime
        Assert-FbeArtifactPath $entry.FullName
        [IO.Directory]::Delete($entry.FullName, $false)
    }
}

function Remove-FbeOwnedArtifactTask($Policy, [string]$Id, [string]$Token, [hashtable]$Tally = @{files=0;bytes=0L}) {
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
    Remove-FbeArtifactTreeItems $entries $Tally
    [IO.File]::Delete($marker)
    try { [IO.Directory]::Delete($directory, $false) }
    catch {
        Assert-FbeArtifactPath $directory
        if ([IO.Directory]::Exists($directory)) {
            [IO.File]::WriteAllText($marker, ($owner | ConvertTo-Json -Compress))
        }
        throw
    }
    $Tally
}

function Test-FbeAbandonedArtifactWorkers($Owner, [string]$Directory) {
    # A worker may outlive its parent after forced termination. Refuse recovery
    # if process inspection fails or a worker can still own the directory.
    try {
        $processes = @(Get-CimInstance Win32_Process -OperationTimeoutSec 3 -ErrorAction Stop)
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

function Invoke-FbeArtifactRecovery($Policy, [switch]$DryRun, [switch]$IncludeProtected) {
    $results = [Collections.Generic.List[object]]::new()
    if (![IO.Directory]::Exists($Policy.Paths.Tasks)) { return }
    $lock = Enter-FbeArtifactLock (Join-Path $Policy.Paths.Tasks '.registry.lock')
    try {
        foreach ($entry in Get-ChildItem -LiteralPath $Policy.Paths.Tasks -Force -ErrorAction Stop) {
            if ($entry.Name -eq '.registry.lock' -and !$entry.PSIsContainer) { continue }
            if (!$entry.PSIsContainer -or $entry.Name -cnotmatch '^[0-9a-f]{12}$') {
                if ($IncludeProtected) { $results.Add(@{ path=$entry.FullName; status='DEFERRED'; reason='Unrecognized task directory' }) }
                continue
            }
            $counts = @{ files=0; bytes=0L }
            try {
                Assert-FbeArtifactCleanupTime
                $owner = Get-FbeArtifactOwner $entry.FullName
                if (!$owner) {
                    $results.Add(@{ id = $entry.Name; path=$entry.FullName; status = 'DEFERRED'; reason = 'Missing owner marker' })
                    continue
                }
                if (Test-FbeArtifactOwnerAlive $owner) {
                    if ($IncludeProtected) { $results.Add(@{ id=$entry.Name; path=$entry.FullName; status='PROTECTED'; reason='Live task' }) }
                    continue
                }
                if (Test-FbeAbandonedArtifactWorkers $owner $entry.FullName) {
                    $results.Add(@{ id = $entry.Name; path=$entry.FullName; status = 'DEFERRED'; reason = 'Worker still active or inaccessible' })
                    continue
                }
                if ($DryRun) {
                    $results.Add(@{ id = $entry.Name; status = 'WOULD_CLEAN'; path = $entry.FullName })
                    continue
                }
                $null = Remove-FbeOwnedArtifactTask $Policy $owner.id $owner.token -Tally $counts
                $results.Add(@{ id = $entry.Name; path=$entry.FullName; status = 'PASS'; files = $counts.files; bytes = $counts.bytes })
            } catch {
                $results.Add(@{ id = $entry.Name; path=$entry.FullName; status = 'DEFERRED'; reason = $_.Exception.Message; files=$counts.files; bytes=$counts.bytes })
            }
        }
    } finally { $lock.Dispose() }
    $results.ToArray()
}

function Limit-FbeArtifactFiles([string]$Directory, [string]$Pattern, [long]$MaxBytes, [int]$Days, [hashtable]$Tally) {
    if (![IO.Directory]::Exists($Directory)) { return }
    Assert-FbeArtifactPath $Directory
    $files = @(Get-ChildItem -LiteralPath $Directory -File -Filter $Pattern -Force -ErrorAction Stop |
        Where-Object { !($_.Attributes -band [IO.FileAttributes]::ReparsePoint) } |
        Sort-Object LastWriteTimeUtc, Name)
    $total = Get-FbeArtifactFileBytes $files
    $cutoff = if ($Days -gt 0) { [DateTime]::UtcNow.AddDays(-$Days) } else { [DateTime]::MinValue }
    foreach ($file in $files) {
        if ($file.LastWriteTimeUtc -ge $cutoff -and $total -le $MaxBytes) { break }
        Assert-FbeArtifactCleanupTime
        Assert-FbeArtifactPath $file.FullName
        [IO.File]::Delete($file.FullName)
        if ($null -ne $Tally) { $Tally.files++; $Tally.bytes += $file.Length }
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
        $rotation = @{files=0;bytes=0L}
        $Receipt.logRotation = $rotation
        $reserve = [Text.Encoding]::UTF8.GetByteCount(($Receipt | ConvertTo-Json -Compress -Depth 6)) + 64
        if ($reserve -gt $Policy.Limits.LogBytes) { throw 'Cleanup receipt would exceed the log budget.' }
        Limit-FbeArtifactFiles $Policy.Paths.Logs '????????????.json' ($Policy.Limits.LogBytes - $reserve) $Policy.Limits.LogDays -Tally $rotation
        [IO.File]::WriteAllText($path, ($Receipt | ConvertTo-Json -Compress -Depth 6))
    } finally { $lock.Dispose() }
}

function Limit-FbeRuntimeDiagnostics($Policy, [long]$ReserveBytes = 0, [hashtable]$Tally) {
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
        Remove-FbeArtifactTreeItems @($bundle.Items | Where-Object FullName -NE $bundle.Marker) $Tally
        $markerBytes = (Get-Item -LiteralPath $bundle.Marker -Force).Length
        [IO.File]::Delete($bundle.Marker)
        if ($null -ne $Tally) { $Tally.files++; $Tally.bytes += $markerBytes }
        [IO.Directory]::Delete($bundle.Path, $false)
        $total -= $bundle.Bytes
    }
}

function Invoke-FbeArtifactRetention($Policy, [switch]$Report) {
    if ([IO.Directory]::Exists($Policy.Paths.Cache)) {
        $item = @{ path=$Policy.Paths.Cache; kind='cache'; status='NOTHING_TO_CLEAN'; files=0; bytes=0L }
        $lock = $null
        try { $lock = Enter-FbeArtifactLock (Join-Path $Policy.Paths.Cache '.use.lock') -Attempts 1 }
        catch [IO.IOException] {
            $item.status = if (($_.Exception.HResult -band 0xffff) -in 32,33) { 'PROTECTED' } else { 'DEFERRED' }
            $item.reason=$_.Exception.Message
        }
        if ($lock) {
            try { Limit-FbeArtifactFiles $Policy.Paths.Cache 'fbe-cache-*' $Policy.Limits.CacheBytes 0 -Tally $item }
            catch { $item.status='DEFERRED'; $item.reason=$_.Exception.Message }
            finally { $lock.Dispose() }
        }
        if ($item.files -and $item.status -eq 'NOTHING_TO_CLEAN') { $item.status='PASS' }
        if ($Report) { $item }
    }
    if ([IO.Directory]::Exists($Policy.Paths.Diagnostics)) {
        $item = @{ path=$Policy.Paths.Diagnostics; kind='diagnostics'; status='NOTHING_TO_CLEAN'; files=0; bytes=0L }
        $mutex = [Threading.Mutex]::new($false, 'Local\FbeRuntimeEvidenceBudget')
        $acquired = $false
        try {
            try { $acquired = $mutex.WaitOne(0) }
            catch [Threading.AbandonedMutexException] { $acquired = $true }
            if ($acquired) { Limit-FbeRuntimeDiagnostics $Policy -Tally $item }
            else { $item.status='PROTECTED'; $item.reason='Runtime diagnostics are in use' }
        } catch { $item.status='DEFERRED'; $item.reason=$_.Exception.Message
        } finally {
            if ($acquired) { $mutex.ReleaseMutex() }
            $mutex.Dispose()
        }
        if ($item.files -and $item.status -eq 'NOTHING_TO_CLEAN') { $item.status='PASS' }
        if ($Report) { $item }
    }
    if ([IO.Directory]::Exists($Policy.Paths.Logs)) {
        $item = @{ path=$Policy.Paths.Logs; kind='logs'; status='NOTHING_TO_CLEAN'; files=0; bytes=0L }
        $lock = $null
        try {
            $lock = Enter-FbeArtifactLock (Join-Path $Policy.Paths.Logs '.receipts.lock') -Attempts 1
            Limit-FbeArtifactFiles $Policy.Paths.Logs '????????????.json' $Policy.Limits.LogBytes $Policy.Limits.LogDays -Tally $item
        } catch { $item.status='DEFERRED'; $item.reason=$_.Exception.Message }
        finally { if ($lock) { $lock.Dispose() } }
        if ($item.files -and $item.status -eq 'NOTHING_TO_CLEAN') { $item.status='PASS' }
        if ($Report) { $item }
    }
}

function Invoke-FbeArtifactTask {
    param([string]$Name, [string]$Kind, [scriptblock]$Operation, [switch]$ExclusiveBuild, [string[]]$Destinations = @())
    $policy = Get-FbeArtifactPolicy
    Assert-FbeArtifactSpace $policy $Kind -Destinations $Destinations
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
        $receipt.recovery = $recovered
        $receipt.retention = @(Invoke-FbeArtifactRetention $policy -Report)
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
            $counts = @{ files=0; bytes=0L }
            try {
                for ($attempt = 0; $attempt -lt 3; $attempt++) {
                    try {
                        $null = Remove-FbeOwnedArtifactTask $policy $id $owner.token -Tally $counts
                        break
                    } catch {
                        if ($attempt -eq 2) { throw }
                        Start-Sleep -Milliseconds 200
                    }
                }
                $receipt.cleanup = if ($counts.files) { 'PASS' } else { 'NOTHING_TO_CLEAN' }
            } catch {
                $receipt.reason = $_.Exception.Message
                Write-Warning "Artifact cleanup DEFERRED for ${id}: $($receipt.reason)"
            }
            $receipt.files = $counts.files
            $receipt.bytes = $counts.bytes
            $receipt.finishedUtc = [DateTime]::UtcNow.ToString('o')
            try { Write-FbeArtifactReceipt $policy $receipt }
            catch { Write-Warning "Could not write artifact cleanup receipt for ${id}: $_" }
        }
        if ($buildLock) { $buildLock.Dispose() }
    }
    $global:LASTEXITCODE = $receipt.exitCode
}

function Get-FbeArtifactDestinations([System.Collections.IDictionary]$Arguments, [string]$Kind) {
    foreach ($key in @('OutputDirectory','OutputFile','BatchOutputDirectory','ArtifactDirectory','EvidenceDirectory','VerificationReport')) {
        if ($Arguments[$key]) { $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath([string]$Arguments[$key]) }
    }
    if ($Kind -eq 'Test' -and $env:FBE_RUNTIME_ISOLATION_ROOT) {
        $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($env:FBE_RUNTIME_ISOLATION_ROOT)
    }
}

function Invoke-FbeArtifactEntry([string]$Path, [System.Collections.IDictionary]$Arguments, [string]$Kind, [switch]$ExclusiveBuild) {
    # Re-enter the normal parameter binder with the original arguments. The
    # active scope is inherited by downstream scripts and native tools.
    $destinations = @(Get-FbeArtifactDestinations $Arguments $Kind)
    Invoke-FbeArtifactTask -Name ([IO.Path]::GetFileNameWithoutExtension($Path)) -Kind $Kind -ExclusiveBuild:$ExclusiveBuild -Destinations $destinations -Operation {
        & $Path @Arguments
    }
}
