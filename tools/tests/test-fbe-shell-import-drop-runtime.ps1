[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$FbeExe,
    [Parameter(Mandatory)][string]$EvidenceDirectory,
    [ValidateSet('portable', 'installed')][string[]]$Mode = @('portable', 'installed'),
    [ValidateSet('epub-body', 'fb3-description', 'mixed-source', 'multiple-body', 'folder-frame', 'epub-unsaved-source', 'fb2-body', 'archive-body',
                 'mobi-body', 'azw-body', 'azw3-description', 'prc-source', 'pdb-body', 'mobi-mixed-source', 'mobi-folder',
                 'mobi-hybrid-fallback', 'mobi-missing-image', 'mobi-run-batch', 'mobi-cancel-large')]
    [string[]]$Case = @('epub-body', 'fb3-description', 'mixed-source', 'multiple-body', 'folder-frame', 'epub-unsaved-source'),
    [string]$DriverExe,
    [string]$MobiFixtureDirectory,
    [ValidateSet('Win32','x64')][string]$Platform = 'Win32',
    [ValidateSet('Win32','x64')][string]$DriverPlatform
)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
. (Join-Path $PSScriptRoot '../build/PeBinaryMetrics.ps1')
if (!$DriverPlatform) { $DriverPlatform = $Platform }
$mobiSingles = @('mobi-body', 'azw-body', 'azw3-description', 'prc-source', 'pdb-body', 'mobi-hybrid-fallback', 'mobi-missing-image')
$mobiCases = $mobiSingles + @('mobi-mixed-source', 'mobi-folder', 'mobi-run-batch', 'mobi-cancel-large')
$runMobi = @($Case | Where-Object { $_ -in $mobiCases }).Count -gt 0
if ($runMobi) {
    if (!$MobiFixtureDirectory) { throw 'MobiFixtureDirectory is required for MOBI drop scenarios.' }
    $mobiFixtures = (Resolve-Path -LiteralPath $MobiFixtureDirectory).Path
}
$editorMachine=if($Platform -eq 'x64'){'0x8664'}else{'0x014c'}
$driverMachine=if($DriverPlatform -eq 'x64'){'0x8664'}else{'0x014c'}
if ((Get-FbePeMetrics -Path $FbeExe).machine -ne $editorMachine) { throw 'Shell drop editor platform mismatch.' }
if (-not ('FbeHiddenWindowsDesktop' -as [type])) {
    Add-Type -Path (Join-Path $PSScriptRoot 'HiddenWindowsDesktop.cs')
}
$evidence = (New-Item -ItemType Directory -Force -Path $EvidenceDirectory).FullName
if (!$DriverExe) {
    $arch = if ($DriverPlatform -eq 'x64') { 'x64' } else { 'x86' }
    . (Join-Path $PSScriptRoot '../build/Import-VsDevEnvironment.ps1') -Arch $arch -HostArch x64 -PlatformToolset v143 -VcVarsVersion 14.44
    $DriverExe = Join-Path $evidence 'ImportDropOleDriver.exe'
    $object = Join-Path $evidence 'ImportDropOleDriver.obj'
    & cl.exe /nologo /std:c++17 /EHsc /utf-8 /W4 /WX "/Fo$object" (
        Join-Path $PSScriptRoot 'ImportDropOleDriver.cpp'
    ) /link ole32.lib shell32.lib user32.lib uuid.lib "/OUT:$DriverExe"
    if ($LASTEXITCODE) { throw 'Could not build the shell drop driver.' }
}
$DriverExe = (Resolve-Path -LiteralPath $DriverExe).Path
if ((Get-FbePeMetrics -Path $DriverExe).machine -ne $driverMachine) { throw 'Shell drop driver platform mismatch.' }
@{ editorPlatform=$Platform; driverPlatform=$DriverPlatform; editorMachine=$editorMachine; driverMachine=$driverMachine
    editorSha256=(Get-FileHash -LiteralPath $FbeExe).Hash; driverSha256=(Get-FileHash -LiteralPath $DriverExe).Hash } |
    ConvertTo-Json | Set-Content -LiteralPath (Join-Path $evidence 'architecture.json') -Encoding utf8
$results = [Collections.Generic.List[object]]::new()

function Get-BatchFb2Content([string]$Path) {
    $document = [Xml.XmlDocument]::new()
    $document.Load($Path)
    $namespaces = [Xml.XmlNamespaceManager]::new($document.NameTable)
    $namespaces.AddNamespace('fb', 'http://www.gribuser.ru/xml/fictionbook/2.0')
    foreach ($node in $document.SelectNodes('/fb:FictionBook/fb:description/fb:document-info/fb:id | /fb:FictionBook/fb:description/fb:document-info/fb:date', $namespaces)) {
        $null = $node.ParentNode.RemoveChild($node)
    }
    return $document.DocumentElement.OuterXml
}

function Test-MobiBatchParity($isolation, [string[]]$paths, $sourceHashes, [string]$artifacts) {
    New-Item -ItemType Directory -Force -Path $artifacts | Out-Null
    $cliReport = Join-Path $artifacts 'cli-report.json'
    $cliOutput = Join-Path $artifacts 'cli'
    $guiOutput = Join-Path $artifacts 'gui'
    New-Item -ItemType Directory -Force -Path $guiOutput | Out-Null
    $environment = @{
        FBE_NEXT_TEST_MODE = '1'
        FBE_NEXT_TEST_SETTINGS_DIRECTORY = Join-Path $isolation.DataPath 'Settings'
    }
    $previous = @{}
    try {
        foreach ($key in $environment.Keys) {
            $previous[$key] = [Environment]::GetEnvironmentVariable($key)
            [Environment]::SetEnvironmentVariable($key, $environment[$key])
        }
        & (Join-Path $isolation.Runtime 'FBEConvertCLI.exe') import @paths --output $cliOutput --report $cliReport
        if ($LASTEXITCODE -ne 2) { throw 'Expected one failed batch job and successful imports.' }
    } finally {
        foreach ($key in $previous.Keys) {
            [Environment]::SetEnvironmentVariable($key, $previous[$key])
        }
    }
    $jobs = (Get-Content -LiteralPath $cliReport -Raw | ConvertFrom-Json).jobs
    $failedJobs = @($jobs | Where-Object status -eq 'error')
    if ($jobs.Count -ne $paths.Count -or $failedJobs.Count -ne 1 -or
        (Split-Path -Leaf $failedJobs[0].source) -ne '02-damaged.mobi') {
        throw 'Unexpected batch report or failed input.'
    }
    foreach ($source in $paths) {
        if ((Get-FileHash -LiteralPath $source).Hash -cne $sourceHashes[$source]) {
            throw "Source file changed: $source"
        }
        $guiPath = [IO.Path]::ChangeExtension($source, '.fb2')
        $cliPath = Join-Path $cliOutput (Split-Path -Leaf $guiPath)
        if ((Split-Path -Leaf $source) -eq '02-damaged.mobi') {
            if ((Test-Path -LiteralPath $guiPath) -or (Test-Path -LiteralPath $cliPath)) {
                throw 'The damaged book produced an FB2 file.'
            }
        } else {
            if ((Get-BatchFb2Content $guiPath) -cne (Get-BatchFb2Content $cliPath)) {
                throw "GUI and CLI produced different FB2 content for $source."
            }
            Copy-Item -LiteralPath $guiPath -Destination $guiOutput
        }
    }
}

foreach ($deployment in $Mode) {
    $isolation = New-IsolatedFbeRuntime -FbeExe $FbeExe -Name "shell-drop-$deployment" -AbandonedRuntimeSweepDone
    $desktop = $null
    $complete = $false
    try {
        $inputBefore = [FbeHiddenWindowsDesktop]::InputDesktopName()
        $desktop = [FbeHiddenWindowsDesktop]::new()
        $fixture = Join-Path $isolation.Root 'current.fb2'
        $inputDirectory = Join-Path $isolation.Root 'imports'
        New-Item -ItemType Directory -Path $inputDirectory | Out-Null
        $fb2 = Join-Path $inputDirectory 'book.fb2'
        Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'fb2-validate-valid-smoke.fb2') -Destination $fixture
        Copy-Item -LiteralPath $fixture -Destination $fb2
        $archive = Join-Path $inputDirectory 'book.fb2.zip'
        if ('archive-body' -in $Case) { Compress-Archive -LiteralPath $fb2 -DestinationPath $archive }
        & (Join-Path $isolation.Runtime 'FBEConvertCLI.exe') export $fb2 --format epub,fb3 --output $inputDirectory --no-report
        if ($LASTEXITCODE -ne 0) { throw 'Could not generate import fixtures.' }
        $epub = Join-Path $inputDirectory 'book.epub'
        $fb3 = Join-Path $inputDirectory 'second.fb3'
        Move-Item -LiteralPath (Join-Path $inputDirectory 'book.fb3') -Destination $fb3
        if ($runMobi) {
            $palmFixture = @(Get-ChildItem -LiteralPath $mobiFixtures -Filter 'palm-*.prc' -File)
            if ($palmFixture.Count -ne 1) { throw 'Expected one PalmDOC PRC fixture.' }
            foreach ($name in 'kf7.mobi', 'kf7-cp1252.azw', 'kf8.azw3', $palmFixture[0].Name, 'palm.pdb') {
                Copy-Item -LiteralPath (Join-Path $mobiFixtures $name) -Destination $inputDirectory
            }
            $mobi = Join-Path $inputDirectory 'kf7.mobi'
            $azw = Join-Path $inputDirectory 'kf7-cp1252.azw'
            $azw3 = Join-Path $inputDirectory 'kf8.azw3'
            $prc = Join-Path $inputDirectory $palmFixture[0].Name
            $pdb = Join-Path $inputDirectory 'palm.pdb'
            if ('mobi-hybrid-fallback' -in $Case) {
                $hybrid = Join-Path $inputDirectory 'hybrid-damaged-kf8.mobi'
                Copy-Item -LiteralPath (Join-Path $mobiFixtures 'hybrid-damaged-kf8.mobi') -Destination $hybrid
            }
            if ('mobi-missing-image' -in $Case) {
                $missingImage = Join-Path $inputDirectory 'missing-image.mobi'
                Copy-Item -LiteralPath (Join-Path $mobiFixtures 'missing-image.mobi') -Destination $missingImage
            }
            if ('mobi-cancel-large' -in $Case) {
                $largeMobi = Join-Path $inputDirectory 'large-book.mobi'
                Copy-Item -LiteralPath (Join-Path $mobiFixtures 'large-book.mobi') -Destination $largeMobi
                $largeMobiHash = (Get-FileHash -LiteralPath $largeMobi).Hash
                $currentFb2Hash = (Get-FileHash -LiteralPath $fixture).Hash
                $cancelTemp = Join-Path $isolation.Root 'mobi-cancel-temp'
                New-Item -ItemType Directory -Path $cancelTemp | Out-Null
            }
            if ('mobi-run-batch' -in $Case) {
                $batchNames = [ordered]@{
                    '01-reference.epub' = $epub
                    '02-damaged.mobi' = Join-Path $mobiFixtures 'truncated.mobi'
                    '03-книга.mobi' = $mobi
                    '04-latin.azw' = $azw
                    '05-kindle.azw3' = $azw3
                    '06-palm.prc' = $prc
                    '07-palm.pdb' = $pdb
                }
                $batchPaths = foreach ($file in $batchNames.Keys) {
                    $destination = Join-Path $inputDirectory $file
                    Copy-Item -LiteralPath $batchNames[$file] -Destination $destination
                    $destination
                }
                $batchHashes = @{}
                foreach ($file in $batchPaths) { $batchHashes[$file] = (Get-FileHash -LiteralPath $file).Hash }
            }
            $mobiFolder = Join-Path $isolation.Root 'mobi-imports'
            New-Item -ItemType Directory -Path $mobiFolder | Out-Null
            Copy-Item -LiteralPath $mobi, $azw, $azw3, $prc, $pdb -Destination $mobiFolder
        }
        $settings = if ('mobi-cancel-large' -in $Case) {
            New-IsolatedFbeSettingsSeed $isolation -StartupScriptsDirectory (Join-Path $isolation.Root 'CancelTestScripts')
        } else { New-IsolatedFbeSettingsSeed $isolation }
        $seed = [IO.File]::ReadAllText($settings)
        if ('mobi-cancel-large' -in $Case) { $seed = $seed.Replace('<CheckScriptsOnStartup>true', '<CheckScriptsOnStartup>false') }
        else { $seed = $seed.Replace('</Settings>', '<CheckScriptsOnStartup>false</CheckScriptsOnStartup></Settings>') }
        if ('mobi-hybrid-fallback' -in $Case -or 'mobi-missing-image' -in $Case) {
            $russian = [int]0xFBE002
            $seed = $seed.Replace('</Settings>', "<IntefaceLangID>$russian</IntefaceLangID></Settings>")
        }
        [IO.File]::WriteAllText($settings, $seed)
        if ($deployment -eq 'installed') { Remove-Item -LiteralPath (Join-Path $isolation.Runtime 'portable.ini') }

        foreach ($name in $Case) {
            $view = switch ($name) {
                { $_ -in 'fb3-description', 'azw3-description' } { 'description' }
                { $_ -in 'mixed-source', 'epub-unsaved-source', 'prc-source', 'mobi-mixed-source' } { 'source' }
                default { 'body' }
            }
            $target = switch ($name) {
                { $_ -in 'folder-frame', 'mobi-folder', 'mobi-run-batch' } { 'msctls_statusbar32' }
                { $view -eq 'source' } { 'Scintilla' }
                default { 'Internet Explorer_Server' }
            }
            $paths = [string[]]@(switch ($name) {
                'fb3-description' { $fb3 }
                'mixed-source' { $fb2; $epub; $fb3 }
                'multiple-body' { $epub; $fb3 }
                'folder-frame' { $inputDirectory }
                'fb2-body' { $fb2 }
                'archive-body' { $archive }
                'mobi-body' { $mobi }
                'mobi-hybrid-fallback' { $hybrid }
                'mobi-missing-image' { $missingImage }
                'azw-body' { $azw }
                'azw3-description' { $azw3 }
                'prc-source' { $prc }
                'pdb-body' { $pdb }
                'mobi-mixed-source' { $fb2; $epub; $mobi; $azw; $azw3; $prc; $pdb }
                'mobi-folder' { $mobiFolder }
                'mobi-run-batch' { $batchPaths }
                'mobi-cancel-large' { $largeMobi }
                default { $epub }
            })
            $batch = $paths.Count -gt 1 -or $name -in 'folder-frame', 'mobi-folder'
            $confirmMobi = $name -in $mobiSingles
            $report = Join-Path $evidence "$deployment-$name.txt"
            $transport = Join-Path $evidence "$deployment-$name-ole.txt"
            foreach ($artifact in $report, "$report.ready", "$report.stage.txt", $transport) {
                if (Test-Path -LiteralPath $artifact -PathType Leaf) { Remove-Item -LiteralPath $artifact }
            }
            $testEnvironment = @{
                FBE_NEXT_TEST_MODE = '1'
                FBE_NEXT_TEST_SCENARIO = 'shell-import-drop-runtime'
                FBE_NEXT_TEST_SETTINGS_DIRECTORY = Join-Path $isolation.DataPath 'Settings'
                FBE_NEXT_TEST_SHELL_DROP_VIEW = $view
                FBE_NEXT_TEST_SHELL_DROP_IMPORTED = if ($name -in 'fb2-body', 'archive-body') { $paths[0] }
                    elseif (!$batch) { [IO.Path]::ChangeExtension($paths[0], '.fb2') } else { '' }
                FBE_NEXT_TEST_SHELL_DROP_KEEP = if ($name -eq 'epub-unsaved-source') { '1' } else { '0' }
                FBE_NEXT_TEST_SHELL_DROP_EPUB = if (!$batch -and $paths[0] -eq $epub) { '1' } else { '0' }
                FBE_NEXT_TEST_SHELL_DROP_ROWS = if ($batch) { $paths -join '|' } else { '' }
            }
            $runQueue = $name -eq 'mobi-run-batch'
            $cancelMobi = $name -eq 'mobi-cancel-large'
            $launch = [string[]]@("--$deployment", '-b', $report, $fixture)
            if ($runQueue -or $cancelMobi) {
                $testEnvironment.Remove('FBE_NEXT_TEST_SCENARIO')
                $testEnvironment['FBE_NEXT_TEST_STARTUP_BREADCRUMB'] = "$report.stage.txt"
                $launch = [string[]]@("--$deployment", $fixture)
            }
            if ($cancelMobi) {
                $testEnvironment['TEMP'] = $cancelTemp
                $testEnvironment['TMP'] = $cancelTemp
            }
            $editor = $desktop.Start($isolation.Exe, $isolation.Runtime, $launch, $testEnvironment)
            $null = $editor.Handle
            $end = [DateTime]::UtcNow.AddSeconds($(if ($cancelMobi) { 60 } else { 35 }))
            $ready = $false
            while (!$ready -and !$editor.HasExited -and [DateTime]::UtcNow -lt $end) {
                $ready = if ($runQueue -or $cancelMobi) {
                    (Test-Path -LiteralPath "$report.stage.txt") -and
                        (Get-Content -LiteralPath "$report.stage.txt" -Raw) -match '(?m)^run-message-loop-start\s*$'
                } else { Test-Path -LiteralPath "$report.ready" }
                if ($ready) { break }
                Start-Sleep -Milliseconds 100
            }
            if (!$ready) { throw "Editor did not become ready for $deployment/$name." }
            $arguments = [string[]](@([string]$editor.Id, $target, $transport) + $paths)
            $driverEnvironment = if ($name -eq 'mobi-hybrid-fallback') { @{ FBE_NEXT_TEST_CONFIRM_MOBI = '2' } }
                elseif ($name -eq 'mobi-missing-image') { @{ FBE_NEXT_TEST_CONFIRM_MOBI = '3' } }
                elseif ($runQueue) { @{ FBE_NEXT_TEST_RUN_BATCH = '1' } }
                elseif ($cancelMobi) { @{ FBE_NEXT_TEST_CONFIRM_MOBI = '4' } }
                elseif ($confirmMobi) { @{ FBE_NEXT_TEST_CONFIRM_MOBI = '1' } } else { @{} }
            if ($runQueue -or $cancelMobi) {
                $driverEnvironment['FBE_NEXT_TEST_SHELL_DROP_ORIGINAL_NAME'] = [IO.Path]::GetFileNameWithoutExtension($fixture)
            }
            $driver = $desktop.Start($DriverExe, $evidence, $arguments, $driverEnvironment)
            $null = $driver.Handle
            $driverTimeout = if ($runQueue -or $cancelMobi) { 35000 } elseif ($name -eq 'mobi-hybrid-fallback') { 25000 } else { 15000 }
            if (!$driver.WaitForExit($driverTimeout)) {
                $driver.Kill()
                $driver.WaitForExit()
                throw "Shell drop driver timed out in $deployment/$name."
            }
            if (($runQueue -or $cancelMobi) -and $driver.ExitCode -ne 0) {
                if (!$editor.WaitForExit(2000)) { $null = Stop-IsolatedRuntimeProcess $editor }
                throw "Shell drop driver exited with code $($driver.ExitCode): $(Get-Content -LiteralPath $transport -Raw)"
            }
            $code = Wait-IsolatedFbeProcess -Process $editor -Isolation $isolation -Scenario $name -Report $report -TimeoutSeconds 18
            $passed = $driver.ExitCode -eq 0 -and $code -eq 0
            if ($passed -and $runQueue) {
                $passed = (Get-Content -LiteralPath $transport -Raw) -match "(?m)^batch-results=$($paths.Count)\s*$"
                if ($passed) {
                    Test-MobiBatchParity $isolation $paths $batchHashes (Join-Path $evidence "$deployment-batch")
                }
            } elseif ($passed -and $cancelMobi) {
                $passed = (Get-Content -LiteralPath $transport -Raw) -match '(?m)^mobi-progress-cancelled=1\s*$' -and
                    !(Test-Path -LiteralPath ([IO.Path]::ChangeExtension($largeMobi, '.fb2'))) -and
                    (Get-FileHash -LiteralPath $largeMobi).Hash -eq $largeMobiHash -and
                    (Get-FileHash -LiteralPath $fixture).Hash -eq $currentFb2Hash -and
                    @(Get-ChildItem -LiteralPath $cancelTemp -Force).Count -eq 0
            } elseif ($passed) {
                $passed = (Get-Content -LiteralPath $report -Raw) -match '(?m)^result=PASS$'
            }
            if ($passed -and $name -eq 'mobi-hybrid-fallback') {
                $data = if ($deployment -eq 'portable') { $isolation.DataPath } else { Join-Path $isolation.DataPath 'Settings' }
                $diagnostics = Join-Path $data 'Diagnostics/ImportMOBI'
                $logs = @(Get-ChildItem -LiteralPath $diagnostics -Filter '*.ImportMOBI.log' -File)
                $copies = @(Get-ChildItem -LiteralPath $diagnostics -Filter '*.imported.fb2' -File)
                $passed = $logs.Count -eq 1 -and $copies.Count -eq 1 -and
                    (Get-Content -LiteralPath $logs[0].FullName -Raw).Contains('kf7_fallback_used=1') -and
                    (Get-Content -LiteralPath $copies[0].FullName -Raw -Encoding utf8).Contains('KF7: Ёж и café.')
                if ($passed) { Copy-Item -LiteralPath $logs[0].FullName, $copies[0].FullName -Destination $evidence }
            }
            $result = [pscustomobject]@{ mode = $deployment; scenario = $name; target = $target; ole = $driver.ExitCode; editor = $code; passed = $passed }
            $results.Add($result)
            Write-Host ($result | ConvertTo-Json -Compress)
        }
        if ([FbeHiddenWindowsDesktop]::InputDesktopName() -ne $inputBefore) { throw 'Input desktop changed during the test.' }
        $complete = @($results | Where-Object { $_.mode -eq $deployment -and !$_.passed }).Count -eq 0
    } finally {
        try { Complete-IsolatedFbeRuntime -Isolation $isolation -Passed $complete -PreserveContents }
        finally { if ($desktop) { $desktop.Dispose() } }
        if ($results.Count) { $results | Export-Csv -NoTypeInformation -Encoding utf8 -LiteralPath (Join-Path $evidence 'matrix.csv') }
    }
}
if ($results.Count -ne $Mode.Count * $Case.Count -or @($results | Where-Object { !$_.passed }).Count) {
    throw 'One or more shell OLE drag scenarios failed.'
}
# A partial CLI exit is expected in the mixed batch scenario and was checked above.
$global:LASTEXITCODE = 0
