<# Exercises the non-COM XML scripting backend through the real editor. #>
[CmdletBinding()]
param(
    [string]$FbeExe,
    [int]$TimeoutSeconds = 90,
    [switch]$HiddenDesktop,
    [switch]$ClassicOnly
)

$ErrorActionPreference = 'Stop'
if(-not $FbeExe){$FbeExe=Join-Path $PSScriptRoot '..\..\out\Release\FBE.exe'}
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
$FbeExe = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($FbeExe)
if(-not (Test-Path -LiteralPath $FbeExe -PathType Leaf)) { throw "Не найден FBE: $FbeExe" }
$isolation=New-IsolatedFbeRuntime -FbeExe $FbeExe -Name 'xml-backend' -AbandonedRuntimeSweepDone
$directory=$isolation.Root
$FbeExe=$isolation.Exe
$passed=$false
$desktop=$null
function Start-XmlEditor([string]$NativeReport,[string]$InputBook=$fixture) {
    $arguments=@('--portable','-b',$NativeReport,$InputBook)
    if ($desktop) { return $desktop.Start($FbeExe,$directory,$arguments,$null) }
    Start-Process -FilePath $FbeExe -ArgumentList $arguments -WorkingDirectory $directory -WindowStyle Hidden -PassThru
}
try {
    if ($HiddenDesktop) {
        if (-not ('FbeHiddenWindowsDesktop' -as [type])) {
            Add-Type -Path (Join-Path $PSScriptRoot 'HiddenWindowsDesktop.cs')
        }
        $desktop=[FbeHiddenWindowsDesktop]::new()
    }
    $scriptsDirectory=Join-Path $directory 'classic-287-scripts'
    $null=New-IsolatedFbeSettingsSeed -Isolation $isolation -StartupScriptsDirectory $scriptsDirectory
    $fixture = Join-Path $directory 'xml-script-backend.fb2'
    $report = Join-Path $directory 'xml-script-backend.txt'
    # The link exercises normalization without permitting Undo/Redo to replace
    # nodes retained by native history; keep it through the full history chain.
    @'
<?xml version="1.0" encoding="utf-8"?>
<FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0" xmlns:l="http://www.w3.org/1999/xlink">
  <description><title-info><genre>prose</genre><author><first-name>T</first-name><last-name>T</last-name></author><book-title>XML API</book-title><lang>en</lang></title-info><document-info><author><nickname>Tester</nickname></author><date value="2026-01-01">2026-01-01</date><id>xml-script-backend-test</id><version>1.0</version></document-info></description>
  <body><section><p id="xml-prior">XML_API_BEFORE</p><p><a l:href="#runtime.bin">binary reference</a></p></section></body><binary id="runtime.bin" content-type="application/octet-stream">AQID</binary>
</FictionBook>
'@ | Set-Content -LiteralPath $fixture -Encoding utf8
    $result=@{}
    if (!$ClassicOnly) {
        $savedMode, $savedScenario = $env:FBE_NEXT_TEST_MODE, $env:FBE_NEXT_TEST_SCENARIO
        try {
            $env:FBE_NEXT_TEST_MODE = '1'; $env:FBE_NEXT_TEST_SCENARIO = 'xml-script-backend-runtime'
            $process = Start-XmlEditor $report
            if(-not $process.WaitForExit($TimeoutSeconds * 1000)) { Stop-Process -Id $process.Id -Force; throw 'FBE не завершил XML scripting backend scenario.' }
            if($process.ExitCode -ne 0 -or -not (Test-Path -LiteralPath $report)) {
                $diagnostics = if(Test-Path -LiteralPath $report) { Get-Content -LiteralPath $report -Raw } else { '<report missing>' }
                throw "FBE XML scripting backend scenario failed: exit $($process.ExitCode).`n$diagnostics"
            }
        } finally { $env:FBE_NEXT_TEST_MODE, $env:FBE_NEXT_TEST_SCENARIO = $savedMode, $savedScenario }
        $result = @{}; foreach($line in Get-Content -LiteralPath $report) { $parts = $line -split '=', 2; if($parts.Count -eq 2) { $result[$parts[0]] = $parts[1] } }
        foreach($key in @('read', 'validate', 'invalid_rejected', 'no_op', 'memory_validate', 'memory_apply', 'memory_open', 'memory_selection', 'memory_rollback', 'memory_com_validate', 'memory_com_apply', 'memory_com_get_native', 'memory_com_get_bstr', 'apply', 'dirty', 'undo', 'undo_dirty_restored', 'redo', 'undo_second', 'redo_second', 'body', 'tree', 'history_chain', 'payload_lifetime', 'detached_history')) {
            if($result[$key] -ne '1') { throw "XML scripting backend runtime check failed: $key (value '$($result[$key])')." }
        }
        foreach($key in @('memory_selection_no_context','memory_selection_scoped_initial','memory_selection_collapsed','memory_selection_collapsed_native_text','memory_selection_collapsed_public_text','memory_selection_selected','memory_selection_native_text','memory_selection_native_html','memory_selection_public_text','memory_selection_public_html','memory_selection_state','memory_selection_context_restored','memory_selection_fault_clear')) {
            if($result[$key] -ne '1') { throw "XML selection allocation regression: $key (value '$($result[$key])')." }
            Write-Host "$key=$($result[$key])"
        }
        if($result['selection_context_initial_depth'] -ne '0' -or $result['selection_fault_initially_clear'] -ne '1') { throw 'XML selection probe was entered with pre-existing script or memory fault state.' }
        if($result['result'] -ne 'pass') { throw "XML scripting backend runtime result: $($result['result'])" }
    }
    $exeHash=(Get-FileHash -LiteralPath $FbeExe -Algorithm SHA256).Hash
    $evidence=Join-Path ([IO.Path]::GetFullPath((Join-Path $PSScriptRoot '../../out/tests/binary-store/xml-undo'))) $exeHash.Substring(0,12)
    if (Test-Path -LiteralPath $evidence) {
        $evidence += '-' + [guid]::NewGuid().ToString('N')
    }
    New-Item -ItemType Directory -Path $evidence | Out-Null
    if (!$ClassicOnly) { Copy-Item -LiteralPath $report -Destination (Join-Path $evidence 'runtime-report.txt') }
    $classicResults=[Collections.Generic.List[object]]::new()
    $classicBook=Join-Path $scriptsDirectory 'classic-287.fb2'
    $coverBytes='iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVQIHWP4z8DwHwAFgAI/ScLttAAAAABJRU5ErkJggg=='
    $coverXml='<coverpage><image l:href="#old-cover.png"/></coverpage>'
    $binaryXml=@(foreach ($name in 'old-cover.png','new-cover.png') {
        '<binary id="{0}" content-type="image/png">{1}</binary>' -f $name,$coverBytes
    }) -join ''
    $bookText=(Get-Content -LiteralPath $fixture -Raw).Replace('<lang>en</lang>',"$coverXml<lang>en</lang>").
        Replace('</FictionBook>',"$binaryXml</FictionBook>")
    [IO.File]::WriteAllText($classicBook,$bookText,[Text.UTF8Encoding]::new($true))
    $fixtureHash=(Get-FileHash -LiteralPath $classicBook).Hash
    $probe=Get-Content -LiteralPath (Join-Path $PSScriptRoot 'fixtures/classic-xml-287.js') -Raw
    foreach ($case in 'design','description','source','design-fault','source-fault') {
        $inject=$case.EndsWith('-fault')
        $view=$case.Replace('-fault','')
        $scriptPath=Join-Path $scriptsDirectory "$case-287.batch.js"
        $scriptResult=Join-Path $scriptsDirectory "$case-287-result.txt"
        $nativeReport=Join-Path $directory "$case-287-native.txt"
        $savedCopy=Join-Path $scriptsDirectory "$case-287-copy.fb2"
        $definition=$probe.Replace('"@@VIEW@@"',(ConvertTo-Json -InputObject $view -Compress)).
            Replace('"@@FAULT@@"',$(if ($inject) {'true'} else {'false'})).
            Replace('"@@BOOK@@"',(ConvertTo-Json -InputObject $classicBook -Compress)).
            Replace('"@@REPORT@@"',(ConvertTo-Json -InputObject $scriptResult -Compress)).
            Replace('"@@COPY@@"',(ConvertTo-Json -InputObject $savedCopy -Compress))
        [IO.File]::WriteAllText($scriptPath,$definition,[Text.UTF8Encoding]::new($true))
        $variables=@('FBE_NEXT_TEST_MODE','FBE_NEXT_TEST_SCENARIO','FBE_NEXT_TEST_AUTOMATION_SCRIPT','FBE_NEXT_TEST_XML_MEMORY_FAULT')
        $previous=@{}
        foreach ($variable in $variables) { $previous[$variable]=[Environment]::GetEnvironmentVariable($variable) }
        try {
            $env:FBE_NEXT_TEST_MODE='1'
            $env:FBE_NEXT_TEST_SCENARIO='document-automation-runtime'
            $env:FBE_NEXT_TEST_AUTOMATION_SCRIPT=$scriptPath
            $env:FBE_NEXT_TEST_XML_MEMORY_FAULT=if ($inject) {'discard-xml-history'} else {$null}
            $process=Start-XmlEditor $nativeReport $classicBook
            $exitCode=Wait-IsolatedFbeProcess -Process $process -Isolation $isolation -Scenario "xml-287-$case" -Report $nativeReport -TimeoutSeconds $TimeoutSeconds
        } finally {
            foreach ($variable in $variables) { [Environment]::SetEnvironmentVariable($variable,$previous[$variable]) }
        }
        $details=if (Test-Path -LiteralPath $scriptResult) { Get-Content -LiteralPath $scriptResult -Raw } else { '<missing>' }
        if ($exitCode -ne 0 -or $details -cne 'PASS' -or
            !(Select-String -LiteralPath $nativeReport -Pattern '^result=PASS$' -Quiet) -or
            (Get-FileHash -LiteralPath $classicBook).Hash -cne $fixtureHash) {
            throw "Classic XML API $case failed ($exitCode). $details"
        }
        if (!$inject) {
            [xml]$saved=Get-Content -LiteralPath $savedCopy -Raw
            $ns=[Xml.XmlNamespaceManager]::new($saved.NameTable)
            $ns.AddNamespace('fb','http://www.gribuser.ru/xml/fictionbook/2.0')
            $ns.AddNamespace('l','http://www.w3.org/1999/xlink')
            if ($saved.SelectSingleNode('//fb:p[@id="xml-prior"]',$ns).InnerText -cne 'XML_FINAL' -or
                $saved.SelectSingleNode('//fb:p[@id="compat-added"]',$ns).InnerText -cne 'Added paragraph' -or
                $saved.SelectSingleNode('//fb:book-title',$ns).InnerText -cne 'XML Title 287' -or
                $saved.SelectSingleNode('//fb:coverpage/fb:image/@l:href',$ns).Value -cne '#new-cover.png' -or
                $saved.SelectSingleNode('//fb:a/@l:href',$ns).Value -cne '#runtime.bin' -or
                $saved.SelectSingleNode('//fb:binary[@id="runtime.bin"]',$ns).InnerText -cne 'BwgJ' -or
                $saved.SelectSingleNode('//fb:binary[@id="new-cover.png"]',$ns).InnerText -cne $coverBytes) {
                throw "Classic XML API $case copy content differs."
            }
        }
        Copy-Item -LiteralPath $nativeReport,$scriptResult -Destination $evidence -Force
        $classicResults.Add(@{case=$case;status='PASS';exitCode=$exitCode;nativeSha256=(Get-FileHash -LiteralPath $nativeReport).Hash})
        Write-Host "Classic XML API 2.8.7 $case PASS."
    }
    @{status='PASS';executableSha256=$exeHash;mainJsSha256=(Get-FileHash (Join-Path $directory 'main.js')).Hash;
        checks=$result;classicXml287=$classicResults.ToArray();classicOnly=[bool]$ClassicOnly} | ConvertTo-Json -Depth 5 | Set-Content (Join-Path $evidence 'summary.json') -Encoding utf8
    Write-Host 'FBE XML scripting backend runtime passed.'
    $passed=$true
}
finally {
    if ($desktop) { $desktop.Dispose() }
    Complete-IsolatedFbeRuntime -Isolation $isolation -Passed $passed
}
