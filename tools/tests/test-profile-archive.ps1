[CmdletBinding()]
param([switch]$RollbackReportOnly)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
. (Join-Path $root 'tools/build/Import-VsDevEnvironment.ps1') -Arch x86 -HostArch x64 -PlatformToolset v143 -VcVarsVersion 14.44
$build = (New-Item -ItemType Directory -Force -Path (Join-Path $root 'out/tests/profile-archive')).FullName
$fixture = (New-Item -ItemType Directory -Path (Join-Path $build ([guid]::NewGuid().ToString('N')))).FullName
$exe = Join-Path $fixture 'profile-archive-test.exe'
$archive = Join-Path $root 'build/libarchive/install/Release'
$sources = @(
    (Join-Path $PSScriptRoot 'profile-archive-test.cpp')
    (Join-Path $root 'src/fbe/settings/ProfileArchive.cpp')
    (Join-Path $root 'src/fbe/scripts/ScriptCardBlock.cpp')
)
& cl.exe /nologo /EHsc /std:c++17 /MT /utf-8 /Zc:wchar_t- /DUNICODE /D_UNICODE /DWIN32 /DLIBARCHIVE_STATIC /W4 /WX `
    "/I$root/src/fbe" "/external:I$root/third_party/wtl" "/external:I$archive/include" /external:W0 $sources "/Fo$fixture\\" "/Fe$exe" `
    /link (Join-Path $archive 'lib/archive.lib') (Join-Path $root 'build/zlib/install/Release/lib/zs.lib') `
    bcrypt.lib comsupp.lib oleaut32.lib shell32.lib shlwapi.lib xmllite.lib
if ($LASTEXITCODE) { throw 'Profile ZIP native test compilation failed.' }
$testArguments = @($fixture)
if ($RollbackReportOnly) { $testArguments += '--rollback-report' }
$junction = Join-Path $fixture 'linked-directory'
if (!$RollbackReportOnly) {
    $target = (New-Item -ItemType Directory -Path (Join-Path $fixture 'junction-target')).FullName
    New-Item -ItemType Junction -Path $junction -Target $target | Out-Null
}
try {
    & $exe @testArguments
    if ($LASTEXITCODE) { throw "Profile ZIP native test failed. Fixture: $fixture" }
} finally {
    if (!$RollbackReportOnly) {
        # Delete only the generated junction entry. Its target remains in the fixture.
        [IO.Directory]::Delete($junction)
    }
}
