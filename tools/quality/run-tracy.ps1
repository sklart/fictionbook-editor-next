[CmdletBinding()]
param([switch]$UseExistingBuild, [ValidateRange(1,10)][int]$Repeats = 1)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$output = Join-Path $root 'out/tracy/Release'
$run = (New-Item -ItemType Directory -Force (Join-Path $root ('out/tracy/results/' + [Guid]::NewGuid().ToString('N')))).FullName
if (!$UseExistingBuild) {
    & pwsh -NoLogo -NoProfile -File (Join-Path $root 'tools/build/build.ps1') -EnableTracy
    if ($LASTEXITCODE) { throw "Tracy build failed ($LASTEXITCODE)." }
}
$manifest = Get-Content -LiteralPath (Join-Path $output 'fbe-tracy.json') -Raw | ConvertFrom-Json
$binary = Join-Path $output 'FBE.exe'
$client = Join-Path $output 'FbeTracyClient.dll'
if ($manifest.mode -ne 'tracy' -or $manifest.publishable -or
    (Get-FileHash -LiteralPath $binary).Hash -cne ($manifest.modules | Where-Object path -eq 'FBE.exe').sha256 -or
    (Get-FileHash -LiteralPath $client).Hash -cne $manifest.toolchain.clientSha256) {
    throw 'The Tracy editor or shared client differs from the diagnostic manifest.'
}
$head = & git -C $root rev-parse HEAD
$changes = @(& git -C $root -c diff.ignoreSubmodules=all status --porcelain -- src runtime tools/msbuild)
if ($LASTEXITCODE -or $manifest.commit -cne $head -or $manifest.sourceChanges.Count -or $changes.Count) {
    throw 'Tracy build requires the same clean, committed revision.'
}
$cli = & (Join-Path $PSScriptRoot 'prepare-tool.ps1') -Tool tracy-tools
$sizes = @('text-1mib','text-5mib','text-10mib')
$corpus = Join-Path $run 'corpus'
& python (Join-Path $root 'tools/perf/generate-large-text-corpus.py') $corpus --sizes 1 5 10
if ($LASTEXITCODE) { throw 'Synthetic Tracy corpus generation failed.' }
& (Join-Path $root 'tools/perf/run-large-text-benchmark.ps1') -FbeExe $binary -CorpusDirectory $corpus -OutputDirectory (Join-Path $run 'samples') `
    -Scenario workload -RoundtripOnly -Repeats $Repeats -Fixture $sizes -TracyCliDirectory $cli
foreach ($size in $sizes) {
    $traces = @(Get-ChildItem -LiteralPath (Join-Path $run "samples/$size") -Recurse -Filter 'profile.tracy')
    if ($traces.Count -ne $Repeats) { throw "Missing $size capture. Expected $Repeats, recorded $($traces.Count)." }
}
@{schemaVersion=1;status='PASS';revision=$head;tracy=$manifest.toolchain.version;fixtures=$sizes;repeats=$Repeats} |
    ConvertTo-Json | Set-Content -LiteralPath (Join-Path $run 'summary.json') -Encoding utf8
Write-Host "Tracy artifacts: $run"
