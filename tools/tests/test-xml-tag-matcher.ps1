[CmdletBinding()]
param([ValidateSet('Win32','x64')][string]$Platform = 'Win32')
$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$arch = if ($Platform -eq 'x64') { 'x64' } else { 'x86' }
$outputPrefix = if ($Platform -eq 'x64') { 'out/x64' } else { 'out' }
& (Join-Path $repoRoot 'tools\build\Import-VsDevEnvironment.ps1') -Arch $arch -HostArch x64
$outDir = Join-Path $repoRoot "$outputPrefix/tests"
New-Item -ItemType Directory -Force -Path $outDir | Out-Null
$exe = Join-Path $outDir 'xml-tag-matcher-test.exe'
& cl.exe /nologo /EHsc /std:c++17 /MT /I"$repoRoot\src\fbe" /c /Fo"$outDir\xml-tag-matcher-test.obj" "$PSScriptRoot\xml-tag-matcher-test.cpp"
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& cl.exe /nologo /EHsc /std:c++17 /MT /I"$repoRoot\src\fbe" /c /Fo"$outDir\xml-tag-matcher-core.obj" "$repoRoot\src\fbe\XmlTagMatcher.cpp"
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& link.exe /nologo /SUBSYSTEM:CONSOLE /OUT:$exe "$outDir\xml-tag-matcher-test.obj" "$outDir\xml-tag-matcher-core.obj"
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& $exe
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
Write-Host 'XML tokenizer/matcher unit tests passed.'
