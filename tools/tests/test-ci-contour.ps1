$ErrorActionPreference = 'Stop'
$classifier = Join-Path $PSScriptRoot '../build/Get-CiContour.ps1'
$cases = @(
    @{ event = 'pull_request'; expected = 'DOCUMENTATION'; paths = @('README.md', 'docs/development.md') }
    @{ event = 'push'; expected = 'DOCUMENTATION'; paths = @('CHANGELOG.md') }
    @{ event = 'pull_request'; expected = 'STANDARD'; paths = @() }
    @{ event = 'pull_request'; expected = 'STANDARD'; paths = @('README.md', 'src/fbe/search.cpp') }
    @{ event = 'pull_request'; expected = 'STANDARD'; paths = @('docs/spec.json') }
    @{ event = 'pull_request'; expected = 'STANDARD'; paths = @("docs/line`nbreak.md") }
    @{ event = 'push'; expected = 'FULL'; ref = 'tag'; paths = @('README.md') }
    @{ event = 'schedule'; expected = 'FULL'; paths = @('README.md') }
)
foreach ($path in @('runtime/Help/ru/index.html', 'docs/scripting-api.md', 'docs/reference/conversion.md', 'docs/release-notes/v3.md',
    'runtime/Scripts/example.js', 'runtime/sample.html', 'localization/ui.json', 'src/fbe/search.cpp',
    'third_party/libheif', 'packaging/layout.json', 'tools/build/build.ps1', 'tools/tests/case.ps1',
    '.github/workflows/build.yml', 'tools/quality/toolchain.json', 'unknown.data')) {
    $cases += @{ event = 'pull_request'; expected = 'STANDARD'; paths = @($path) }
}
foreach ($mode in @('FAST','STANDARD','FULL','DIAGNOSTIC')) {
    $cases += @{ event = 'workflow_dispatch'; expected = $mode; requested = $mode }
}
foreach ($case in $cases) {
    $arguments = @{ EventName=$case.event; RefType=$case.ref; ChangedPath=@($case.paths) }
    if ($case.requested) { $arguments.Requested = $case.requested }
    $mode = & $classifier @arguments
    if ($mode -cne $case.expected) { throw "Expected $($case.expected), got $mode for $($case.event): $($case.paths -join ', ')" }
}
"CI contour selection: $($cases.Count) cases passed."
