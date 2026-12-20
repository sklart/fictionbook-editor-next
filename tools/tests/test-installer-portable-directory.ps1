<# Exercise the real installer in Portable mode in a fresh test directory. #>
[CmdletBinding()]
param([Parameter(Mandatory)][string]$Installer, [Parameter(Mandatory)][string]$InputDirectory)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$setup = (Resolve-Path -LiteralPath $Installer).Path
$inputPath = (Resolve-Path -LiteralPath $InputDirectory).Path
$testRoot = Join-Path $root ('out/tests/installer-portable-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $testRoot | Out-Null
$testSetup = Join-Path $testRoot 'setup.exe'; Copy-Item -LiteralPath $setup -Destination $testSetup
$target = Join-Path $testRoot 'Portable выбранный каталог'
. (Join-Path $root 'tools/build/PeBinaryMetrics.ps1')
$machine = (Get-FbePeMetrics -Path (Join-Path $inputPath 'FBE.exe')).machine
$defaultName = switch ($machine) {
    '0x014c' { 'FictionBook Editor Next Portable' }
    '0x8664' { 'FictionBook Editor Next x64 Portable' }
    default { throw "Unsupported portable architecture: $machine" }
}
$default = Join-Path $testRoot $defaultName
$obsoleteConverters = @('ImportEPUBBatch.exe', 'ImportFB3Batch.exe', 'ExportEPUBBatch.exe',
    'ExportFB3Batch.exe', 'ExportDOCXBatch.exe', 'FBEConvert.exe')
$defaultPlugins = @('ImportEPUB.dll', 'ExportEPUB.dll', 'ExportDOCX.dll', 'ExportHTML.dll')
$obsoleteRootPlugins = $defaultPlugins + 'ImportEPUBLunaSVG.dll'
New-Item -ItemType Directory -Path $target | Out-Null
foreach ($name in $obsoleteConverters + $obsoleteRootPlugins) {
    Set-Content -LiteralPath (Join-Path $target $name) -Value 'obsolete runtime fixture'
}
$userAssetDirectory = Join-Path $target 'Data/Settings'
New-Item -ItemType Directory -Path $userAssetDirectory | Out-Null
$userAsset = Join-Path $userAssetDirectory 'test-user-setting.json'
Set-Content -LiteralPath $userAsset -Value '{"keep":true}'
$userHash = (Get-FileHash -LiteralPath $userAsset).Hash
$keys = @('HKCU\Software\Microsoft\Windows\CurrentVersion\Uninstall\FictionBook Editor Next',
    'HKLM\Software\Microsoft\Windows\CurrentVersion\Uninstall\FictionBook Editor Next',
    'HKCU\Software\Classes\FictionBook.2', 'HKLM\Software\Classes\FictionBook.2')
foreach ($id in '{3C19F5A2-2EC8-4EC7-B7A9-F4910B4CDD82}', '{C3098839-EF69-4DE5-B27D-1E80051CA843}',
    '{09B5ABFF-177E-4C03-98D0-9EF4E1C9DB56}', '{36FCFB2D-C3D8-4B81-ABC1-5A09CA846515}') {
    $keys += "HKCU\Software\Classes\CLSID\$id"
}
function Snapshot([string]$key) {
    $lines = & reg.exe query $key /s 2>&1
    if ($LASTEXITCODE -eq 1) { return '<absent>' }
    if ($LASTEXITCODE -ne 0) { throw "Registry query failed for $key" }
    return (($lines | ForEach-Object { [string]$_ }) -join "`n")
}
$before = @{}; foreach($key in $keys) { $before[$key] = Snapshot $key }
$process = Start-Process -FilePath $testSetup -ArgumentList "/S /PORTABLE /D=$target" -Wait -PassThru -WindowStyle Hidden
if ($process.ExitCode -ne 0) { throw "Portable setup exited $($process.ExitCode): $testRoot" }
foreach($key in $keys) { if ((Snapshot $key) -cne $before[$key]) { throw "Portable setup changed $key" } }
if (Test-Path -LiteralPath $default) { throw "Portable setup ignored /D and created default directory: $default" }
if (Test-Path -LiteralPath (Join-Path $target 'DescriptionIcons')) { throw 'Portable setup contains unused DescriptionIcons.' }
foreach ($relative in @('FBE.exe','FBEConvertCLI.exe','portable.ini','languages.txt','root_genres.xml','genres.librusec.txt','genres.rus.librusec.txt','Dict/sources.json')) {
    $actual = Join-Path $target $relative
    if (-not (Test-Path -LiteralPath $actual -PathType Leaf)) { throw "Missing installed $relative in $target" }
    if ($relative -ne 'portable.ini' -and (Get-FileHash -LiteralPath $actual).Hash -ne (Get-FileHash -LiteralPath (Join-Path $inputPath $relative)).Hash) { throw "Installed file differs: $relative" }
}
foreach ($name in $obsoleteConverters + $obsoleteRootPlugins) {
    if (Test-Path -LiteralPath (Join-Path $target $name)) { throw "Portable upgrade left the obsolete runtime file $name" }
}
foreach ($name in $defaultPlugins) {
    $expectedHash = (Get-FileHash -LiteralPath (Join-Path $inputPath "Plugins/$name")).Hash
    if ((Get-FileHash -LiteralPath (Join-Path $target "Plugins/$name")).Hash -cne $expectedHash) {
        throw "Portable upgrade installed an incorrect plug-in: $name"
    }
}
if ((Get-FileHash -LiteralPath $userAsset).Hash -cne $userHash) { throw 'Portable upgrade changed an existing user setting' }
if (Test-Path -LiteralPath (Join-Path $target 'uninst.exe')) { throw 'Portable setup created an uninstaller' }
$stdout = Join-Path $testRoot 'paths.json'; $stderr = Join-Path $testRoot 'paths.err'
$process = Start-Process -FilePath (Join-Path $target 'FBE.exe') -ArgumentList '--print-runtime-paths' -WorkingDirectory $target -Wait -PassThru -WindowStyle Hidden -RedirectStandardOutput $stdout -RedirectStandardError $stderr
if ($process.ExitCode -ne 0) { throw "Portable FBE exited $($process.ExitCode)" }
$paths = Get-Content -Raw -Encoding UTF8 $stdout | ConvertFrom-Json
if ($paths.mode -ne 'Portable' -or $paths.registryPersistenceAllowed -or -not $paths.dataRoot.StartsWith($target, [StringComparison]::OrdinalIgnoreCase)) { throw 'Unexpected portable runtime paths' }
$defaultRoot = Join-Path $testRoot 'default-case'
New-Item -ItemType Directory -Path $defaultRoot | Out-Null
$defaultSetup = Join-Path $defaultRoot 'setup.exe'; Copy-Item -LiteralPath $setup -Destination $defaultSetup
$process = Start-Process -FilePath $defaultSetup -ArgumentList '/S /PORTABLE' -Wait -PassThru -WindowStyle Hidden
if ($process.ExitCode -ne 0) { throw "Default portable setup exited $($process.ExitCode)" }
$defaultTarget = Join-Path $defaultRoot $defaultName
if (-not (Test-Path -LiteralPath (Join-Path $defaultTarget 'FBE.exe') -PathType Leaf)) { throw 'Portable setup without /D did not use its default directory' }
foreach($key in $keys) { if ((Snapshot $key) -cne $before[$key]) { throw "Default portable setup changed $key" } }
Write-Host "Portable setup respected /D and installed verified assets: $testRoot"
