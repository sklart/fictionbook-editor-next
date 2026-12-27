[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$FbeExe,
    [string]$CandidateExe,
    [Parameter(Mandatory)][string]$CorpusDirectory,
    [Parameter(Mandatory)][string]$OutputDirectory,
    [ValidateSet('open','transition','workload')][string]$Scenario = 'transition',
    [string[]]$Fixture = @('text-1mib','text-5mib','text-10mib','text-25mib','text-50mib','text-100mib'),
    [ValidateSet('none','square','small-square','circle')][string]$NbspMarker = 'none',
    [switch]$FastMode,
    [switch]$CompareFastModes,
    [switch]$TrackWorkloadUi,
    [switch]$TraceWorkloadPhases,
    [switch]$CompareRecoveryModes,
    [switch]$RecoveryOnly,
    [switch]$RoundtripOnly,
    [switch]$AcceptanceRoundtrip,
    [switch]$CompareSaveValidationModes,
    [switch]$SourceTransitionsOnly,
    [switch]$SearchSnapshotOnly,
    [switch]$PasteOnly,
    [switch]$ComparePasteCaretModes,
    [switch]$CompareSourceBlockModes,
    [switch]$CompareNormalizationModes,
    [switch]$VerifyNormalizationRollback,
    [string]$TracyCliDirectory,
    [switch]$HiddenDesktop,
    [ValidateRange(0,30)][int]$Repeats = 5,
    [ValidateRange(0,120000)][int]$ReadySettleMs = 0,
    [ValidateRange(1,1800)][int]$TimeoutSeconds = 600
)

$ErrorActionPreference = 'Stop'
# Zero measured repeats is a single diagnostic process, not a benchmark sample.
if ($Repeats -eq 0 -and (($Scenario -ne 'open' -and !$AcceptanceRoundtrip) -or $CandidateExe -or $CompareFastModes)) {
    throw 'Repeats=0 requires one executable and the open or AcceptanceRoundtrip scenario'
}
if ($TrackWorkloadUi -and $Scenario -ne 'workload') { throw 'TrackWorkloadUi requires the workload scenario' }
if ($TraceWorkloadPhases -and $Scenario -ne 'workload') { throw 'TraceWorkloadPhases requires the workload scenario' }
if ($CompareRecoveryModes -and ($Scenario -ne 'workload' -or $CandidateExe)) {
    throw 'CompareRecoveryModes requires the workload scenario and one executable'
}
if ($RecoveryOnly -and (!$CompareRecoveryModes -or $TrackWorkloadUi -or $PasteOnly -or
    $RoundtripOnly -or $SourceTransitionsOnly -or $SearchSnapshotOnly)) {
    throw 'RecoveryOnly requires CompareRecoveryModes with no other workload subset or integrated UI tracking'
}
if ($RoundtripOnly -and ($Scenario -ne 'workload' -or $CompareRecoveryModes)) {
    throw 'RoundtripOnly requires the workload scenario with the standard save path'
}
if ($AcceptanceRoundtrip -and ($Scenario -ne 'workload' -or $RoundtripOnly -or
    $SourceTransitionsOnly -or $SearchSnapshotOnly -or $PasteOnly -or $CompareRecoveryModes)) {
    throw 'AcceptanceRoundtrip requires the workload scenario with no other workload subset'
}
if ($SourceTransitionsOnly -and ($Scenario -ne 'workload' -or $RoundtripOnly -or $CompareRecoveryModes)) {
    throw 'SourceTransitionsOnly requires the workload scenario with no other workload subset'
}
if ($SearchSnapshotOnly -and ($Scenario -ne 'workload' -or $RoundtripOnly -or $SourceTransitionsOnly -or $CompareRecoveryModes)) {
    throw 'SearchSnapshotOnly requires the workload scenario with no other workload subset'
}
if ($PasteOnly -and ($Scenario -ne 'workload' -or $RoundtripOnly -or $SourceTransitionsOnly -or
    $SearchSnapshotOnly -or $CompareRecoveryModes -or $TrackWorkloadUi)) {
    throw 'PasteOnly requires the workload scenario with no other workload subset or integrated UI tracking'
}
if ($ComparePasteCaretModes -and (!$PasteOnly -or !$TraceWorkloadPhases -or $CandidateExe -or $CompareFastModes)) {
    throw 'ComparePasteCaretModes requires a traced PasteOnly run on one executable'
}
if ($CompareSourceBlockModes -and (!$SourceTransitionsOnly -or $CandidateExe)) {
    throw 'CompareSourceBlockModes requires SourceTransitionsOnly and one executable'
}
if ($CompareFastModes -and ($FastMode -or $CandidateExe -or $CompareRecoveryModes -or
    $CompareNormalizationModes -or $CompareSourceBlockModes -or $CompareSaveValidationModes)) {
    throw 'CompareFastModes requires one executable and no other mode comparison'
}
if ($CompareSaveValidationModes -and (!$RoundtripOnly -or $CandidateExe -or $CompareNormalizationModes)) {
    throw 'CompareSaveValidationModes requires RoundtripOnly and one executable'
}
if ($CompareNormalizationModes -and (!$RoundtripOnly -or $CandidateExe)) {
    throw 'CompareNormalizationModes requires RoundtripOnly and one executable'
}
if ($VerifyNormalizationRollback -and !$CompareNormalizationModes) {
    throw 'VerifyNormalizationRollback requires CompareNormalizationModes'
}
. (Join-Path $PSScriptRoot '../tests/RuntimeTestIsolation.ps1')
. (Join-Path $PSScriptRoot '../build/PeBinaryMetrics.ps1')
if ($TracyCliDirectory) {
    if ($CandidateExe) { throw 'Capture one diagnostic executable at a time.' }
    $TracyCliDirectory = (Resolve-Path -LiteralPath $TracyCliDirectory).Path
    . (Join-Path $PSScriptRoot '../quality/TracyCapture.ps1')
}
if (($HiddenDesktop -or $TracyCliDirectory) -and -not ('FbeHiddenWindowsDesktop' -as [type])) {
    Add-Type -Path (Join-Path $PSScriptRoot '../tests/HiddenWindowsDesktop.cs')
}
$builds = [ordered]@{ baseline = (Resolve-Path -LiteralPath $FbeExe).Path }
if ($CandidateExe) { $builds.optimized = (Resolve-Path -LiteralPath $CandidateExe).Path }
if ($CompareRecoveryModes -or $CompareNormalizationModes -or $CompareSourceBlockModes -or $CompareFastModes -or $CompareSaveValidationModes -or $ComparePasteCaretModes) {
    $builds.optimized = $builds.baseline
}
$corpus = (Resolve-Path -LiteralPath $CorpusDirectory).Path
$output = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputDirectory)
New-Item -ItemType Directory -Path $output | Out-Null
$manifest = @(Get-Content -Raw -LiteralPath (Join-Path $corpus 'manifest.json') | ConvertFrom-Json)
$variables = @('FBE_NEXT_TEST_MODE','FBE_NEXT_TEST_SCENARIO','FBE_NEXT_TRACE',
    'FBE_NEXT_TEST_PERF_LEGACY','FBE_NEXT_TEST_PERF_AFFINITY','FBE_NEXT_TEST_PERF_KIND',
    'FBE_PHASE_D_INPUT','FBE_PHASE_D_OUTPUT','FBE_PHASE_D_RECOVERY_MODE','FBE_PHASE_D_ROUNDTRIP_ONLY',
    'FBE_NEXT_TEST_NORMALIZATION_SCOPES','FBE_PHASE_D_NORMALIZATION_ROLLBACK','FBE_PHASE_D_TRACE_PHASES',
    'FBE_PHASE_D_SOURCE_TRANSITIONS_ONLY','FBE_PHASE_D_SOURCE_BLOCKS',
    'FBE_PHASE_D_SEARCH_SNAPSHOT_ONLY','FBE_PHASE_D_SAVE_VALIDATION_FILE','FBE_PHASE_D_PASTE_ONLY',
    'FBE_PHASE_D_RECOVERY_ONLY','FBE_PHASE_D_REUSE_PASTE_CARET','FBE_PHASE_D_ACCEPTANCE_ROUNDTRIP')
$original = @{}
foreach ($name in $variables) { $original[$name] = [Environment]::GetEnvironmentVariable($name) }

$addressSpaceImageTypes = @{}
function Get-AddressSpaceSample($Process) {
    $path = $Process.MainModule.FileName
    if (!$path) { return }
    if (!$addressSpaceImageTypes.ContainsKey($path)) {
        $addressSpaceImageTypes[$path] = (Get-FbePeMetrics -Path $path).machine -eq '0x014c'
    }
    [FbeLargeTextWindow]::ScanAddressSpace($Process.Handle, $addressSpaceImageTypes[$path])
}

if (-not ('FbeLargeTextWindow' -as [type])) {
    Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
using System.Text;

public static class FbeLargeTextWindow {
    delegate bool EnumWindowsProc(IntPtr hwnd, IntPtr arg);
    [DllImport("user32.dll")] static extern bool EnumWindows(EnumWindowsProc callback, IntPtr arg);
    [DllImport("user32.dll")] static extern bool EnumDesktopWindows(IntPtr desktop, EnumWindowsProc callback, IntPtr arg);
    [DllImport("user32.dll")] static extern bool EnumChildWindows(IntPtr hwnd, EnumWindowsProc callback, IntPtr arg);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr hwnd, out uint pid);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern int GetClassName(IntPtr hwnd, StringBuilder name, int size);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern int GetWindowText(IntPtr hwnd, StringBuilder text, int size);
    [DllImport("user32.dll")] static extern IntPtr SendMessageTimeout(IntPtr hwnd, uint msg, IntPtr wparam, IntPtr lparam,
        uint flags, uint milliseconds, out UIntPtr result);
    [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr hwnd, uint msg, IntPtr wparam, IntPtr lparam);

    [StructLayout(LayoutKind.Sequential)] struct MemoryRegion {
        public IntPtr BaseAddress, AllocationBase;
        public uint AllocationProtect;
        public ushort PartitionId;
        public UIntPtr RegionSize;
        public uint State, Protect, Type;
    }
    [DllImport("kernel32.dll")] static extern UIntPtr VirtualQueryEx(IntPtr process, IntPtr address,
        out MemoryRegion region, UIntPtr size);

    [StructLayout(LayoutKind.Sequential)] struct SystemInfo {
        public ushort ProcessorArchitecture, Reserved;
        public uint PageSize;
        public IntPtr MinimumApplicationAddress, MaximumApplicationAddress;
        public UIntPtr ActiveProcessorMask;
        public uint NumberOfProcessors, ProcessorType, AllocationGranularity;
        public ushort ProcessorLevel, ProcessorRevision;
    }
    [DllImport("kernel32.dll")] static extern void GetNativeSystemInfo(out SystemInfo info);

    public static long[] ScanAddressSpace(IntPtr process, bool x86Image) {
        if (IntPtr.Size != 8) return null;
        // The PE header is authoritative for x86 on emulated hosts. The caller
        // selects the executable before starting the process.
        var size = new UIntPtr((uint)Marshal.SizeOf(typeof(MemoryRegion)));
        SystemInfo system;
        GetNativeSystemInfo(out system);
        long limit = x86Image
            ? 0x100000000L
            : system.MaximumApplicationAddress.ToInt64() + 1;
        long cursor = 0, free = 0, largestFree = 0;
        while (cursor < limit) {
            MemoryRegion region;
            if (VirtualQueryEx(process, new IntPtr(cursor), out region, size) == UIntPtr.Zero) return null;
            long next = Math.Min(limit, region.BaseAddress.ToInt64() + (long)region.RegionSize.ToUInt64());
            if (next <= cursor) return null;
            if (region.State == 0x10000) {
                long available = next - cursor;
                free += available;
                largestFree = Math.Max(largestFree, available);
            }
            cursor = next;
        }
        return new[] { free, largestFree };
    }

    public static IntPtr Find(uint pid, IntPtr desktop) {
        IntPtr result = IntPtr.Zero;
        EnumWindowsProc callback = delegate(IntPtr hwnd, IntPtr arg) {
            uint owner;
            GetWindowThreadProcessId(hwnd, out owner);
            if (pid != owner) return true;
            var name = new StringBuilder(64);
            GetClassName(hwnd, name, name.Capacity);
            if (name.ToString() != "FictionBookEditorFrame") return true;
            result = hwnd;
            return false;
        };
        if (desktop == IntPtr.Zero) EnumWindows(callback, IntPtr.Zero);
        else EnumDesktopWindows(desktop, callback, IntPtr.Zero);
        return result;
    }

    public static string FindSlowScriptPrompt(uint pid, IntPtr desktop) {
        string result = null;
        EnumWindowsProc callback = delegate(IntPtr hwnd, IntPtr arg) {
            uint owner;
            GetWindowThreadProcessId(hwnd, out owner);
            if (pid != owner) return true;
            var name = new StringBuilder(64);
            GetClassName(hwnd, name, name.Capacity);
            if (name.ToString() != "#32770") return true;
            EnumChildWindows(hwnd, delegate(IntPtr child, IntPtr childArg) {
                var text = new StringBuilder(512);
                GetWindowText(child, text, text.Capacity);
                string message = text.ToString().TrimStart();
                if (!message.StartsWith("Stop running this script?", StringComparison.OrdinalIgnoreCase) &&
                    !message.StartsWith("Остановить выполнение этого сценария?", StringComparison.OrdinalIgnoreCase))
                    return true;
                result = message;
                return false;
            }, IntPtr.Zero);
            return result == null;
        };
        if (desktop == IntPtr.Zero) EnumWindows(callback, IntPtr.Zero);
        else EnumDesktopWindows(desktop, callback, IntPtr.Zero);
        return result;
    }

    public static bool Responds(IntPtr hwnd) {
        UIntPtr result;
        return SendMessageTimeout(hwnd, 0, IntPtr.Zero, IntPtr.Zero, 3, 150, out result) != IntPtr.Zero;
    }

    public static bool ObserveUiMessage(IntPtr hwnd) {
        UIntPtr result;
        return SendMessageTimeout(hwnd, 0, IntPtr.Zero, IntPtr.Zero, 0x21, 1000, out result) != IntPtr.Zero;
    }
}
'@
}

function Get-LargeTextTrace($Isolation) {
    Get-ChildItem -LiteralPath (Join-Path $Isolation.DataPath 'Diagnostics') -Filter 'fbe-trace-*.log' -File -ErrorAction SilentlyContinue |
        Sort-Object LastWriteTimeUtc | Select-Object -Last 1
}

function Save-LargeTextSlowScriptPrompt([int]$ProcessId, [string]$Report, [IntPtr]$DesktopHandle) {
    try {
        $prompt = [FbeLargeTextWindow]::FindSlowScriptPrompt($ProcessId, $DesktopHandle)
        if ($prompt) {
            [ordered]@{ kind = 'mshtml-slow-script-dialog'; pid = $ProcessId; message = $prompt } |
                ConvertTo-Json | Set-Content -LiteralPath (Join-Path (Split-Path -Parent $Report) 'slow-script-prompt.json') -Encoding UTF8
        }
    } catch {
        Write-Warning "Could not record an MSHTML warning for PID ${ProcessId}: $($_.Exception.Message)"
    }
}

function Assert-LargeTextLoadMemory($Process, $Trace, [string]$Report) {
    if (!$Trace) { return }
    $outOfMemory = Select-String -LiteralPath $Trace.FullName -Pattern 'code=J900;.*number=(-2146828281|-2147024882)' |
        Select-Object -First 1
    if ($outOfMemory) {
        if (!$Process.HasExited) {
            try {
                $Process.Refresh()
                $memory = [ordered]@{
                    privateBytes = $Process.PrivateMemorySize64
                    peakPrivateBytes = $Process.PeakPagedMemorySize64
                    workingSet = $Process.WorkingSet64
                    peakWorkingSet = $Process.PeakWorkingSet64
                    virtualBytes = $Process.VirtualMemorySize64
                }
                $space = Get-AddressSpaceSample $Process
                if ($space) {
                    $memory.freeAddressBytes = $space[0]
                    $memory.largestFreeRegionBytes = $space[1]
                }
                $memory | ConvertTo-Json | Set-Content -LiteralPath (Join-Path (Split-Path -Parent $Report) 'failure-memory.json')
            } catch { Write-Warning "Could not collect memory at failure: $($_.Exception.Message)" }
            $null = Stop-IsolatedRuntimeProcess $Process
        }
        throw "FBE ran out of memory while loading the document. $($outOfMemory.Line)"
    }
}

function Wait-LargeTextWorkload($Process, $Isolation, [string]$ScenarioName, [string]$Report, [ref]$ExitTimestamp, [IntPtr]$DesktopHandle) {
    $clock = [Diagnostics.Stopwatch]::StartNew()
    $checkTraceAt = 0.0
    $delay = if ($TrackWorkloadUi) { 33 } else { 500 }
    $latency = [Collections.Generic.List[object]]::new()
    try {
        while ($clock.Elapsed.TotalSeconds -lt $TimeoutSeconds -and !$Process.WaitForExit($delay)) {
            if ($clock.Elapsed.TotalMilliseconds -ge $checkTraceAt) {
                Assert-LargeTextLoadMemory $Process (Get-LargeTextTrace $Isolation) $Report
                $checkTraceAt = $clock.Elapsed.TotalMilliseconds + 500
            }
            if (!$TrackWorkloadUi) { continue }
            $frame = [FbeLargeTextWindow]::Find($Process.Id, $DesktopHandle)
            if ($frame -eq [IntPtr]::Zero) { continue }
            $started = [Diagnostics.Stopwatch]::GetTimestamp()
            $responded = [FbeLargeTextWindow]::ObserveUiMessage($frame)
            $ended = [Diagnostics.Stopwatch]::GetTimestamp()
            if (!$Process.HasExited) {
                $factor = 1000.0 / [Diagnostics.Stopwatch]::Frequency
                $invariant = [Globalization.CultureInfo]::InvariantCulture
                $latency.Add([pscustomobject]@{
                    qpc_ms = ($started * $factor).ToString('R', $invariant)
                    duration_ms = (($ended - $started) * $factor).ToString('R', $invariant)
                    responded = $responded
                })
            }
        }
        if ($Process.HasExited) {
            $ExitTimestamp.Value = [Diagnostics.Stopwatch]::GetTimestamp() * 1000.0 / [Diagnostics.Stopwatch]::Frequency
        }
        Assert-LargeTextLoadMemory $Process (Get-LargeTextTrace $Isolation) $Report
    } finally {
        if ($latency.Count) {
            $latency | Export-Csv -LiteralPath (Join-Path (Split-Path -Parent $Report) 'ui-latencies.tsv') -Delimiter "`t" -NoTypeInformation
        }
    }
    if (!$Process.HasExited) {
        Save-LargeTextSlowScriptPrompt $Process.Id $Report $desktopHandle
        $null = Stop-IsolatedRuntimeProcess $Process
        throw "FBE runtime scenario '$ScenarioName' timed out after $TimeoutSeconds seconds. $(Get-IsolatedRuntimeDiagnostics $Isolation $Report)"
    }
    $Process.ExitCode
}

function Measure-LargeTextOpen {
    param($Process, $Isolation, $LaunchClock, [string]$Report, [IntPtr]$DesktopHandle)
    while (!$Process.HasExited -and $LaunchClock.Elapsed.TotalSeconds -lt $TimeoutSeconds) {
        $log = Get-LargeTextTrace $Isolation
        Assert-LargeTextLoadMemory $Process $log $Report
        if ($log -and (Select-String -LiteralPath $log.FullName -SimpleMatch 'code=S230;' -Quiet)) {
            $frame = [FbeLargeTextWindow]::Find($Process.Id, $DesktopHandle)
            if ($frame -ne [IntPtr]::Zero -and [FbeLargeTextWindow]::Responds($frame)) {
                $readyAt = $LaunchClock.Elapsed.TotalMilliseconds
                $loadEvents = @(Select-String -LiteralPath $log.FullName -SimpleMatch 'code=D110;')
                if ($loadEvents.Count -ne 1 -or !(Select-String -LiteralPath $log.FullName -SimpleMatch 'code=D113;' -Quiet)) {
                    throw 'The command-line document did not complete its load'
                }
                $Process.Refresh()
                $result = [ordered]@{
                    open_to_first_response_ms = $readyAt
                    open_private_bytes = $Process.PrivateMemorySize64
                    open_peak_private_bytes = $Process.PeakPagedMemorySize64
                    open_working_set_bytes = $Process.WorkingSet64
                    open_peak_working_set_bytes = $Process.PeakWorkingSet64
                    open_virtual_bytes = $Process.VirtualMemorySize64
                }
                if ($ReadySettleMs) {
                    Start-Sleep -Milliseconds $ReadySettleMs
                    if ($Process.HasExited -or ![FbeLargeTextWindow]::Responds($frame)) {
                        throw 'The isolated editor ceased responding during the idle interval'
                    }
                    $Process.Refresh()
                    $result.open_stable_private_bytes = $Process.PrivateMemorySize64
                    $result.open_stable_working_set_bytes = $Process.WorkingSet64
                    $space = Get-AddressSpaceSample $Process
                    if ($space) {
                        $result.open_stable_free_address_bytes = $space[0]
                        $result.open_stable_largest_free_region_bytes = $space[1]
                    }
                }
                $close = [Diagnostics.Stopwatch]::StartNew()
                if (![FbeLargeTextWindow]::PostMessage($frame, 0x10, [IntPtr]::Zero, [IntPtr]::Zero)) {
                    throw 'Could not close the isolated editor'
                }
                if (!$Process.WaitForExit($TimeoutSeconds * 1000)) { throw 'Isolated editor did not close' }
                $result.close_ms = $close.Elapsed.TotalMilliseconds
                $result | ConvertTo-Json | Set-Content -LiteralPath $Report
                return
            }
        }
        Start-Sleep -Milliseconds 30
    }
    throw 'Isolated editor failed to reach a responsive frame during startup'
}

$hashes = [ordered]@{}
foreach ($build in $builds.Keys) {
    $runtime = Split-Path -Parent $builds[$build]
    $hashes[$build] = [ordered]@{}
    foreach ($name in @('main.js','main.css','main_fast.css','fb2.xsl','Scintilla.dll','Lexilla.dll','FictionBook.xsd')) {
        $hashes[$build][$name] = (Get-FileHash -LiteralPath (Join-Path $runtime $name)).Hash
    }
    $statistics = @(Get-ChildItem -LiteralPath (Join-Path $runtime 'Scripts') -Filter '10_*' -Directory -ErrorAction SilentlyContinue |
        ForEach-Object { Get-ChildItem -LiteralPath $_.FullName -Filter '07_*.js' -File })
    if ($statistics.Count -eq 1) {
        $hashes[$build]['general-statistics.js'] = (Get-FileHash -LiteralPath $statistics[0].FullName).Hash
    }
    $hashes[$build]['FBE.exe'] = (Get-FileHash -LiteralPath $builds[$build]).Hash
}
$nativeDependencies = [ordered]@{}
foreach ($build in $builds.Keys) {
    $machine = (Get-FbePeMetrics -Path $builds[$build]).machine
    $runtime = Split-Path -Parent $builds[$build]
    $versions = [ordered]@{}
    foreach ($name in 'Scintilla.dll','Lexilla.dll') {
        $path = Join-Path $runtime $name
        if ((Get-FbePeMetrics -Path $path).machine -ne $machine) { throw "Wrong machine for $build/$name" }
        $version = [Diagnostics.FileVersionInfo]::GetVersionInfo($path).FileVersion
        if ([string]::IsNullOrWhiteSpace($version)) { throw "Missing file version for $build/$name" }
        $versions[$name] = $version
    }
    $nativeDependencies[$build] = [ordered]@{machine=$machine; versions=$versions}
}
if ($CandidateExe) {
    foreach ($name in 'fb2.xsl','FictionBook.xsd') {
        if ($hashes.baseline[$name] -eq $hashes.optimized[$name]) { continue }
        # XML parsers normalize line endings before interpreting the stylesheet or schema.
        $baselineText = [IO.File]::ReadAllText((Join-Path (Split-Path -Parent $builds.baseline) $name)).Replace("`r`n", "`n")
        $candidateText = [IO.File]::ReadAllText((Join-Path (Split-Path -Parent $builds.optimized) $name)).Replace("`r`n", "`n")
        if (![string]::Equals($baselineText, $candidateText, [StringComparison]::Ordinal)) {
            throw "Different dependency: $name"
        }
    }
    foreach ($name in 'Scintilla.dll','Lexilla.dll') {
        if ($nativeDependencies.baseline.machine -eq $nativeDependencies.optimized.machine) {
            if ($hashes.baseline[$name] -ne $hashes.optimized[$name]) { throw "Different dependency: $name" }
        } elseif ($nativeDependencies.baseline.versions[$name] -ne $nativeDependencies.optimized.versions[$name]) {
            throw "Different dependency version: $name"
        }
    }
}
[ordered]@{
    cpu = @((Get-CimInstance Win32_Processor).Name)
    logicalCpus = [Environment]::ProcessorCount
    os = [Environment]::OSVersion.VersionString
    powerPlan = (powercfg /getactivescheme | Out-String).Trim()
    runtimeSha256 = $hashes
    nativeDependencies = $nativeDependencies
    repeats = $Repeats
    warmups = 1
    transitionRepeatsPerProcess = 5
    transitionKind = 'caret'
    scenario = $Scenario
    fixtures = @($Fixture)
    fastMode = [bool]$FastMode
    compareFastModes = [bool]$CompareFastModes
    trackWorkloadUi = [bool]$TrackWorkloadUi
    acceptanceRoundtrip = [bool]$AcceptanceRoundtrip
    hiddenDesktop = [bool]($HiddenDesktop -or $TracyCliDirectory)
    traceWorkloadPhases = [bool]$TraceWorkloadPhases
    compareRecoveryModes = [bool]$CompareRecoveryModes
    recoveryOnly = [bool]$RecoveryOnly
    roundtripOnly = [bool]$RoundtripOnly
    compareSaveValidationModes = [bool]$CompareSaveValidationModes
    sourceTransitionsOnly = [bool]$SourceTransitionsOnly
    sourceEdit = if ($Scenario -eq 'workload' -and !$RoundtripOnly -and !$SearchSnapshotOnly -and !$PasteOnly -and !$RecoveryOnly) { 'paragraph-prefix-v2' } else { $null }
    treeBranchEdit = ($Scenario -eq 'workload' -and !$AcceptanceRoundtrip -and !$RoundtripOnly -and !$SourceTransitionsOnly -and !$SearchSnapshotOnly -and !$PasteOnly -and !$RecoveryOnly)
    largePasteLines = if ($Scenario -eq 'workload' -and !$AcceptanceRoundtrip -and !$RoundtripOnly -and !$SourceTransitionsOnly -and !$SearchSnapshotOnly -and !$RecoveryOnly) { 2048 } else { 0 }
    searchSnapshotOnly = [bool]$SearchSnapshotOnly
    pasteOnly = [bool]$PasteOnly
    compareSourceBlockModes = [bool]$CompareSourceBlockModes
    comparePasteCaretModes = [bool]$ComparePasteCaretModes
    compareNormalizationModes = [bool]$CompareNormalizationModes
    verifyNormalizationRollback = [bool]$VerifyNormalizationRollback
    readySettleMs = $ReadySettleMs
    traceEnabled = $true
    timeoutSeconds = $TimeoutSeconds
} | ConvertTo-Json -Depth 3 | Set-Content -LiteralPath (Join-Path $output 'environment.json')

try {
    $env:FBE_NEXT_TEST_MODE = '1'
    $env:FBE_NEXT_TEST_SCENARIO = switch ($Scenario) {
        'transition' { 'community-transition-performance' }
        'workload' { 'large-text-workload' }
        'open' { $null }
    }
    $env:FBE_NEXT_TRACE = '1'
    $env:FBE_NEXT_TEST_PERF_LEGACY = '0'
    $env:FBE_NEXT_TEST_PERF_AFFINITY = '0'
    $env:FBE_NEXT_TEST_PERF_KIND = 'caret'

    # Preserve evidence and clean up abandoned profiles before the series.
    # Each repetition still owns and checks the lifetime of its own profile.
    if (!$TracyCliDirectory) { Remove-AbandonedIsolatedFbeRuntimes }
    foreach ($name in $Fixture) {
        $inputFile = Join-Path $corpus "$name.fb2"
        $entry = @($manifest | Where-Object file -EQ "$name.fb2")
        if ($entry.Count -ne 1 -or (Get-FileHash -LiteralPath $inputFile).Hash -ne $entry[0].sha256) {
            throw "Corpus checksum mismatch: $name"
        }
        $fixtureFolder = Join-Path $output $name
        New-Item -ItemType Directory -Path $fixtureFolder | Out-Null
        for ($repeat = 0; $repeat -le $Repeats; ++$repeat) {
          $order = @($builds.Keys)
          if ($repeat % 2 -eq 1) { [Array]::Reverse($order) }
          foreach ($build in $order) {
            $sample = Join-Path $fixtureFolder ("{0}-{1:D2}" -f $build, $repeat)
            New-Item -ItemType Directory -Path $sample | Out-Null
            $report = Join-Path $sample $(if ($Scenario -eq 'open') { 'open.json' } else { "$Scenario.tsv" })
            $iso = New-IsolatedFbeRuntime -FbeExe $builds[$build] -Name 'large-text' -AbandonedRuntimeSweepDone
            $passed = $false
            $process = $null
            $capture = $null
            $desktop = $null
            $desktopHandle = [IntPtr]::Zero
            $fast = $FastMode -or ($CompareFastModes -and $build -eq 'optimized')
            $status = [ordered]@{scenario=$Scenario; fixture=$name; sha256=$entry[0].sha256; build=$build; repeat=$repeat; warmup=($repeat -eq 0); status='FAIL'; fastMode=$fast; nbspMarker=$NbspMarker}
            try {
                $settingsPath = New-IsolatedFbeSettingsSeed -Isolation $iso -StartupScriptsDirectory (Join-Path $iso.Root 'empty-scripts')
                if ($fast -or $NbspMarker -ne 'none') {
                    [xml]$settings = [IO.File]::ReadAllText($settingsPath)
                    $profile = $settings.SelectSingleNode('/FBE/Settings')
                    if ($fast) {
                        $mode = $settings.CreateElement('FastMode')
                        $mode.InnerText = 'true'
                        $null = $profile.AppendChild($mode)
                    }
                    if ($NbspMarker -ne 'none') {
                        $markers = @{square=0x25A1; 'small-square'=0x25AB; circle=0x25E6}
                        $marker = $settings.CreateElement('NBSPChar')
                        $marker.InnerText = [char]$markers[$NbspMarker]
                        $null = $profile.AppendChild($marker)
                    }
                    $settings.Save($settingsPath)
                }
                $arguments = @('--portable')
                if ($Scenario -ne 'open') { $arguments += @('-b',('"{0}"' -f $report)) }
                if ($Scenario -ne 'workload') {
                    $arguments += ('"{0}"' -f $inputFile)
                } else {
                    $env:FBE_PHASE_D_INPUT = $inputFile
                    $env:FBE_PHASE_D_OUTPUT = $sample
                    $env:FBE_PHASE_D_TRACE_PHASES = if ($TraceWorkloadPhases) { '1' } else { $null }
                    $env:FBE_PHASE_D_ROUNDTRIP_ONLY = if ($RoundtripOnly) { '1' } else { $null }
                    $env:FBE_PHASE_D_SAVE_VALIDATION_FILE = if ($CompareSaveValidationModes) {
                        if ($build -eq 'optimized') { '1' } else { '0' }
                    } else { $null }
                    $env:FBE_PHASE_D_ACCEPTANCE_ROUNDTRIP = if ($AcceptanceRoundtrip) { '1' } else { $null }
                    $env:FBE_PHASE_D_SOURCE_TRANSITIONS_ONLY = if ($SourceTransitionsOnly) { '1' } else { $null }
                    $env:FBE_PHASE_D_SEARCH_SNAPSHOT_ONLY = if ($SearchSnapshotOnly) { '1' } else { $null }
                    $env:FBE_PHASE_D_PASTE_ONLY = if ($PasteOnly) { '1' } else { $null }
                    $env:FBE_PHASE_D_REUSE_PASTE_CARET = if ($ComparePasteCaretModes -and $build -eq 'baseline') { '0' } else { $null }
                    $env:FBE_PHASE_D_RECOVERY_ONLY = if ($RecoveryOnly) { '1' } else { $null }
                    $env:FBE_PHASE_D_SOURCE_BLOCKS = if ($CompareSourceBlockModes) {
                        if ($build -eq 'optimized') { '1' } else { '0' }
                    } else { $null }
                    $env:FBE_PHASE_D_NORMALIZATION_ROLLBACK = if ($VerifyNormalizationRollback) { '1' } else { $null }
                    $env:FBE_NEXT_TEST_NORMALIZATION_SCOPES = if ($CompareNormalizationModes) {
                        if ($build -eq 'baseline') { 'legacy' } else { 'force' }
                    } else { $null }
                    $env:FBE_PHASE_D_RECOVERY_MODE = if ($CompareRecoveryModes) {
                        if ($build -eq 'baseline') { 'synchronous' } else { 'background' }
                    } else { $null }
                }
                $launch = [Diagnostics.Stopwatch]::StartNew()
                if ($HiddenDesktop -or $TracyCliDirectory) {
                    $desktop = [FbeHiddenWindowsDesktop]::new()
                    $desktopHandle = $desktop.Handle
                    $environment = @{TRACY_PORT=$null;FBE_TRACY_WAIT_FOR_CAPTURE=$null}
                    if ($TracyCliDirectory -and $repeat -gt 0) {
                        $capture = Start-FbeTracyCapture -Directory $sample -CliDirectory $TracyCliDirectory -TimeoutSeconds $TimeoutSeconds
                        $environment.TRACY_PORT = [string]$capture.port
                        $environment.FBE_TRACY_WAIT_FOR_CAPTURE = '1'
                    }
                    $process = $desktop.Start($iso.Exe, $iso.Runtime, [string[]]@($arguments | ForEach-Object { $_.Trim('"') }), $environment)
                } else {
                    $process = Start-Process -FilePath $iso.Exe -WorkingDirectory $iso.Runtime -ArgumentList $arguments -WindowStyle Hidden -PassThru
                }
                try {
                    $null = $process.Handle
                    $status.startedUtc = $process.StartTime.ToUniversalTime().ToString('o')
                } catch { Write-Verbose "Process start time is unavailable for $name repeat $repeat." }
                $scenarioName = if ($Scenario -eq 'open') { 'large-text-open' } else { $env:FBE_NEXT_TEST_SCENARIO }
                $exitedAt = $null
                if ($Scenario -eq 'open') {
                    Measure-LargeTextOpen $process $iso $launch $report $desktopHandle
                    $status.exitCode = $process.ExitCode
                } else {
                    $status.exitCode = Wait-LargeTextWorkload $process $iso $scenarioName $report ([ref]$exitedAt) $desktopHandle
                }
                if ($status.exitCode -ne 0 -or !(Test-Path -LiteralPath $report)) { throw "FBE exit code $($status.exitCode)" }
                if ($Scenario -ne 'open') {
                    $rows = @(Import-Csv -LiteralPath $report -Delimiter "`t")
                    if ($Scenario -eq 'transition') {
                        if ($rows.Count -ne 6 -or ($rows.repeat -join ',') -ne '-1,0,1,2,3,4') { throw 'Incomplete transition report' }
                    } elseif ($SearchSnapshotOnly) {
                        $operations = @($rows.operation | Where-Object { $_ -ne 'BEGIN' })
                        if (($operations -join ',') -ne 'open_document,ready_repaint,initial_search_snapshot') {
                            throw 'Incomplete search snapshot report'
                        }
                    } elseif ($RecoveryOnly) {
                        $operations = @($rows.operation | Where-Object { $_ -ne 'BEGIN' })
                        if (($operations -join ',') -ne 'open_document,ready_repaint,type,recovery,recovery_ui_max,recovery_ui_timeouts,recovery_ui_entry,recovery_ui_poll_max' -or
                            !(Test-Path -LiteralPath (Join-Path $sample 'recovery.fb2') -PathType Leaf)) {
                            throw 'Incomplete standalone recovery report or missing recovery FB2'
                        }
                    } elseif ($PasteOnly) {
                        $operations = @($rows.operation | Where-Object { $_ -ne 'BEGIN' })
                        if (($operations -join ',') -ne 'open_document,ready_repaint,paste,paste_large') {
                            throw 'Incomplete standalone paste report'
                        }
                    } elseif ($SourceTransitionsOnly) {
                        $operations = @($rows.operation | Where-Object { $_ -ne 'BEGIN' })
                        if (($operations -join ',') -ne 'open_document,ready_repaint,body_source,source_body_unchanged,body_source_repeated,source_body_edited,source_edit_text_verified') {
                            throw 'Incomplete Source transitions report'
                        }
                        if ($CompareSourceBlockModes) {
                            $status.sourceSha256 = [IO.File]::ReadAllText((Join-Path $sample 'source-utf8.sha256'))
                            if ($status.sourceSha256 -notmatch '\A[0-9a-f]{64}\z') { throw 'Invalid Source SHA-256' }
                        }
                    } else {
                        if ($AcceptanceRoundtrip) {
                            $actual = @($rows.operation | Where-Object { $_ -ne 'BEGIN' })
                            $expected = @('open_document','ready_repaint','body_source','source_body_unchanged',
                                'body_source_repeated','source_body_edited','source_edit_text_verified','type_after_source',
                                'undo_after_source','redo_after_source','validate','save','integrated_begin_qpc','close_requested_qpc')
                            if (($actual -join ',') -ne ($expected -join ',') -or
                                !(Test-Path -LiteralPath (Join-Path $sample 'roundtrip.fb2') -PathType Leaf)) {
                                throw 'Incomplete x64 acceptance round trip or missing saved FB2'
                            }
                        } elseif ($RoundtripOnly) {
                            $operations = @('open_document','ready_repaint')
                            if ($VerifyNormalizationRollback) { $operations += 'normalize_rollback' }
                            $operations += @('save','integrated_begin_qpc','close_requested_qpc')
                            $actual = @($rows.operation | Where-Object { $_ -ne 'BEGIN' })
                            if (($actual -join ',') -ne ($operations -join ',') -or
                                !(Test-Path -LiteralPath (Join-Path $sample 'roundtrip.fb2') -PathType Leaf)) {
                                throw 'Incomplete open-and-save report or missing saved FB2'
                            }
                        } else {
                            if (@($rows | Where-Object operation -EQ 'source_edit_text_verified').Count -ne 1) {
                                throw 'Editing workload did not verify the changed paragraph in Body'
                            }
                            if (@($rows | Where-Object operation -In @('tree_branch_insert','tree_branch_remove')).Count -ne 2) {
                                throw 'Editing workload did not complete both tree branch updates'
                            }
                            if (@($rows | Where-Object operation -In @('paste','paste_large')).Count -ne 2) {
                                throw 'Editing workload did not complete both captured text pastes'
                            }
                        }
                        $close = $rows[-1]
                        $start = $rows[-2]
                        if ($start.operation -ne 'integrated_begin_qpc' -or $close.operation -ne 'close_requested_qpc') {
                            throw 'Incomplete editing workload'
                        }
                        $culture = [Globalization.CultureInfo]::InvariantCulture
                        $totalMs = $exitedAt - [double]::Parse($start.ms, $culture)
                        $closeMs = $exitedAt - [double]::Parse($close.ms, $culture)
                        if ($totalMs -le 0 -or $closeMs -le 0 -or $closeMs -ge $totalMs) {
                            throw 'Invalid workload clock checkpoints'
                        }
                        $memory = $close.private_bytes,$close.peak_private_bytes,$close.working_set,$close.peak_working_set -join "`t"
                        Add-Content -LiteralPath $report -Encoding utf8 -Value @(
                            ("close`t{0}`t{1}" -f $closeMs.ToString('F3', $culture), $memory),
                            ("integrated`t{0}`t{1}" -f $totalMs.ToString('F3', $culture), $memory)
                        )
                    }
                }
                $status.status = 'PASS'
                $passed = $true
            } catch {
                $status.error = $_.Exception.Message
                if ($Scenario -eq 'workload' -and (Test-Path -LiteralPath $report -PathType Leaf)) {
                    $failure = Get-Content -LiteralPath $report -Tail 1
                    if ($failure -match '^ERROR\t([^\t]+)\t(.+)$') {
                        $status.failedOperation = $Matches[1]
                        $status.runtimeError = $Matches[2]
                    } elseif ($failure -match '^BEGIN\t([^\t]+)\t') {
                        $status.interruptedOperation = $Matches[1]
                    }
                }
                if ($Scenario -eq 'open' -and $process -and !$process.HasExited) {
                    Save-LargeTextSlowScriptPrompt $process.Id $report $desktopHandle
                    try { $null = Wait-IsolatedFbeProcess -Process $process -Isolation $iso -Scenario 'large-text-open' -Report $report -TimeoutSeconds 1 }
                    catch { Write-Warning $_.Exception.Message }
                }
                if ($process -and $process.HasExited) { $status.exitCode = $process.ExitCode }
                Write-Warning "$name repeat ${repeat}: $($status.error)"
            } finally {
                if ($capture) {
                    try {
                        if ($passed) {
                            $top = Complete-FbeTracyCapture -Capture $capture
                            $status.tracyTrace = $capture.trace
                            $status.tracyTopZone = $top[0].name
                        }
                    } catch {
                        $passed = $false
                        $status.status = 'FAIL'
                        $status.error = $_.Exception.Message
                    } finally {
                        if (!$capture.process.HasExited) { $capture.process.Kill() }
                        $capture.process.Dispose()
                    }
                }
                if ($desktop) { $desktop.Dispose() }
                if ($process -and $process.HasExited) {
                    try {
                        $status.processWallMs = ($process.ExitTime - $process.StartTime).TotalMilliseconds
                        $status.processCpuMs = $process.TotalProcessorTime.TotalMilliseconds
                    } catch { Write-Verbose "Process CPU and wall times are unavailable for $name repeat $repeat." }
                }
                if ($CompareSourceBlockModes -and !$passed) {
                    $sourceProof = Join-Path $sample 'source-utf8.sha256'
                    if (Test-Path -LiteralPath $sourceProof -PathType Leaf) {
                        try {
                            $digest = [IO.File]::ReadAllText($sourceProof)
                            if ($digest -match '\A[0-9a-f]{64}\z') { $status.sourceSha256 = $digest }
                        } catch { Write-Warning "Could not read Source SHA-256 for $name repeat ${repeat}: $($_.Exception.Message)" }
                    }
                }
                $diagnostics = Join-Path $iso.DataPath 'Diagnostics'
                if (Test-Path -LiteralPath $diagnostics) {
                    Get-ChildItem -LiteralPath $diagnostics -Filter 'fbe-trace-*.log' -File |
                        Copy-Item -Destination $sample
                }
                try {
                    Complete-IsolatedFbeRuntime -Isolation $iso -Passed $passed
                } catch {
                    $status.evidenceError = $_.Exception.Message
                    $evidence = $_.Exception.Data
                    if ($passed -or !$process -or !$process.HasExited -or !$evidence.Contains('FbeRetainedRuntime')) { throw }
                    # A terminated sample can leave required evidence that
                    # exceeds the archive limit. Keep the verified isolated
                    # profile and let the next benchmark sample run.
                    $status.retainedRuntime = $evidence['FbeRetainedRuntime']
                    $status.oversizedArtifact = $evidence['FbeOversizedArtifact']
                    Write-Warning $status.evidenceError
                } finally {
                    $status | ConvertTo-Json | Set-Content -LiteralPath (Join-Path $sample 'status.json')
                }
            }
            Write-Host "$($status.status) $build $name repeat=$repeat"
          }
        }
    }
} finally {
    foreach ($name in $variables) { [Environment]::SetEnvironmentVariable($name, $original[$name]) }
}
