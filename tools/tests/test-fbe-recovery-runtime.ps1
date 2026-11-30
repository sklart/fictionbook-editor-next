[CmdletBinding()]
param([Parameter(Mandatory = $true)][string]$FbeExe, [ValidateRange(30,300)][int]$TimeoutSeconds = 180, [switch]$Automatic)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
$isolation=New-IsolatedFbeRuntime -FbeExe $FbeExe -Name 'normal-recovery'
$root=$isolation.Root; $FbeExe=$isolation.Exe; $passed=$false
try {
 $file=Join-Path $root 'book.fb2'; $a=Join-Path $root 'create.txt'; $b=Join-Path $root 'verify.txt'; [IO.File]::WriteAllText($file,'<?xml version="1.0"?><FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0"><description><title-info><genre>prose</genre><author><first-name>Runtime</first-name><last-name>Test</last-name></author><book-title>Runtime</book-title><lang>en</lang></title-info><document-info><author><nickname>FBE</nickname></author><program-used>FBE</program-used><date value="2026-01-01">1</date><id>1</id><version>1.0</version></document-info></description><body><section><p>x</p></section></body></FictionBook>',[Text.UTF8Encoding]::new($false))
 $oldMode,$oldScenario=$env:FBE_NEXT_TEST_MODE,$env:FBE_NEXT_TEST_SCENARIO
 try {
  $env:FBE_NEXT_TEST_MODE='1'
  $env:FBE_NEXT_TEST_SCENARIO=if($Automatic){'normal-recovery-create-typing'}else{'normal-recovery-create'}
  $process=Start-Process $FbeExe -ArgumentList ('--portable -b "{0}" "{1}"' -f $a,$file) -WorkingDirectory $root -WindowStyle Hidden -PassThru
  $exitCode=Wait-IsolatedFbeProcess -Process $process -Isolation $isolation -Scenario $env:FBE_NEXT_TEST_SCENARIO -Report $a -TimeoutSeconds $TimeoutSeconds
  if($exitCode -ne 0 -or !(Test-Path -LiteralPath $a) -or (Get-Content -LiteralPath $a -Raw) -notmatch 'recovery_created=1') {
   throw "Recovery creation failed with exit code $exitCode in $env:FBE_NEXT_TEST_SCENARIO"
  }
  $env:FBE_NEXT_TEST_SCENARIO='normal-recovery-verify'
  $process=Start-Process $FbeExe -ArgumentList ('--portable -b "{0}"' -f $b) -WorkingDirectory $root -WindowStyle Hidden -PassThru
  $exitCode=Wait-IsolatedFbeProcess -Process $process -Isolation $isolation -Scenario $env:FBE_NEXT_TEST_SCENARIO -Report $b -TimeoutSeconds $TimeoutSeconds
  $state=Get-Content -LiteralPath $b -Raw
  foreach($marker in 'payload=1','identity=1','dirty=1','cleaned=1') {
   if($exitCode -ne 0 -or $state -notmatch [regex]::Escape($marker)) { throw "Normal recovery regression in $marker`n$state" }
  }
 } finally { $env:FBE_NEXT_TEST_MODE,$env:FBE_NEXT_TEST_SCENARIO=$oldMode,$oldScenario }
 $passed=$true
}finally{Complete-IsolatedFbeRuntime -Isolation $isolation -Passed $passed}
Write-Host 'Normal recovery runtime regression passed.'
