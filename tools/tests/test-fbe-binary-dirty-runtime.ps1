[CmdletBinding()]
param([Parameter(Mandatory)][string]$FbeExe, [ValidateRange(30,180)][int]$TimeoutSeconds=90, [string]$Case, [string]$ResultsPath, [string]$RunId)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
. (Join-Path $PSScriptRoot 'RuntimeReportChecks.ps1')
. (Join-Path $PSScriptRoot '../build/PeBinaryMetrics.ps1')
$cases=@('read','validate','recovery-clean','replace','id','mime','delete','add','save-error','reentrant-save')
$requestedCase=$Case
if ($requestedCase) { if ($cases -notcontains $requestedCase) { throw "Unknown case: $requestedCase" }; $cases=@($requestedCase) }
if ([bool]$ResultsPath -ne [bool]$RunId) { throw 'ResultsPath and RunId must be supplied together.' }
if ($ResultsPath) {
 if (Test-Path -LiteralPath $ResultsPath) { throw 'Binary dirty summary already exists.' }
 $directory = Split-Path -Parent $ResultsPath
 $null=New-Item -ItemType Directory -Force $directory
 $exe=(Resolve-Path -LiteralPath $FbeExe).Path
 $machine=(Get-FbePeMetrics -Path $exe).machine
 $platform=if($machine -eq '0x014c'){'Win32'}elseif($machine -eq '0x8664'){'x64'}else{throw "Unknown FBE machine $machine"}
 $results=[ordered]@{ schemaVersion=1; runId=$RunId; platform=$platform; executableSha256=(Get-FileHash -LiteralPath $exe).Hash; contour=if($requestedCase){'PARTIAL'}else{'FULL'}; status='RUNNING'; results=@() }
}
function Write-BinarySummary {
 if ($ResultsPath) {
  $temporary="$ResultsPath.pending"
  $results | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath $temporary -Encoding utf8
  Move-Item -LiteralPath $temporary -Destination $ResultsPath -Force
 }
}
Write-BinarySummary
try {
foreach($case in $cases) {
 if ($ResultsPath) { $results.results += [ordered]@{id=$case; status='RUNNING'; exitCode=$null; log=$null; logSha256=$null; logBytes=$null}; Write-BinarySummary }
 $iso=New-IsolatedFbeRuntime -FbeExe $FbeExe -Name 'binary-dirty'; $passed=$false
 try {
  $null=New-IsolatedFbeSettingsSeed -Isolation $iso -StartupScriptsDirectory (Join-Path $iso.Root 'empty-scripts')
  $fixture=Join-Path $iso.Root 'input.fb2'; $report=Join-Path $iso.Root 'report.txt'
  $xml='<?xml version="1.0" encoding="utf-8"?><FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0"><description><title-info><genre>prose</genre><author><nickname>Test</nickname></author><book-title>Binary dirty</book-title><lang>en</lang></title-info><document-info><author><nickname>Test</nickname></author><date value="2026-01-01">2026</date><id>binary-dirty</id><version>1.0</version></document-info></description><body><section><p>Text</p></section></body><binary id="payload.bin" content-type="application/octet-stream">AAECA/7/</binary></FictionBook>'
  [IO.File]::WriteAllText($fixture,$xml,[Text.UTF8Encoding]::new($false)); $before=(Get-FileHash $fixture).Hash
  $env:FBE_NEXT_TEST_MODE='1'; $env:FBE_NEXT_TEST_SCENARIO='binary-dirty-contract'; $env:FBE_NEXT_BINARY_DIRTY_CASE=$case
  $process=Start-Process -FilePath $iso.Exe -WorkingDirectory $iso.Runtime -WindowStyle Hidden -ArgumentList @('--portable','-b',('"'+$report+'"'),('"'+$fixture+'"')) -PassThru
  $code=Wait-IsolatedFbeProcess -Process $process -Isolation $iso -Scenario 'binary-dirty-contract' -Report $report -TimeoutSeconds $TimeoutSeconds
  if ($ResultsPath) { $results.results[-1].exitCode=$code }
  $state=if(Test-Path $report){Get-Content $report -Raw}else{'<missing>'}; Write-Host "case=$case exit=$code $state"
  Assert-FbeBinaryDirtyState -Case $case -State $state -ExitCode $code
  if($case -eq 'save-error' -and (Get-FileHash $fixture).Hash -ne $before) { throw 'Failed Save changed the original file.' }
  if($case -in @('replace','id','mime','delete','add','reentrant-save')) {
   $doc=[Xml.XmlDocument]::new();$doc.XmlResolver=$null;$doc.Load($fixture);$ns=[Xml.XmlNamespaceManager]::new($doc.NameTable);$ns.AddNamespace('f','http://www.gribuser.ru/xml/fictionbook/2.0')
   $nodes=$doc.SelectNodes('/f:FictionBook/f:binary',$ns)
   if($case -eq 'delete') { if($nodes.Count -ne 0) { throw 'Removed binary survived Save.' } }
   else {
    $id=if($case -eq 'id'){'changed.bin'}elseif($case -eq 'add'){'added.bin'}else{'payload.bin'}
    $node=$doc.SelectSingleNode("/f:FictionBook/f:binary[@id='$id']",$ns)
    if(!$node) { throw "Saved binary missing: $id" }
    $mime=if($case -eq 'mime'){'image/example'}else{'application/octet-stream'}
    $value=if($case -in @('replace','add')){'CQgHBg=='}else{'AAECA/7/'}
    if($node.GetAttribute('content-type') -cne $mime -or [Convert]::ToBase64String([Convert]::FromBase64String($node.InnerText)) -cne $value) { throw "Saved binary content or MIME changed: $case" }
   }
  }
  if ($ResultsPath) {
   $evidence=Join-Path $directory "$case.txt"
   Copy-Item -LiteralPath $report -Destination $evidence -ErrorAction Stop
   $results.results[-1].log=$evidence
   $results.results[-1].logSha256=(Get-FileHash -LiteralPath $evidence).Hash
   $results.results[-1].logBytes=(Get-Item -LiteralPath $evidence).Length
   if (!$results.results[-1].logBytes) { throw "Empty nested evidence: $case" }
   $results.results[-1].status='PASS'; Write-BinarySummary
  }
  $passed=$true
 } finally {
  Remove-Item Env:FBE_NEXT_TEST_MODE,Env:FBE_NEXT_TEST_SCENARIO,Env:FBE_NEXT_BINARY_DIRTY_CASE -ErrorAction SilentlyContinue
  Complete-IsolatedFbeRuntime -Isolation $iso -Passed $passed
 }
}
if ($ResultsPath) {
 $expected=if($requestedCase){@($requestedCase)}else{@(Get-FbeExpectedRuntimeIds 'binaryDirty')}
 Assert-FbeCompletedRunRecords -Rows $results.results -Expected $expected -Suite 'binaryDirty'
 $results.status='PASS'; Write-BinarySummary
}
} catch {
 if ($ResultsPath) { if ($results.results.Count -gt 0 -and $results.results[-1].status -eq 'RUNNING') { $results.results[-1].status='FAIL' }; $results.status='FAIL'; Write-BinarySummary }
 throw
}
Write-Host 'Binary dirty contract passed.'
