<# Terminate only the isolated writer after two recovery snapshots and verify startup restore. #>
[CmdletBinding()]
param([Parameter(Mandatory)][string]$FbeExe, [ValidateRange(30,180)][int]$TimeoutSeconds = 90, [switch]$BeforeCommit)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
$iso = New-IsolatedFbeRuntime -FbeExe $FbeExe -Name 'binary-recovery-restart'
$names = @('FBE_NEXT_TEST_MODE','FBE_NEXT_TEST_SCENARIO','FBE_NEXT_SCRIPT_API_ROOT','FBE_NEXT_TEST_BINARY_RECOVERY','FBE_NEXT_TEST_RECOVERY_PRECOMMIT','FBE_NEXT_TEST_EXPECTED_BINARY')
$old = @{}; foreach ($name in $names) { $old[$name] = [Environment]::GetEnvironmentVariable($name, 'Process') }
$passed = $false; $writer = $null
try {
    $null = New-IsolatedFbeSettingsSeed -Isolation $iso -StartupScriptsDirectory (Join-Path $iso.Root 'ProbeScripts')
    $fixture = Join-Path $iso.Root 'input.fb2'; $report = Join-Path $iso.Root 'create.txt'; $verify = Join-Path $iso.Root 'verify.txt'
    $xml = '<?xml version="1.0" encoding="utf-8"?><FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0"><description><title-info><genre>prose</genre><author><nickname>Tester</nickname></author><book-title>Before</book-title><lang>en</lang></title-info><document-info><author><nickname>Tester</nickname></author><date value="2026-01-01">2026-01-01</date><id>binary-restart</id><version>1.0</version></document-info></description><body><section><p>Before</p></section></body><binary id="probe.bin" content-type="application/octet-stream">AQIDBA==</binary></FictionBook>'
    [IO.File]::WriteAllText($fixture, $xml, [Text.UTF8Encoding]::new($false)); $originalHash = (Get-FileHash -LiteralPath $fixture -Algorithm SHA256).Hash
    [IO.File]::WriteAllText((Join-Path $iso.Root 'first.js'), 'function Run(){document.getElementById("fbw_body").getElementsByTagName("P")[0].innerText="Edited";}', [Text.UTF8Encoding]::new($false))
    $binary = @'
function Run(){var n=new ActiveXObject("Msxml2.DOMDocument.6.0");n.loadXML("<data/>");n.documentElement.dataType="bin.base64";n.documentElement.text="CQgHBg==";var all=document.all.binobj.getElementsByTagName("DIV");for(var i=0;i<all.length;i++){if(all[i].all.id.value=="probe.bin"){all[i].base64data=n.documentElement.nodeTypedValue;return;}}throw new Error("binary missing");}
function CompatResult(){var all=document.all.binobj.getElementsByTagName("DIV");for(var i=0;i<all.length;i++){if(all[i].all.id.value=="probe.bin"){var n=new ActiveXObject("Msxml2.DOMDocument.6.0");n.loadXML("<data/>");n.documentElement.dataType="bin.base64";n.documentElement.nodeTypedValue=all[i].base64data;return String(n.documentElement.text).replace(/\s/g,"")==="CQgHBg=="?"PASS":"FAIL";}}return "FAIL";}
'@
    [IO.File]::WriteAllText((Join-Path $iso.Root 'binary.js'), $binary, [Text.UTF8Encoding]::new($false))
    [IO.File]::WriteAllText((Join-Path $iso.Root 'noop.js'), 'function Run(){}', [Text.UTF8Encoding]::new($false))
    $env:FBE_NEXT_TEST_MODE='1'; $env:FBE_NEXT_TEST_SCENARIO='recovery-binary-crash-create'; $env:FBE_NEXT_SCRIPT_API_ROOT=$iso.Root; $env:FBE_NEXT_TEST_BINARY_RECOVERY='1'
    $marker=Join-Path $iso.Root 'precommit-ready.txt'
    $env:FBE_NEXT_TEST_RECOVERY_PRECOMMIT=if($BeforeCommit){$marker}else{$null}
    $expectedBytes=if($BeforeCommit){'AQIDBA=='}else{'CQgHBg=='}
    $env:FBE_NEXT_TEST_EXPECTED_BINARY=$expectedBytes
    $writer=Start-Process $iso.Exe -WorkingDirectory $iso.Root -ArgumentList @('--portable','-b',$report,$fixture) -WindowStyle Hidden -PassThru
    $deadline=[DateTime]::UtcNow.AddSeconds($TimeoutSeconds); $ready=$false
    while ([DateTime]::UtcNow -lt $deadline) {
        $writer.Refresh(); if ($writer.HasExited) { throw "Writer exited before termination: $($writer.ExitCode)" }
        if ($BeforeCommit -and (Test-Path -LiteralPath $marker)) { $ready=$true; break }
        if (-not $BeforeCommit -and (Test-Path -LiteralPath $report) -and (Get-Content -LiteralPath $report -Raw) -match '(?m)^crash-ready=1\r?$') { $ready=$true; break }
        Start-Sleep -Milliseconds 200
    }
    if (-not $ready) { throw 'Writer did not reach the requested termination point.' }
    $state=Get-Content -LiteralPath $report -Raw
    $required=if($BeforeCommit){@('first-written=1')}else{@('first-written=1','binary-changed=1 second-written=1','noop-no-extra-write=1','crash-ready=1')}
    foreach($expected in $required) { if ($state -notmatch [regex]::Escape($expected)) { throw "Writer report missing $expected`: $state" } }
    $snapshot=Join-Path $iso.DataPath 'Recovery\Recovery.fb2'
    $doc=New-Object -ComObject Msxml2.DOMDocument.6.0; $doc.async=$false; $doc.resolveExternals=$false
    if (-not $doc.load($snapshot)) { throw 'Pre-termination recovery snapshot is invalid.' }
    $node=$doc.selectSingleNode('//*[local-name()="binary" and @id="probe.bin"]')
    if (-not $node -or ($node.text -replace '\s','') -ne $expectedBytes) { throw 'Pre-termination recovery snapshot contains unexpected bytes.' }
    $evidence=Join-Path $PSScriptRoot $(if($BeforeCommit){'../../out/tests/binary-recovery-precommit'}else{'../../out/tests/binary-recovery-restart'}); New-Item -ItemType Directory -Path $evidence -Force | Out-Null
    if ($BeforeCommit) {
        $temporary=@(Get-ChildItem -LiteralPath (Split-Path $snapshot) -File -Filter 'fbr*.tmp')
        if ($temporary.Count -ne 1 -or -not $doc.load($temporary[0].FullName)) { throw 'Flushed temporary recovery is missing or invalid.' }
        $next=$doc.selectSingleNode('//*[local-name()="binary" and @id="probe.bin"]')
        if (-not $next -or ($next.text -replace '\s','') -ne 'CQgHBg==') { throw 'Temporary recovery does not contain newer bytes.' }
        Copy-Item -LiteralPath $temporary[0].FullName -Destination (Join-Path $evidence 'temporary.fb2') -Force
    }
    Copy-Item -LiteralPath $snapshot -Destination (Join-Path $evidence 'snapshot.fb2') -Force
    Copy-Item -LiteralPath $report -Destination (Join-Path $evidence 'create.txt') -Force
    Stop-Process -Id $writer.Id -Force -ErrorAction Stop; $writer.WaitForExit(); $writer=$null
    $env:FBE_NEXT_TEST_SCENARIO='normal-recovery-verify'
    $reader=Start-Process $iso.Exe -WorkingDirectory $iso.Root -ArgumentList @('--portable','-b',$verify) -WindowStyle Hidden -PassThru
    $code=Wait-IsolatedFbeProcess -Process $reader -Isolation $iso -Scenario 'binary-recovery-restart-verify' -Report $verify -TimeoutSeconds $TimeoutSeconds
    $result=if(Test-Path -LiteralPath $verify){Get-Content -LiteralPath $verify -Raw}else{'<missing>'}; Write-Host $result
    foreach($expected in @('identity=1','dirty=1','retained=1','binary-restored=1','prior-edit-restored=1')) { if ($code -ne 0 -or $result -notmatch [regex]::Escape($expected)) { throw "Restored document failed $expected`: $result" } }
    if ((Get-FileHash -LiteralPath $fixture -Algorithm SHA256).Hash -ne $originalHash) { throw 'Original book changed during recovery.' }
    $leftovers=@(Get-ChildItem -LiteralPath (Split-Path $snapshot) -File -Filter 'fbr*.tmp' -ErrorAction SilentlyContinue)
    Write-Host "remaining-temporary-files=$($leftovers.Count)"
    Copy-Item -LiteralPath $verify -Destination (Join-Path $evidence 'verify.txt') -Force
    [IO.File]::WriteAllText((Join-Path $evidence 'sha256.txt'), "exe=$((Get-FileHash -LiteralPath $iso.Exe -Algorithm SHA256).Hash)`nsnapshot=$((Get-FileHash -LiteralPath (Join-Path $evidence 'snapshot.fb2') -Algorithm SHA256).Hash)`noriginal=$originalHash`nremaining-temporary-files=$($leftovers.Count)`n", [Text.UTF8Encoding]::new($false))
    $passed=$true; Write-Host "Binary recovery survived forced termination and startup restore (before commit=$BeforeCommit)."
} finally {
    if ($writer) { $writer.Refresh(); if (-not $writer.HasExited) { Stop-Process -Id $writer.Id -Force -ErrorAction SilentlyContinue } }
    foreach ($name in $names) { [Environment]::SetEnvironmentVariable($name, $old[$name], 'Process') }
    Complete-IsolatedFbeRuntime -Isolation $iso -Passed $passed
}
