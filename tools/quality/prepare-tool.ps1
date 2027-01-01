[CmdletBinding()]
param(
    [Parameter(Mandatory)]
    [ValidateSet('llvm','cppcheck','osv','tracy-tools','tracy-source')]
    [string]$Tool
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '../build/ArtifactTasks.ps1')
if (!(Test-FbeArtifactEntryActive -Kind Package -Arguments $PSBoundParameters)) {
    Invoke-FbeArtifactEntry -Path $PSCommandPath -Arguments $PSBoundParameters -Kind Package
    exit $LASTEXITCODE
}
$root = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$lock = Get-Content -Raw (Join-Path $PSScriptRoot 'toolchain.json') | ConvertFrom-Json -AsHashtable
$item = $lock[$Tool]
$cache = Join-Path $root 'out/tools/engineering-quality'
Assert-FbeArtifactPath $cache
[IO.Directory]::CreateDirectory($cache) | Out-Null
if ($Tool -eq 'osv') {
    $asset = Join-Path $cache $item.asset
    if (-not (Test-Path -LiteralPath $asset -PathType Leaf)) {
        $download = "$asset.$PID.download"
        try {
            Write-Host "Downloading pinned $Tool $($item.version) from GitHub Releases."
            & curl.exe -fsSL --connect-timeout 30 --max-time 1200 --retry 2 --retry-max-time 1800 -o $download $item.url
            if ($LASTEXITCODE -or (Get-FileHash -LiteralPath $download).Hash -ine $item.sha256) {
                throw "Could not obtain the pinned $Tool asset with the expected SHA-256."
            }
            Move-Item -LiteralPath $download -Destination $asset
        } finally {
            if (Test-Path -LiteralPath $download) { Remove-Item -LiteralPath $download }
        }
    }
    if ((Get-FileHash -LiteralPath $asset).Hash -ine $item.sha256) {
        throw "Invalid cached $Tool asset SHA-256: $asset"
    }
    return $asset
}

$directoryName = "$Tool-$($item.version)"
if ($Tool -eq 'llvm') { $directoryName += "-$($item.sha256.Substring(0,12))" }
$destination = Join-Path $cache $directoryName
$stamp = Join-Path $destination '.asset-sha256'
if ((Test-Path -LiteralPath $stamp) -and (Get-Content -Raw -LiteralPath $stamp).Trim() -eq $item.sha256) {
    if ($Tool -eq 'cppcheck' -and !(Test-Path -LiteralPath (Join-Path $destination 'cppcheck-core.dll'))) {
        Move-Item -LiteralPath (Join-Path $destination 'cppcheckcore.dll') -Destination (Join-Path $destination 'cppcheck-core.dll')
    }
    return $destination
}
if (Test-Path -LiteralPath $destination) { throw "Incomplete extraction retained for inspection: $destination" }
$policy = Get-FbeArtifactPolicy
$finalDestination = $destination
$destination = Join-Path $env:TEMP $directoryName
$legacyAsset = Join-Path $cache $item.asset
$cacheLock = Enter-FbeArtifactLock (Join-Path $policy.Paths.Cache '.use.lock')
try {
    if (Test-Path -LiteralPath $stamp -PathType Leaf) {
        if ((Get-Content -Raw -LiteralPath $stamp).Trim() -eq $item.sha256) { return $finalDestination }
        throw "Unexpected tool cache identity: $stamp"
    }
    $cachedAsset = Join-Path $policy.Paths.Cache ('fbe-cache-' + $item.sha256 + '-' + $item.asset)
    Assert-FbeArtifactPath $cachedAsset
    if (Test-Path -LiteralPath $cachedAsset -PathType Leaf) { $asset = $cachedAsset }
    elseif (Test-Path -LiteralPath $legacyAsset -PathType Leaf) { $asset = $legacyAsset }
    else {
        $asset = Join-Path $env:TEMP $item.asset
        Write-Host "Downloading pinned $Tool $($item.version) from GitHub Releases."
        & curl.exe -fsSL --connect-timeout 30 --max-time 1200 --retry 2 --retry-max-time 1800 -o $asset $item.url
        if ($LASTEXITCODE) { throw "Could not obtain the pinned $Tool asset." }
    }
    if ((Get-FileHash -LiteralPath $asset).Hash -ine $item.sha256) {
        throw "Invalid pinned $Tool asset SHA-256: $asset"
    }
    if ($asset -eq $cachedAsset) { [IO.File]::SetLastWriteTimeUtc($asset, [DateTime]::UtcNow) }
    if ($asset.StartsWith($env:TEMP + [IO.Path]::DirectorySeparatorChar, [StringComparison]::OrdinalIgnoreCase)) {
        $assetSize = (Get-Item -LiteralPath $asset).Length
        if ($assetSize -le $policy.Limits.CacheBytes) {
            Limit-FbeArtifactFiles $policy.Paths.Cache 'fbe-cache-*' ($policy.Limits.CacheBytes - $assetSize) 0
            Move-Item -LiteralPath $asset -Destination $cachedAsset -ErrorAction Stop
            $asset = $cachedAsset
        }
    }
    New-Item -ItemType Directory -Path $destination | Out-Null
    Write-Host "Extracting verified $Tool $($item.version) to $destination."
    if ($Tool -in 'llvm','cppcheck') {
        $seven = Get-Command 7z.exe -ErrorAction SilentlyContinue | Select-Object -First 1 -ExpandProperty Source
        if (-not $seven) { $seven = Join-Path $env:ProgramFiles '7-Zip/7z.exe' }
    }
    if ($Tool -eq 'llvm') {
        # Inbox bsdtar can reject the large Zstandard window used by LLVM.
        $tar = $null
        try {
            & $seven x $asset "-o$destination" -y | Out-Host
            if ($LASTEXITCODE) { throw 'LLVM Zstandard decompression failed.' }
            $archives = @(Get-ChildItem -LiteralPath $destination -Filter '*.tar' -File)
            if ($archives.Count -ne 1) { throw 'Expected one LLVM tar archive after decompression.' }
            $tar = $archives[0].FullName
            & tar.exe -xf $tar -C $destination --strip-components=1
            if ($LASTEXITCODE) { throw 'LLVM tar extraction failed.' }
        } finally {
            if ($tar -and (Test-Path -LiteralPath $tar -PathType Leaf)) { Remove-Item -LiteralPath $tar }
        }
    } elseif ($Tool -eq 'cppcheck') {
        # Use the CAB as a portable archive. Neither msiexec nor the GUI starts.
        & $seven e $asset Cppcheck.cab "-o$destination" -y | Out-Host
        if ($LASTEXITCODE) { throw 'Cppcheck CAB extraction failed.' }
        & $seven e (Join-Path $destination 'Cppcheck.cab') '*.cfg' '*.xml' 'cppcheck.exe' '*.dll' '*.dll_amd64.*' 'LICENSE*' 'COPYING*' "-o$destination" -y | Out-Host
        if ($LASTEXITCODE) { throw 'Cppcheck portable file extraction failed.' }
        $cfg = (New-Item -ItemType Directory -Path (Join-Path $destination 'cfg')).FullName
        $platforms = (New-Item -ItemType Directory -Path (Join-Path $destination 'platforms')).FullName
        foreach ($file in Get-ChildItem -LiteralPath $destination -File) {
            if ($file.Extension -eq '.cfg') { Move-Item -LiteralPath $file.FullName -Destination $cfg }
            if ($file.Extension -eq '.xml') { Move-Item -LiteralPath $file.FullName -Destination $platforms }
            if ($file.Name -match '^(.+\.dll)_amd64\.') {
                Copy-Item -LiteralPath $file.FullName -Destination (Join-Path $destination $Matches[1])
            }
        }
        # The MSI cabinet identifier omits the hyphen from the installed filename.
        Move-Item -LiteralPath (Join-Path $destination 'cppcheckcore.dll') -Destination (Join-Path $destination 'cppcheck-core.dll')
    } elseif ($Tool -eq 'tracy-tools') {
        Expand-Archive -LiteralPath $asset -DestinationPath $destination
    } else {
        & tar.exe -xf $asset -C $destination --strip-components=1
        if ($LASTEXITCODE) { throw "$Tool archive extraction failed." }
    }
    $item.sha256 | Set-Content -LiteralPath (Join-Path $destination '.asset-sha256') -Encoding ascii
    Assert-FbeArtifactPath $finalDestination
    Move-Item -LiteralPath $destination -Destination $finalDestination -ErrorAction Stop
    return $finalDestination
} finally { $cacheLock.Dispose() }
