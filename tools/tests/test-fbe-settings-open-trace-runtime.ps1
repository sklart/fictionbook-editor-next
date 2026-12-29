[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$FbeExe,
    [Parameter(Mandatory)][string]$EvidenceDirectory
)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
if (-not ('FbeHiddenWindowsDesktop' -as [type])) {
    Add-Type -Path (Join-Path $PSScriptRoot 'HiddenWindowsDesktop.cs')
}
if (-not ('FbeSettingsTraceWindows' -as [type])) {
    Add-Type -Path (Join-Path $PSScriptRoot 'SettingsWindowProbe.cs')
}
$evidence = (New-Item -ItemType Directory -Force $EvidenceDirectory).FullName
$desktop = [FbeHiddenWindowsDesktop]::new()
$rows = [Collections.Generic.List[object]]::new()
try {
    foreach ($trace in @('off','on','unwritable')) {
        $iso = New-IsolatedFbeRuntime -FbeExe $FbeExe -Name "settings-trace-$trace" -AbandonedRuntimeSweepDone
        $started = $null
        $passed = $false
        try {
            $diagnostics = Join-Path $iso.DataPath 'Diagnostics'
            $options = @{ FBE_NEXT_TRACE = $(if ($trace -eq 'off') { '0' } else { '1' }); FBE_NEXT_TEST_MODE = '0' }
            if ($trace -eq 'unwritable') {
                $temp = (New-Item -ItemType Directory -Path (Join-Path $iso.Root 'probe-temp')).FullName
                $null = New-Item -ItemType File -Path $diagnostics,(Join-Path $temp 'FBE Next Diagnostics')
                $options.TEMP = $options.TMP = $temp
            }
            $started = $desktop.Start($iso.Exe, $iso.Root, [string[]]@('--portable'), $options)
            $main = [FbeSettingsTraceWindows]::WaitFor($desktop.Handle, $started, $false)
            $logs = @()
            $previous = 0
            $attempts = if ($trace -eq 'unwritable') { 1 } else { 4 }
            for ($attempt = 1; $attempt -le $attempts; $attempt++) {
                $clock = [Diagnostics.Stopwatch]::StartNew()
                if (-not [FbeSettingsTraceWindows]::PostMessage($main, 0x111, [IntPtr]32834, [IntPtr]::Zero)) { throw 'Could not post Settings command' }
                $dialog = [FbeSettingsTraceWindows]::WaitFor($desktop.Handle, $started, $true)
                $visibleMs = $clock.Elapsed.TotalMilliseconds
                if ([FbeSettingsTraceWindows]::NavigationCount($dialog) -ne 9) { throw 'Missing Settings pages' }
                if ($trace -eq 'on') {
                    do {
                        Start-Sleep -Milliseconds 50
                        $logs = @(Get-ChildItem -LiteralPath $diagnostics -Filter 'fbe-trace-*.log' -File)
                        $events = @($logs | Get-Content | Where-Object { $_ -match 'category=settings; code=' })
                        $ready = @($events | Where-Object { $_ -match 'code=settings.ready;' })
                    } while ($ready.Count -le $previous -and $clock.Elapsed.TotalSeconds -lt 25)
                    if ($ready.Count -ne ($previous + 1)) { throw 'Visible Settings did not produce a correlated ready event' }
                    $previous = $ready.Count
                }
                if ($trace -eq 'on' -and $attempt -eq 4) {
                    $navigation = [FbeSettingsTraceWindows]::GetDlgItem($dialog, 1625)
                    foreach ($page in @(1,2,3,0)) {
                        [void][FbeSettingsTraceWindows]::SendMessage($navigation, 0x0186, [IntPtr]$page, [IntPtr]::Zero)
                        if (-not [FbeSettingsTraceWindows]::PostMessage($dialog, 0x111, [IntPtr](1625 + 65536), $navigation)) {
                            throw 'Could not select Settings page'
                        }
                        Start-Sleep -Milliseconds 60
                    }
                }
                if (-not [FbeSettingsTraceWindows]::PostMessage($dialog, 0x111, [IntPtr]2, [IntPtr]::Zero)) { throw 'Could not cancel Settings' }
                $wait = [Diagnostics.Stopwatch]::StartNew()
                while ([FbeSettingsTraceWindows]::IsWindow($dialog) -and $wait.Elapsed.TotalSeconds -lt 10) { Start-Sleep -Milliseconds 30 }
                if ([FbeSettingsTraceWindows]::IsWindow($dialog)) { throw 'Settings did not close on Cancel' }
                $rows.Add([pscustomobject]@{ trace=$trace; attempt=$attempt; visibleMs=$visibleMs; desktop='inactive' })
            }
            if (-not [FbeSettingsTraceWindows]::PostMessage($main, 0x10, [IntPtr]::Zero, [IntPtr]::Zero) -or
                -not $started.WaitForExit(15000) -or $started.ExitCode -ne 0) { throw 'Editor did not exit cleanly' }
            $logs = @(if (Test-Path -LiteralPath $diagnostics -PathType Container) {
                Get-ChildItem -LiteralPath $diagnostics -Filter 'fbe-trace-*.log' -File
            })
            if ($trace -ne 'on' -and $logs.Count) { throw "Unexpected trace file for $trace" }
            if ($trace -eq 'unwritable' -and
                (!(Test-Path -LiteralPath $diagnostics -PathType Leaf) -or
                 !(Test-Path -LiteralPath (Join-Path $temp 'FBE Next Diagnostics') -PathType Leaf))) {
                throw 'Obstructed diagnostic destinations were changed'
            }
            if ($trace -eq 'on') {
                $events = @($logs | Get-Content | Where-Object { $_ -match 'category=settings; code=' })
                $events | Set-Content -LiteralPath (Join-Path $evidence 'settings-open.log')
                for ($id = 1; $id -le 4; $id++) {
                    $attemptEvents = @($events | Where-Object { $_ -match "settings_open_id=$id(?:;|$)" })
                    foreach ($expected in @('command.begin','capture_editor_configuration.begin','close_find_replace.body_find.end',
                        'nbsp_undo_query.end','construct_dialog.end','modal_to_init.end','create_page.general.end','create_page.appearance.end',
                        'navigation.end','layout.end','visible','first_paint','ready','close')) {
                        if (@($attemptEvents | Where-Object { $_ -match "code=settings\.$([regex]::Escape($expected));" }).Count -ne 1) {
                            throw "Missing or duplicate stage $expected for invocation $id"
                        }
                    }
                    if (-not ($attemptEvents -match 'code=settings.command.begin;.*settings_route=command') -or
                        -not ($attemptEvents -match 'code=settings.ready;.*opening_ms=\d+\.\d+') -or
                        -not ($attemptEvents -match 'code=settings.close;.*settings_result=cancel; settings_measurement=visible_ready')) {
                        throw "Invalid timing or result for invocation $id"
                    }
                }
                foreach ($page in @('appearance','editor','source')) {
                    if (-not ($events -match "code=settings.page.select.$page.end; message=settings_open_id=4;")) {
                        throw "Page selection was not recorded for $page"
                    }
                }
            }
            $passed = $true
        } finally {
            if ($started -and !$started.HasExited) { $started.Kill(); $started.WaitForExit() }
            Complete-IsolatedFbeRuntime -Isolation $iso -Passed $passed
        }
    }
} finally {
    $rows | Export-Csv (Join-Path $evidence 'ordinary-settings.csv') -NoTypeInformation
    $desktop.Dispose()
}
Write-Host 'Ordinary Settings command trace passed on an inactive desktop.'
