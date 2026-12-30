$ErrorActionPreference='Stop'
$launcher=Get-Content -Raw (Join-Path $PSScriptRoot '../tests/test-fbe-scripting-clipboard-ole-ci.ps1')
$tokens=$null;$errors=$null
$ast=[Management.Automation.Language.Parser]::ParseInput($launcher,[ref]$tokens,[ref]$errors)
if($errors.Count){throw ($errors -join "`n")}
$assignment=$ast.Find({param($n) $n -is [Management.Automation.Language.AssignmentStatementAst] -and $n.Left.Extent.Text -eq '$worker'},$true)
if(!$assignment){throw 'Worker assignment not found'}
$worker=$assignment.Right.Expression.Value.Replace('@@SID@@','test').Replace('@@PROBE@@','$false')
$worker=$worker -replace '(?m)^    if \(\[Security\.Principal\.WindowsIdentity\].*?\r?\n',''
$worker=$worker -replace '(?s)        Add-Type -TypeDefinition @"\r?\n.*?\r?\n"@\r?\n        \$station=\[FbePrivateClipboardStation\]::Name\(\)','        $station=''mock-private'''
$null=[Management.Automation.Language.Parser]::ParseInput($worker,[ref]$tokens,[ref]$errors)
if($errors.Count -or $worker -match 'GetCurrent\(\)|Add-Type -TypeDefinition'){throw 'Worker mock isolation failed.'}
$root=Join-Path ([IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../../out'))) ('clipboard-worker-mock-'+[guid]::NewGuid().ToString('N'))
try {
    New-Item -ItemType Directory -Force (Join-Path $root 'tools/tests'),(Join-Path $root 'build'),(Join-Path $root 'runtime') | Out-Null
    # The worker hashes this disposable input. None of the mock stubs runs it.
    $runtimeFixture=Join-Path $root 'runtime/FBE.exe'
    [IO.File]::WriteAllBytes($runtimeFixture, [byte[]](0x46,0x42,0x45,0x2d,0x6d,0x6f,0x63,0x6b))
    $fixtureHash=(Get-FileHash -LiteralPath $runtimeFixture -Algorithm SHA256).Hash
    $summaryPath=Join-Path $root 'evidence/clipboard-summary.json'
    function Read-MockClipboardSummary {
        $summary=Get-Content -Raw -LiteralPath $summaryPath | ConvertFrom-Json
        if($summary.executableSha256 -cne $fixtureHash){throw 'Clipboard summary does not match the mock runtime fixture.'}
        return $summary
    }
    Set-Content -LiteralPath (Join-Path $root 'worker.ps1') -Value $worker
    Set-Content -LiteralPath (Join-Path $root 'test-fbe-scripting-stage3c.ps1') -Value 'if($env:FBE_MOCK_STAGE_FAIL -eq ''1''){throw ''stage failed''}'
    Set-Content -LiteralPath (Join-Path $root 'tools/tests/test-fbe-native-copy-paste-runtime.ps1') -Value @'
if($env:FBE_MOCK_NATIVE_FAIL -eq '1'){throw 'native failed'}
$destination=Join-Path $PSScriptRoot '../../build/community-native-copy-mock'
New-Item -ItemType Directory -Force $destination | Out-Null
$cases=if(Test-Path (Join-Path $PSScriptRoot '../../full-native-matrix')) {
    @('char','word','paragraph','within','between','section','formatted','repeat','cross-source','cross-target')
} else { @('word','formatted') }
foreach($case in $cases){'result=PASS' | Set-Content (Join-Path $destination ($case+'.txt'))}
'@
    Set-Content -LiteralPath (Join-Path $root 'tools/tests/test-fbe-html-paste-runtime.ps1') -Value '# Stub for the full native matrix.'
    Set-Content -LiteralPath (Join-Path $root 'tools/tests/test-named-palette-core-runtime.ps1') -Value @'
param([string]$FbeExe,[switch]$CodeClipboardOnly)
if(!$CodeClipboardOnly -or $env:FBE_MOCK_THEME_CODE_FAIL -eq '1'){throw 'theme code failed'}
'@
    foreach($case in @(@{stage='0';native='0';result='PASS'},@{stage='1';native='0';result='FAIL'},@{stage='0';native='1';result='FAIL'})) {
        $env:FBE_MOCK_STAGE_FAIL=$case.stage;$env:FBE_MOCK_NATIVE_FAIL=$case.native
        & (Join-Path $PSHOME 'pwsh.exe') -NoProfile -File (Join-Path $root 'worker.ps1')
        $workerExit=$LASTEXITCODE
        $expectedExit=if($case.result -eq 'PASS'){0}else{1}
        if($workerExit -ne $expectedExit){throw "Unexpected mock worker exit: $workerExit (expected $expectedExit)."}
        $actual=(Get-Content -Raw (Join-Path $root 'finished.txt')).Trim()
        $summary=Read-MockClipboardSummary
        if($actual -cne $case.result -or $summary.stage3c -cne $(if($case.stage -eq '0'){'PASS'}else{'FAIL'}) -or $summary.nativeCopyPaste -cne $(if($case.native -eq '0'){'PASS'}else{'FAIL'})){throw 'Worker failed to preserve independent scenario outcomes.'}
        Write-Host "Stage3C=$($summary.stage3c), native Copy/Paste=$($summary.nativeCopyPaste), exit=$workerExit"
    }
    New-Item -ItemType File -Path (Join-Path $root 'full-native-matrix') | Out-Null
    $env:FBE_MOCK_STAGE_FAIL='0';$env:FBE_MOCK_NATIVE_FAIL='0'
    foreach($expected in @('PASS','FAIL')) {
        $env:FBE_MOCK_THEME_CODE_FAIL=if($expected -eq 'FAIL'){'1'}else{'0'}
        & (Join-Path $PSHOME 'pwsh.exe') -NoProfile -File (Join-Path $root 'worker.ps1')
        $workerExit=$LASTEXITCODE
        $expectedExit=if($expected -eq 'PASS'){0}else{1}
        if($workerExit -ne $expectedExit){throw "Unexpected mock worker exit: $workerExit (expected $expectedExit)."}
        $actual=(Get-Content -Raw (Join-Path $root 'finished.txt')).Trim()
        $summary=Read-MockClipboardSummary
        if($actual -cne $expected -or $summary.themeCodeClipboard -cne $expected -or
            $summary.stage3c -cne 'PASS' -or $summary.nativeCopyPaste -cne 'PASS'){throw 'Worker did not propagate the independent Theme Designer result.'}
        Write-Host "Full matrix Theme Designer=$($summary.themeCodeClipboard), exit=$workerExit"
    }
    $env:FBE_MOCK_THEME_CODE_FAIL='0'
    $finishedPath=Join-Path $root 'finished.txt'
    Remove-Item -LiteralPath $runtimeFixture,$summaryPath,$finishedPath
    & (Join-Path $PSHOME 'pwsh.exe') -NoProfile -File (Join-Path $root 'worker.ps1')
    $workerExit=$LASTEXITCODE
    if($workerExit -ne 1 -or (Get-Content -Raw -LiteralPath $finishedPath).Trim() -cne 'FAIL' -or
        (Test-Path -LiteralPath $summaryPath)){throw 'A missing mock runtime must fail without a provenance summary.'}
    Write-Host "Missing runtime fixture, exit=$workerExit"
    Write-Host "Mock runtime SHA-256: $fixtureHash"
    Write-Host 'Clipboard worker independent outcomes and evidence: PASS (mock only)'
} finally {
    Remove-Item Env:FBE_MOCK_STAGE_FAIL,Env:FBE_MOCK_NATIVE_FAIL,Env:FBE_MOCK_THEME_CODE_FAIL -ErrorAction SilentlyContinue
    if(Test-Path -LiteralPath $root){Remove-Item -LiteralPath $root -Recurse -Force}
}
exit 0
