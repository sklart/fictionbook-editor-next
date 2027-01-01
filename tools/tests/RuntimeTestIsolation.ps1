Set-StrictMode -Version Latest
. (Join-Path $PSScriptRoot '../build/ArtifactTasks.ps1')

function Get-IsolatedFbeRoot {
    $runtimeRoot = if ($env:FBE_RUNTIME_ISOLATION_ROOT) {
        # A diagnostic collector may explicitly bind its test to a short or
        # observed directory. The caller owns that parent, we own only fr-*.
        [IO.Path]::GetFullPath($env:FBE_RUNTIME_ISOLATION_ROOT)
    } else { (Get-FbeArtifactPolicy).Paths.Runtime }
    if ($runtimeRoot -eq [IO.Path]::GetPathRoot($runtimeRoot)) { throw 'Invalid isolated runtime root.' }
    Assert-FbeArtifactPath $runtimeRoot
    [IO.Directory]::CreateDirectory($runtimeRoot).FullName
}

function Assert-IsolatedFbeFreeSpace {
    param([ValidateRange(0, [long]::MaxValue)][long]$RequiredBytes = 256MB, [string]$Path = (Get-IsolatedFbeRoot))
    $tempPath = [IO.Path]::GetFullPath($Path)
    $volume = [IO.Path]::GetPathRoot($tempPath)
    if ([string]::IsNullOrEmpty($volume)) { throw "Cannot determine temporary volume: $tempPath" }
    $available = ([IO.DriveInfo]::new($volume)).AvailableFreeSpace
    if ($available -lt $RequiredBytes) {
        throw "Insufficient temporary disk space: required=$RequiredBytes bytes; available=$available bytes; path=$tempPath"
    }
}

function Assert-IsolatedFbeEvidenceBudget {
    param([long]$ExistingBytes)
    if ($ExistingBytes -lt 0 -or $ExistingBytes -gt (2GB - 20MB)) { throw 'Evidence budget is full.' }
}

function New-IsolatedFbeScratchDirectory {
    param([Parameter(Mandatory)][string]$Name, [switch]$RuntimePayload)
    if ([string]::IsNullOrWhiteSpace($Name) -or $Name -match '[\\/:*?"<>|]') { throw 'Invalid isolated test name.' }
    Remove-AbandonedIsolatedFbeRuntimes
    Assert-IsolatedFbeFreeSpace
    $root = Join-Path (Get-IsolatedFbeRoot) ('fr-' + [guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory -Path $root -ErrorAction Stop | Out-Null
    try {
        $dataName = "$Name-" + [guid]::NewGuid().ToString('N')
        $owner = @{ version = 1; pid = $PID; startTicks = (Get-Process -Id $PID).StartTime.ToUniversalTime().Ticks; dataName = $dataName; preserveContents = -not $RuntimePayload }
        [IO.File]::WriteAllText((Join-Path $root '.fbe-runtime-owner.json'), ($owner | ConvertTo-Json -Compress), [Text.UTF8Encoding]::new($false))
        return [pscustomobject]@{ Root = $root; Runtime = $root; Exe = Join-Path $root 'FBE.exe'; DataPath = Join-Path $root $dataName; StagePath = Join-Path $root 'test-stage.txt' }
    } catch {
        Remove-Item -LiteralPath $root -Recurse -Force -ErrorAction Stop
        throw
    }
}

function New-IsolatedFbeRuntime {
    param([Parameter(Mandatory)][string]$FbeExe, [Parameter(Mandatory)][string]$Name,
        [switch]$AbandonedRuntimeSweepDone, [switch]$WithoutBundledScriptCards)

    if ([string]::IsNullOrWhiteSpace($Name) -or $Name -match '[\\/:*?"<>|]') { throw 'Invalid isolated test name.' }

    if (!$AbandonedRuntimeSweepDone) { Remove-AbandonedIsolatedFbeRuntimes }
    $sourceExe = (Resolve-Path -LiteralPath $FbeExe).Path
    $sourceRoot = [IO.Path]::GetFullPath((Split-Path -Parent $sourceExe)).TrimEnd('\')
    $excluded = @('.fbe-runtime-owner.json', 'Data', 'test-obj')
    if ($WithoutBundledScriptCards) { $excluded += 'ScriptCards' }
    $payload = @(Get-ChildItem -LiteralPath $sourceRoot -Force -ErrorAction Stop | Where-Object { $_.Name -notin $excluded })
    $payloadEntries = [Collections.Generic.List[object]]::new()
    $debugExtensions = @('.pdb', '.lib', '.exp', '.obj', '.ilk', '.ipdb', '.iobj')
    [long]$payloadBytes = 0
    foreach ($item in $payload) {
        if ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw "Runtime payload contains a reparse point: $($item.FullName)" }
        $entries = @($item)
        if ($item.PSIsContainer) { $entries += @(Get-ChildItem -LiteralPath $item.FullName -Recurse -Force -ErrorAction Stop) }
        foreach ($entry in $entries) {
            if ($entry.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw "Runtime payload contains a reparse point: $($entry.FullName)" }
            if (-not $entry.PSIsContainer -and $entry.Extension.ToLowerInvariant() -in $debugExtensions) { continue }
            if (-not $entry.PSIsContainer) { $payloadBytes += $entry.Length }
            $payloadEntries.Add($entry)
        }
    }
    Assert-IsolatedFbeFreeSpace -RequiredBytes ($payloadBytes + 256MB)
    # Keep the parent shallow. Installed-mode registry isolation requires
    # the complete 32-digit GUID in the runtime directory name.
    $root = Join-Path (Get-IsolatedFbeRoot) ('fr-' + [guid]::NewGuid().ToString('N'))
    $runtime = $root
    New-Item -ItemType Directory -Path $root -ErrorAction Stop | Out-Null
    try {
        $dataName = "$Name-" + [guid]::NewGuid().ToString('N')
        $dataPath = Join-Path $runtime $dataName
        $owner = @{ version = 1; pid = $PID; startTicks = (Get-Process -Id $PID).StartTime.ToUniversalTime().Ticks; dataName = $dataName; sourceRuntime = $sourceRoot }
        [IO.File]::WriteAllText((Join-Path $root '.fbe-runtime-owner.json'), ($owner | ConvertTo-Json -Compress), [Text.UTF8Encoding]::new($false))
        foreach ($entry in $payloadEntries) {
            $relative = $entry.FullName.Substring($sourceRoot.Length).TrimStart('\')
            $target = Join-Path $runtime $relative
            if ($entry.PSIsContainer) { New-Item -ItemType Directory -Path $target -Force -ErrorAction Stop | Out-Null }
            else {
                New-Item -ItemType Directory -Path (Split-Path -Parent $target) -Force -ErrorAction Stop | Out-Null
                Copy-Item -LiteralPath $entry.FullName -Destination $target -Force -ErrorAction Stop
            }
        }
        New-Item -ItemType Directory -Path $dataPath -ErrorAction Stop | Out-Null
        [IO.File]::WriteAllText((Join-Path $runtime 'portable.ini'), "[Portable]`r`nDataPath=$dataName`r`n", [Text.UTF8Encoding]::new($false))
        return [pscustomobject]@{
            Root = $root; Runtime = $runtime; Exe = Join-Path $runtime 'FBE.exe'; DataPath = $dataPath
            StagePath = Join-Path $root 'test-stage.txt'; SourceRuntime = $sourceRoot
            LaunchedProcesses = [Collections.Generic.List[object]]::new()
        }
    } catch {
        Remove-Item -LiteralPath $root -Recurse -Force -ErrorAction Stop
        throw
    }
}

function Remove-AbandonedIsolatedFbeRuntimes {
    param([switch]$PassThru, [switch]$DryRun)
    $temp = Get-IsolatedFbeRoot
    $lockPath = Join-Path $temp 'fbe-runtime-cleanup.lock'
    try { $lock = [IO.File]::Open($lockPath, [IO.FileMode]::OpenOrCreate, [IO.FileAccess]::ReadWrite, [IO.FileShare]::None) }
    catch [IO.IOException] {
        if ($PassThru) { @{path=$temp;status='DEFERRED';reason='Runtime cleanup lock unavailable'} }
        return
    }
    try {
        foreach ($entry in @(Get-ChildItem -LiteralPath $temp -Directory -Filter 'fr-*' -ErrorAction Stop)) {
            if ($entry.Name -notmatch '^fr-(?:[0-9a-f]{16}|[0-9a-f]{32})$' -or ($entry.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
                if ($PassThru) { @{path=$entry.FullName;status='DEFERRED';reason='Unrecognized or linked runtime directory'} }
                continue
            }
            $marker = Join-Path $entry.FullName '.fbe-runtime-owner.json'
            if (-not (Test-Path -LiteralPath $marker -PathType Leaf)) {
                if ($PassThru) { @{path=$entry.FullName;status='DEFERRED';reason='Missing runtime owner marker'} }
                continue
            }
            $counts = @{files=0;bytes=0L}
            try {
                Assert-FbeArtifactPath $marker
                $owner = Get-Content -LiteralPath $marker -Raw -ErrorAction Stop | ConvertFrom-Json -ErrorAction Stop
                if ($owner.version -ne 1 -or $owner.pid -le 0 -or $owner.startTicks -le 0 -or $owner.dataName -notmatch '^[^\\/:*?"<>|]+-[0-9a-f]{32}$') {
                    throw 'Invalid runtime owner marker'
                }
                $process = Get-Process -Id $owner.pid -ErrorAction SilentlyContinue
                if ($process) {
                    if ($process.StartTime.ToUniversalTime().Ticks -eq [long]$owner.startTicks) {
                        if ($PassThru) { @{path=$entry.FullName;status='PROTECTED';reason='Live runtime'} }
                        continue
                    }
                }
                $sourceRuntime = if ($null -ne $owner.PSObject.Properties['sourceRuntime']) { [string]$owner.sourceRuntime } else { '' }
                $isolation = [pscustomobject]@{ Root = $entry.FullName; Exe = Join-Path $entry.FullName 'FBE.exe'; DataPath = Join-Path $entry.FullName $owner.dataName; SourceRuntime = $sourceRuntime }
                $preserveContents = $null -ne $owner.PSObject.Properties['preserveContents'] -and $owner.preserveContents -eq $true
                if ($DryRun) {
                    if ($PassThru) { @{ id = $entry.Name; path = $entry.FullName; status = 'WOULD_CLEAN' } }
                    continue
                }
                Complete-IsolatedFbeRuntime -Isolation $isolation -Passed $false -PreserveContents:$preserveContents -CleanupTally $counts
                if ($PassThru) { @{ id = $entry.Name; path = $entry.FullName; status = 'PASS'; files=$counts.files; bytes=$counts.bytes } }
            } catch {
                if ($PassThru) { @{ id = $entry.Name; path = $entry.FullName; status = 'DEFERRED'; reason = $_.Exception.Message; files=$counts.files; bytes=$counts.bytes } }
                else { Write-Warning "Could not clean abandoned runtime $($entry.FullName): $_" }
            }
        }
    } finally { $lock.Dispose() }
}

function New-IsolatedFbeSettingsSeed {
    param([Parameter(Mandatory)]$Isolation, [string]$StartupScriptsDirectory)

    $settingsDir = Join-Path $Isolation.DataPath 'Settings'
    New-Item -ItemType Directory -Path $settingsDir -Force | Out-Null
    $settingsFile = Join-Path $settingsDir 'Settings.xml'
    # CSettings reads /FBE/Settings[@ID="0"]; omitted fields retain its defaults.
    $xml = '<?xml version="1.0" encoding="utf-8"?><FBE><Settings ID="0"><DocumentTreeScripts>false</DocumentTreeScripts><InterfaceTheme>0</InterfaceTheme></Settings></FBE>'
    if($StartupScriptsDirectory) {
        # A fixture can exercise real startup validation with its own catalog,
        # without loading every unrelated bundled/user macro before its probe.
        $scripts = [IO.Path]::GetFullPath($StartupScriptsDirectory)
        $ownedRoot = [IO.Path]::GetFullPath($Isolation.Root).TrimEnd('\') + '\'
        if(-not $scripts.StartsWith($ownedRoot, [StringComparison]::OrdinalIgnoreCase)) { throw "Startup script fixture must belong to its disposable runtime: $scripts" }
        New-Item -ItemType Directory -Path $scripts -Force | Out-Null
        $startupXml = '<ScriptsFolder>' + [Security.SecurityElement]::Escape($scripts) + '</ScriptsFolder><CheckScriptsOnStartup>true</CheckScriptsOnStartup>'
        $xml = $xml.Replace('</Settings>', $startupXml + '</Settings>')
    }
    [IO.File]::WriteAllText($settingsFile, $xml, [Text.UTF8Encoding]::new($false))
    return $settingsFile
}

function Set-IsolatedRuntimeStage {
    param([Parameter(Mandatory)]$Isolation, [Parameter(Mandatory)][string]$Stage)
    [IO.File]::WriteAllText($Isolation.StagePath, "stage=$Stage`r`nutc=$([DateTime]::UtcNow.ToString('o'))`r`n", [Text.UTF8Encoding]::new($false))
}

function Get-IsolatedRuntimeProcesses {
    param([Parameter(Mandatory)]$Isolation, [switch]$AllowFallback)
    $ownedRoot = [IO.Path]::GetFullPath($Isolation.Root).TrimEnd('\') + '\'
    $helpers = @('FBE', 'FBEConvertCLI', 'cl', 'link')
    $helperImages = @($helpers | ForEach-Object { "$_.exe" })
    # Failure to enumerate processes must never be interpreted as an empty list.
    try {
        $rows = @(Get-CimInstance Win32_Process -ErrorAction Stop)
        $parents = @{}
        if ($Isolation.PSObject.Properties['LaunchedProcesses']) {
            foreach ($launched in $Isolation.LaunchedProcesses) { $parents[[int]$launched.ProcessId] += @($launched) }
        }
        foreach ($row in $rows) {
            $startTicks = if ($row.CreationDate) { $row.CreationDate.ToUniversalTime().Ticks }
            $child = $false
            foreach ($parent in $parents[[int]$row.ParentProcessId]) {
                if ($startTicks -and $startTicks -ge $parent.StartTicks -and (-not $parent.ExitTicks -or $startTicks -le $parent.ExitTicks)) {
                    $child = $true
                    break
                }
            }
            $ownsImage = $row.ExecutablePath -and $row.ExecutablePath.StartsWith($ownedRoot, [StringComparison]::OrdinalIgnoreCase)
            $possibleHelper = $row.Name -in $helperImages -and ((-not $row.ExecutablePath -and -not $row.CommandLine) -or
                ($row.CommandLine -and $row.CommandLine.IndexOf($ownedRoot, [StringComparison]::OrdinalIgnoreCase) -ge 0))
            if ($ownsImage -or $possibleHelper -or $child) {
                [pscustomobject]@{
                    ProcessId = $row.ProcessId; Name = $row.Name; ExecutablePath = $row.ExecutablePath
                    StartTicks = $startTicks; ParentProcessId = $row.ParentProcessId; CommandLine = $row.CommandLine
                    CheckExternalImage = !$child -and $row.Name -ieq 'FBE.exe' -and !$row.ExecutablePath -and !$row.CommandLine
                }
            }
        }
    } catch {
        if (-not $AllowFallback) { throw }
        # No command lines are available here. An external helper may use
        # this runtime, so retain it if ownership cannot be established.
        if ($Isolation.PSObject.Properties['LaunchedProcesses'] -and $Isolation.LaunchedProcesses.Count) {
            throw "Cannot verify descendants of launched processes without CIM: $($_.Exception.Message)"
        }
        $names = @{}; foreach ($name in $helpers) { $names[$name] = $true }
        foreach ($file in @(Get-ChildItem -LiteralPath $Isolation.Root -File -Filter '*.exe' -Recurse -Force -ErrorAction Stop)) { $names[$file.BaseName] = $true }
        $found = @()
        foreach ($process in @(Get-Process -ErrorAction Stop | Where-Object { $names.ContainsKey($_.ProcessName) })) {
            try {
                if ($process.HasExited) { continue }
                $path = Get-IsolatedProcessImagePath $process
                if (-not $path) { throw 'Executable path unavailable' }
                $ticks = $process.StartTime.ToUniversalTime().Ticks
                if ($path.StartsWith($ownedRoot, [StringComparison]::OrdinalIgnoreCase) -or $process.ProcessName -in $helpers) {
                    $found += [pscustomobject]@{
                        ProcessId = $process.Id; Name = $process.ProcessName; ExecutablePath = $path
                        StartTicks = $ticks; ParentProcessId = $null; CommandLine = $null
                    }
                }
            } catch {
                $process.Refresh()
                if (-not $process.HasExited) { throw }
            } finally { $process.Dispose() }
        }
        return $found
    }
}

function Write-IsolatedProcessObservation {
    param($Isolation, $Snapshot, [string]$Before, [string]$After, [string]$Detail)
    $stagePath = Join-Path $Isolation.Root 'test-stage.txt'
    $stage = if (Test-Path -LiteralPath $stagePath) { [IO.File]::ReadAllText($stagePath).Trim() }
    $record = [ordered]@{
        utc = [DateTime]::UtcNow.ToString('o'); runtime = $Isolation.Root; stage = $stage
        process = $Snapshot; before = $Before; after = $After; detail = $Detail
        created_utc = if ($Snapshot -and $Snapshot.StartTicks) { [DateTime]::new($Snapshot.StartTicks, [DateTimeKind]::Utc).ToString('o') }
    }
    $line = $record | ConvertTo-Json -Compress -Depth 4
    [IO.File]::AppendAllText((Join-Path $Isolation.Root 'process-lifecycle.log'), $line + "`r`n")
}

function Get-LaunchedRuntimeProcess {
    param($Isolation, [Diagnostics.Process]$Process, [string]$Exe, [string]$Arguments)
    $null = $Process.Handle
    $identity = [pscustomobject]@{
        ProcessId = $Process.Id; Name = [IO.Path]::GetFileName($Exe); ExecutablePath = $Exe
        StartTicks = $Process.StartTime.ToUniversalTime().Ticks; ExitTicks = $null; ParentProcessId = $PID
        CommandLine = '"' + $Exe + '" ' + $Arguments
    }
    $Isolation.LaunchedProcesses.Add($identity)
    return $identity
}

function Close-LaunchedRuntimeProcess {
    param($Isolation, [Diagnostics.Process]$Process, $Identity, [string]$State, [string]$LastPhase)
    if (-not $Process) { return }
    try {
        if ($Identity) {
            if ($Process.WaitForExit(0)) {
                $Identity.ExitTicks = $Process.ExitTime.ToUniversalTime().Ticks
                if ($State -eq 'unverified') { $State = "exited:$($Process.ExitCode)" }
            } else { $State = 'still-running' }
            Write-IsolatedProcessObservation $Isolation $Identity 'launched' $State $LastPhase
        }
    } finally { $Process.Dispose() }
}

function Stop-IsolatedRuntimeProcess {
    param([Diagnostics.Process]$Process)
    # Keep the Windows process object alive through verification and termination.
    # PID lookup by a separate command could act on a replacement process.
    $null = $Process.Handle
    if ($Process.WaitForExit(0)) { return $false }
    try { $Process.Kill() }
    catch {
        if ($Process.WaitForExit(0)) { return $false }
        throw
    }
    if (-not $Process.WaitForExit(10000)) { throw "Could not stop isolated process $($Process.Id)." }
    return $true
}

function Get-IsolatedProcessImagePath {
    param([Diagnostics.Process]$Process)
    if (-not ('FbeIsolatedImagePath' -as [type])) {
        Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
using System.Text;

public static class FbeIsolatedImagePath {
    [DllImport("kernel32.dll")] static extern IntPtr OpenProcess(uint access, bool inherit, int pid);
    [DllImport("kernel32.dll", CharSet=CharSet.Unicode)] static extern bool QueryFullProcessImageNameW(
        IntPtr process, uint flags, StringBuilder name, ref uint length);
    [DllImport("kernel32.dll")] static extern bool CloseHandle(IntPtr handle);

    public static string Read(int pid) {
        const uint processQueryLimitedInformation = 0x1000;
        IntPtr process = OpenProcess(processQueryLimitedInformation, false, pid);
        if (process == IntPtr.Zero) return null;
        try {
            var name = new StringBuilder(32768);
            uint length = (uint) name.Capacity;
            return QueryFullProcessImageNameW(process, 0, name, ref length) ? name.ToString() : null;
        } finally { CloseHandle(process); }
    }
}
'@
    }
    [FbeIsolatedImagePath]::Read($Process.Id)
}

function Confirm-IsolatedRuntimeProcess {
    param($Isolation, $Snapshot, [switch]$VerifyOnly)
    $process = $null
    $before = 'snapshot-only'
    $after = 'unverified'
    $detail = ''
    try {
        try { $process = [Diagnostics.Process]::GetProcessById($Snapshot.ProcessId) }
        catch [ArgumentException] { $after = 'gone'; return }

        try {
            $null = $process.Handle
            if ($process.WaitForExit(0)) { $after = 'exited'; return }
            $before = 'running'
            $checkExternalImage = $Snapshot.PSObject.Properties['CheckExternalImage'] -and $Snapshot.CheckExternalImage
            $path = Get-IsolatedProcessImagePath $process
            $ticks = $process.StartTime.ToUniversalTime().Ticks
            $detail = "live_path=$path; live_start_ticks=$ticks"
            $ownedRoot = [IO.Path]::GetFullPath($Isolation.Root).TrimEnd('\') + '\'
            # Win32_Process.CreationDate has microsecond precision (10 DateTime ticks).
            $sameProcess = $Snapshot.StartTicks -and [Math]::Abs($ticks - $Snapshot.StartTicks) -lt 10
            if ($checkExternalImage -and $sameProcess -and $path -and
                !$path.StartsWith($ownedRoot, [StringComparison]::OrdinalIgnoreCase)) {
                $after = 'external-image'; return
            }
            if (-not $sameProcess -or
                -not $path -or $path -ine $Snapshot.ExecutablePath -or
                -not $path.StartsWith($ownedRoot, [StringComparison]::OrdinalIgnoreCase)) {
                throw "Cannot verify isolated process $($Snapshot.ProcessId); runtime retained."
            }
        } catch {
            # The process can exit while opening the handle or reading its image path.
            $exited = $false
            try { $exited = $process.WaitForExit(0) } catch { }
            if ($exited) { $after = 'exited'; return }
            throw
        }
        if ($VerifyOnly) {
            if ($process.WaitForExit(0)) { $after = 'exited'; return }
            throw "An isolated process is still running: $($Snapshot.ProcessId); runtime retained."
        }
        if (Stop-IsolatedRuntimeProcess $process) {
            $after = 'terminated'
            return $Snapshot.ProcessId
        }
        $after = 'exited'
    } catch {
        $detail = "$detail $($_.Exception.Message)"
        throw
    } finally {
        if ($process) { $process.Dispose() }
        Write-IsolatedProcessObservation $Isolation $Snapshot $before $after $detail
    }
}

function Get-IsolatedRuntimeDiagnostics {
    param([Parameter(Mandatory)]$Isolation, [string]$Report)
    $reportExists = $Report -and (Test-Path -LiteralPath $Report)
    $reportSize = if ($reportExists) { (Get-Item -LiteralPath $Report).Length } else { 0 }
    $recovery = Join-Path $Isolation.DataPath 'Recovery'
    $recoveryFiles = if (Test-Path -LiteralPath $recovery) { (Get-ChildItem -LiteralPath $recovery -File -Recurse | ForEach-Object { "$($_.FullName) ($($_.Length) bytes, $($_.LastWriteTimeUtc.ToString('o')))" }) -join '; ' } else { '<missing>' }
    # Report progress from the known isolation-specific probes without treating
    # partial output as success. The bounded process deadline still fails closed.
    $progressPath = if ($Report) { $Report + '.stage.txt' } else { $null }
    $progress = if ($progressPath -and (Test-Path -LiteralPath $progressPath)) {
        (Get-Content -LiteralPath $progressPath -Tail 8 -ErrorAction SilentlyContinue) -join '; '
    } else { '<missing>' }
    return "report_path=$Report; report_exists=$reportExists; report_size=$reportSize; recovery=$recovery; recovery_files=$recoveryFiles; stage=$($Isolation.StagePath); progress=$progress"
}

function Wait-IsolatedFbeProcess {
    param([Parameter(Mandatory)][Diagnostics.Process]$Process, [Parameter(Mandatory)]$Isolation, [Parameter(Mandatory)][string]$Scenario, [Parameter(Mandatory)][string]$Report, [ValidateRange(1, 600)][int]$TimeoutSeconds)
    $null = $Process.Handle
    if (-not $Process.WaitForExit($TimeoutSeconds * 1000)) {
        $processId = $Process.Id
        $commandLine = '<unavailable>'
        try {
            $observed = Get-CimInstance Win32_Process -Filter "ProcessId=$processId" -ErrorAction Stop
            if ($observed -and $observed.CommandLine) { $commandLine = [string]$observed.CommandLine }
        } catch { }
        $null = Stop-IsolatedRuntimeProcess $Process
        throw "FBE runtime scenario '$Scenario' timed out after $TimeoutSeconds seconds. PID=$processId; command_line=$commandLine; $(Get-IsolatedRuntimeDiagnostics $Isolation $Report)"
    }
    $Process.Refresh()
    if (-not $Process.HasExited) { throw "FBE runtime scenario '$Scenario': child process status unavailable. PID=$($Process.Id)" }
    $exitCode = $Process.ExitCode
    if ($null -eq $exitCode) { throw "FBE runtime scenario '$Scenario': child process exit code unavailable. PID=$($Process.Id)" }
    return $exitCode
}

function Complete-IsolatedFbeRuntime {
    param([Parameter(Mandatory)]$Isolation, [Parameter(Mandatory)][bool]$Passed, [switch]$KeepArtifacts, [switch]$PreserveContents, [hashtable]$CleanupTally)
    $tempRoot = Get-IsolatedFbeRoot
    $root = [IO.Path]::GetFullPath($Isolation.Root).TrimEnd('\')
    if ((Split-Path -Parent $root) -ine $tempRoot -or (Split-Path -Leaf $root) -notmatch '^fr-(?:[0-9a-f]{16}|[0-9a-f]{32})$') {
        throw "Refusing to clean an invalid disposable runtime path: $root"
    }
    if ((Get-Item -LiteralPath $root -Force -ErrorAction Stop).Attributes -band [IO.FileAttributes]::ReparsePoint) {
        throw "Refusing to clean a linked runtime root: $root"
    }
    foreach ($entry in Get-FbeArtifactTree $root) {
        if ($entry.Name -eq '.git') { throw "Refusing to clean a runtime containing Git metadata: $root" }
    }
    $marker = Join-Path $root '.fbe-runtime-owner.json'
    if (-not (Test-Path -LiteralPath $marker -PathType Leaf)) { throw "Refusing to clean an unowned runtime: $root" }
    $ownerText = Get-Content -LiteralPath $marker -Raw -ErrorAction Stop
    $owner = $ownerText | ConvertFrom-Json -ErrorAction Stop
    if ($owner.version -ne 1 -or $owner.pid -le 0 -or $owner.startTicks -le 0 -or $owner.dataName -notmatch '^[^\\/:*?"<>|]+-[0-9a-f]{32}$') {
        throw "Refusing to clean a runtime with an invalid owner marker: $root"
    }
    if ($owner.pid -ne $PID) {
        $ownerProcess = Get-Process -Id $owner.pid -ErrorAction SilentlyContinue
        if ($ownerProcess) {
            try { $sameOwner = $ownerProcess.StartTime.ToUniversalTime().Ticks -eq [long]$owner.startTicks }
            catch { throw "Cannot verify runtime owner; retained: $root" }
            if ($sameOwner) { throw "Runtime owner is still running; retained: $root" }
        }
    }
    # The marker and (for abandoned runtimes) owner lifetime were verified above.
    $terminated = [Collections.Generic.List[int]]::new()
    $processFailures = [Collections.Generic.List[string]]::new()
    try {
        $candidates = @(Get-IsolatedRuntimeProcesses $Isolation -AllowFallback)
        foreach ($candidate in $candidates) {
            try {
                $stoppedId = Confirm-IsolatedRuntimeProcess $Isolation $candidate
                if ($stoppedId) { $terminated.Add($stoppedId) }
            } catch { $processFailures.Add($_.Exception.Message) }
        }
        if ($candidates.Count) {
            foreach ($candidate in @(Get-IsolatedRuntimeProcesses $Isolation -AllowFallback)) {
                try { Confirm-IsolatedRuntimeProcess $Isolation $candidate -VerifyOnly }
                catch { $processFailures.Add($_.Exception.Message) }
            }
        }
    } catch {
        $processFailures.Add($_.Exception.Message)
        Write-IsolatedProcessObservation $Isolation $null 'enumerating' 'unverified' $_.Exception.Message
    }
    if ($terminated.Count -or $processFailures.Count) { $Passed = $false }
    # The installed-mode test hive is named from this validated runtime root.
    # Delete only this runtime's subtree, including after an interrupted owner.
    $testRegistryPath = 'Software\FBE-Next-Test-Runtimes\' + (Split-Path -Leaf $root)
    if (-not $processFailures.Count) { [Microsoft.Win32.Registry]::CurrentUser.DeleteSubKeyTree($testRegistryPath, $false) }
    # KeepArtifacts requests bounded evidence, never the full temporary runtime.
    if (-not $Passed -or $KeepArtifacts) {
        $policy = Get-FbeArtifactPolicy
        $managedEvidence = !$env:FBE_RUNTIME_FAILURE_ARTIFACTS -and $env:GITHUB_ACTIONS -ne 'true'
        $artifactRoot = if ($managedEvidence) { $policy.Paths.Diagnostics }
            elseif ($env:FBE_RUNTIME_FAILURE_ARTIFACTS) { $env:FBE_RUNTIME_FAILURE_ARTIFACTS }
            else { Join-Path $PSScriptRoot '..\..\out\tests\runtime-failure' }
        $destination = Join-Path $artifactRoot ([IO.Path]::GetFileName($root))
        if ([IO.Path]::GetFullPath($destination).StartsWith($root + '\', [StringComparison]::OrdinalIgnoreCase)) { throw "Runtime diagnostics destination is inside the runtime: $destination" }
        $budgetLock = [Threading.Mutex]::new($false, 'Local\FbeRuntimeEvidenceBudget')
        $budgetAcquired = $false
        try {
        try { $budgetAcquired = $budgetLock.WaitOne([TimeSpan]::FromSeconds(30)) }
        catch [Threading.AbandonedMutexException] { $budgetAcquired = $true }
        if (-not $budgetAcquired) { throw "Evidence budget is busy; runtime retained: $root" }
        if ($managedEvidence) { Limit-FbeRuntimeDiagnostics $policy -ReserveBytes 20MB }
        New-Item -ItemType Directory -Path $artifactRoot -Force -ErrorAction Stop | Out-Null
        [long]$existingEvidence = 0
        foreach ($item in @(Get-ChildItem -LiteralPath $artifactRoot -File -Recurse -Force -ErrorAction Stop)) { $existingEvidence += $item.Length }
        try {
            if ($managedEvidence -and $existingEvidence + 20MB -gt $policy.Limits.DiagnosticBytes) { throw 'Evidence budget is full.' }
            Assert-IsolatedFbeEvidenceBudget -ExistingBytes $existingEvidence
        }
        catch { throw "Evidence budget is full; runtime retained: $root" }
        New-Item -ItemType Directory -Path $destination -Force -ErrorAction Stop | Out-Null
        # Keep useful evidence bounded: test runtimes can contain an entire
        # release tree, generated books or crash dumps hundreds of MB in size.
        $maxFileBytes = 5MB; $maxTotalBytes = 20MB; $totalBytes = 0; $copied = 0; $skipped = 0
        $allowedExtensions = @('.txt', '.tsv', '.csv', '.log', '.stdout', '.stderr', '.json', '.xml', '.fb2', '.fbd', '.html', '.htm', '.css', '.js', '.xsl', '.epub', '.docx', '.zip', '.png', '.jpg', '.bmp', '.bin', '.dmp', '.sha256', '.md', '.ini')
        $candidates = @(Get-ChildItem -LiteralPath $root -File -Recurse -Force -ErrorAction Stop)
        $recovery = Join-Path $Isolation.DataPath 'Recovery'
        $diagnostics = Join-Path $Isolation.DataPath 'Diagnostics'
        $sourceRuntime = if ($null -ne $owner.PSObject.Properties['sourceRuntime']) { [string]$owner.sourceRuntime } else { '' }
        # The process log, crash dumps and book fixtures take priority. If one cannot be
        # preserved within the budget, retain the marked profile for recovery.
        $processLog = Join-Path $root 'process-lifecycle.log'
        foreach ($file in @($candidates | Sort-Object @{ Expression = { if ($_.FullName -eq $processLog -or $_.Extension -in @('.dmp', '.fb2', '.fbd', '.epub', '.zip')) { 0 } elseif ($_.Extension -in @('.txt', '.log', '.stdout', '.stderr', '.tsv', '.csv', '.json', '.sha256')) { 1 } else { 2 } } })) {
            if ($file.Name -eq '.fbe-runtime-owner.json') { continue }
            $required = $file.FullName -eq $processLog -or $file.Extension -in @('.dmp', '.fb2', '.fbd', '.epub', '.zip')
            if (($file.Attributes -band [IO.FileAttributes]::ReparsePoint) -or $file.Extension.ToLowerInvariant() -notin $allowedExtensions) { $skipped++; continue }
            $relative = $file.FullName.Substring($root.Length).TrimStart('\')
            # PreserveContents keeps the relative evidence layout; it must not
            # disable deduplication against the immutable source runtime.
            if ($sourceRuntime) {
                $originals = @((Join-Path $sourceRuntime $relative))
                $cardsPrefix = $owner.dataName + '\Settings\ScriptCards\'
                if ($relative.StartsWith($cardsPrefix, [StringComparison]::OrdinalIgnoreCase)) {
                    $originals += Join-Path (Join-Path $sourceRuntime 'ScriptCards') $relative.Substring($cardsPrefix.Length)
                }
                $identical = $false
                foreach ($original in $originals) {
                    if ((Test-Path -LiteralPath $original -PathType Leaf) -and (Get-Item -LiteralPath $original).Length -eq $file.Length -and
                        (Get-FileHash -LiteralPath $original -Algorithm SHA256).Hash -eq (Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash) { $identical = $true; break }
                }
                if ($identical) { $skipped++; continue }
            }
            if ($required -and ($file.Length -gt $maxTotalBytes -or $totalBytes + $file.Length -gt $maxTotalBytes -or $copied -ge 500)) {
                $retained = [IO.IOException]::new("Required fixture or crash dump exceeds the evidence budget; runtime retained: $($file.FullName)")
                if (!$processFailures.Count -and !$terminated.Count) {
                    $retained.Data['FbeRetainedRuntime'] = $root
                    $retained.Data['FbeOversizedArtifact'] = $file.FullName
                }
                throw $retained
            }
            if ((-not $required -and $file.Length -gt $maxFileBytes) -or $totalBytes + $file.Length -gt $maxTotalBytes -or $copied -ge 500) { $skipped++; continue }
            if (-not $PreserveContents -and $file.FullName.StartsWith($recovery + '\', [StringComparison]::OrdinalIgnoreCase)) { $relative = 'Recovery\' + $file.FullName.Substring($recovery.Length).TrimStart('\') }
            if (-not $PreserveContents -and $file.FullName.StartsWith($diagnostics + '\', [StringComparison]::OrdinalIgnoreCase)) { $relative = 'Diagnostics\' + $file.FullName.Substring($diagnostics.Length).TrimStart('\') }
            $target = Join-Path $destination $relative
            New-Item -ItemType Directory -Path (Split-Path -Parent $target) -Force -ErrorAction Stop | Out-Null
            if ((Test-Path -LiteralPath $target -PathType Leaf) -and (Get-FileHash -LiteralPath $target -Algorithm SHA256).Hash -ne (Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash) { throw "Conflicting evidence destination; runtime retained: $target" }
            Copy-Item -LiteralPath $file.FullName -Destination $target -Force -ErrorAction Stop
            if ((Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash -ne (Get-FileHash -LiteralPath $target -Algorithm SHA256).Hash) { throw "Evidence copy verification failed; runtime retained: $($file.FullName)" }
            $totalBytes += $file.Length; $copied++
        }
        [IO.File]::WriteAllText((Join-Path $destination 'artifact-summary.txt'), "copied=$copied`r`nskipped=$skipped`r`nbytes=$totalBytes`r`nmax_file_bytes=$maxFileBytes`r`nmax_total_bytes=$maxTotalBytes`r`n", [Text.UTF8Encoding]::new($false))
        if ($Passed) { Write-Host "Runtime artifacts: $destination" }
        else { Write-Host "Runtime failure artifacts: $destination" }
        } finally {
            if ($budgetAcquired) { $budgetLock.ReleaseMutex() }
            $budgetLock.Dispose()
        }
    }
    if ($processFailures.Count) { throw "Could not verify disposable runtime process cleanup: $($processFailures -join ' ') Runtime retained: $root" }
    # A locked payload file can make recursive cleanup partial. Leave the
    # validated owner marker available so the caller can retry safely.
    $cleanupEntries = @(Get-FbeArtifactTree $root | Where-Object FullName -NE $marker)
    Remove-FbeArtifactTreeItems $cleanupEntries $CleanupTally
    Remove-Item -LiteralPath $marker -Force -ErrorAction Stop
    try {
        [IO.Directory]::Delete($root)
    } catch {
        $remaining = Get-Item -LiteralPath $root -Force -ErrorAction SilentlyContinue
        if ($remaining -and $remaining.PSIsContainer -and
            -not ($remaining.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
            $bytes = [Text.Encoding]::UTF8.GetBytes($ownerText)
            $file = [IO.File]::Open($marker, [IO.FileMode]::CreateNew, [IO.FileAccess]::Write)
            try { $file.Write($bytes, 0, $bytes.Length) }
            finally { $file.Dispose() }
        }
        throw
    }
    if ($terminated.Count) { throw "Disposable runtime leaked process(es): $($terminated -join ', ')." }
}
