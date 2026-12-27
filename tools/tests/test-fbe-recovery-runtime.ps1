[CmdletBinding()]
param([Parameter(Mandatory = $true)][string]$FbeExe, [ValidateRange(30,300)][int]$TimeoutSeconds = 180,
    [switch]$Automatic, [string]$ImportedFb2, [string]$ImportPackage, [string[]]$ExpectedImportedText,
    [switch]$NewDocument, [switch]$NativeSaveAs, [switch]$VerifyMissingSnapshot)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
if (-not ('FbeHiddenWindowsDesktop' -as [type])) { Add-Type -Path (Join-Path $PSScriptRoot 'HiddenWindowsDesktop.cs') }
$isolation=New-IsolatedFbeRuntime -FbeExe $FbeExe -Name 'normal-recovery'
$desktop=$null
$root=$isolation.Root; $FbeExe=$isolation.Exe; $passed=$false
try {
 $desktop=[FbeHiddenWindowsDesktop]::new()
 $file=Join-Path $root 'book.fb2'; $a=Join-Path $root 'create.txt'; $b=Join-Path $root 'verify.txt'; [IO.File]::WriteAllText($file,'<?xml version="1.0"?><FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0"><description><title-info><genre>prose</genre><author><first-name>Runtime</first-name><last-name>Test</last-name></author><book-title>Runtime</book-title><lang>en</lang></title-info><document-info><author><nickname>FBE</nickname></author><program-used>FBE</program-used><date value="2026-01-01">1</date><id>1</id><version>1.0</version></document-info></description><body><section><p>x</p></section></body></FictionBook>',[Text.UTF8Encoding]::new($false))
 $environment=@{}
 foreach($name in 'FBE_NEXT_TEST_MODE','FBE_NEXT_TEST_SCENARIO','FBE_NEXT_TEST_RECOVERY_SAVE_PATH',
     'FBE_NEXT_TEST_RECOVERY_IMPORT','FBE_NEXT_TEST_RECOVERY_WAIT_FOR_CRASH',
     'FBE_NEXT_TEST_RECOVERY_PACKAGE','FBE_NEXT_TEST_RECOVERY_NEW_SOURCE','FBE_NEXT_TEST_RECOVERY_NATIVE_SAVE') {
  $environment[$name]=[Environment]::GetEnvironmentVariable($name,'Process')
 }
 try {
  $env:FBE_NEXT_TEST_MODE='1'
  $env:FBE_NEXT_TEST_SCENARIO=if($Automatic){'normal-recovery-create-typing'}else{'normal-recovery-create'}
  $env:FBE_NEXT_TEST_RECOVERY_IMPORT=if($ImportedFb2){(Resolve-Path -LiteralPath $ImportedFb2).Path}else{$null}
  $env:FBE_NEXT_TEST_RECOVERY_PACKAGE=if($ImportPackage){(Resolve-Path -LiteralPath $ImportPackage).Path}else{$null}
  $env:FBE_NEXT_TEST_RECOVERY_NEW_SOURCE=if($NewDocument){$file}else{$null}
  $env:FBE_NEXT_TEST_RECOVERY_WAIT_FOR_CRASH='1'
  $arguments=@('--portable','-b',$a)
  if(!$ImportedFb2 -and !$ImportPackage -and !$NewDocument){ $arguments+=$file }
  $process=$desktop.Start($FbeExe,$root,[string[]]$arguments,$null)
  try {
   $deadline=[DateTime]::UtcNow.AddSeconds($TimeoutSeconds)
   while(!(Test-Path -LiteralPath $a) -and !$process.HasExited -and [DateTime]::UtcNow -lt $deadline) {
    Start-Sleep -Milliseconds 100
   }
   $ready=$false
   while(!$ready -and !$process.HasExited -and [DateTime]::UtcNow -lt $deadline) {
    try { $ready=(Get-Content -LiteralPath $a -Raw -ErrorAction Stop) -match 'recovery_created=1' } catch {}
    if(!$ready){ Start-Sleep -Milliseconds 100 }
   }
   if(!$ready -or $process.HasExited){ throw "Recovery creation failed in $env:FBE_NEXT_TEST_SCENARIO" }
  } finally {
   try {
    if (Stop-IsolatedRuntimeProcess $process) {
     Write-Host "recovery-create-killed-pid=$($process.Id)"
    }
   } finally { $process.Dispose() }
  }
  $snapshot=[Xml.XmlDocument]::new()
  $snapshotPath = Join-Path $isolation.DataPath 'Recovery/Recovery.fb2'
  $snapshot.Load($snapshotPath)
  foreach($text in $ExpectedImportedText){
   if(!$snapshot.DocumentElement.InnerText.Contains($text)){throw "Recovery snapshot changed the expected imported text: $text"}
  }
  $env:FBE_NEXT_TEST_SCENARIO='normal-recovery-verify'
  if ($VerifyMissingSnapshot) {
   $originalHash = (Get-FileHash -LiteralPath $file).Hash
   $validBytes = [IO.File]::ReadAllBytes($snapshotPath)
   [IO.File]::Delete($snapshotPath)
   $env:FBE_NEXT_TEST_RECOVERY_SAVE_PATH = $null
   $probe = Join-Path $root 'missing-snapshot.txt'
   $process = $desktop.Start($FbeExe,$root,@('--portable','-b',$probe),$null)
   $missingSnapshotPid = $process.Id
   try { $exitCode = Wait-IsolatedFbeProcess -Process $process -Isolation $isolation -Scenario 'missing-snapshot' -Report $probe -TimeoutSeconds $TimeoutSeconds }
   finally { $process.Dispose() }
   $state = Get-Content -LiteralPath $probe
   if ($exitCode -ne 1 -or $state -notcontains 'payload=0' -or $state -notcontains 'retained=0') {
    throw "Unexpected report without a recovery snapshot`n$state"
   }
   if ((Get-FileHash -LiteralPath $file).Hash -cne $originalHash -or (Test-Path -LiteralPath $snapshotPath)) {
    throw 'Startup without a recovery snapshot changed the original or created an unexpected snapshot.'
   }
   Write-Host "recovery-missing-snapshot-pid=$missingSnapshotPid"
   Write-Host 'Recovery with no snapshot preserved the original book.'
   [IO.File]::WriteAllBytes($snapshotPath, $validBytes)
  }
  $env:FBE_NEXT_TEST_RECOVERY_NATIVE_SAVE=if($NativeSaveAs){'1'}else{$null}
  $env:FBE_NEXT_TEST_RECOVERY_SAVE_PATH=Join-Path $root 'restored-as.fb2'
  $process=$desktop.Start($FbeExe,$root,@('--portable','-b',$b),$null)
  $exitCode=Wait-IsolatedFbeProcess -Process $process -Isolation $isolation -Scenario $env:FBE_NEXT_TEST_SCENARIO -Report $b -TimeoutSeconds $TimeoutSeconds
  $state=Get-Content -LiteralPath $b -Raw
  foreach($marker in 'payload=1','identity=1','dirty=1','retained=1','busy=1','write_failed=1','preserved=1','saved=1','cleaned=1','reopened=1') {
   if($exitCode -ne 0 -or $state -notmatch [regex]::Escape($marker)) { throw "Normal recovery regression in $marker`n$state" }
  }
  if($ImportedFb2 -or $ImportPackage){
   $before=$snapshot
   if($ImportedFb2){
    $before=[Xml.XmlDocument]::new()
    $before.Load($env:FBE_NEXT_TEST_RECOVERY_IMPORT)
   }
   $after=[Xml.XmlDocument]::new()
   $after.Load($env:FBE_NEXT_TEST_RECOVERY_SAVE_PATH)
   foreach($text in $ExpectedImportedText){
    if(!$after.DocumentElement.InnerText.Contains($text)){throw "Restored FB2 changed the expected imported text: $text"}
   }
   $ns=[Xml.XmlNamespaceManager]::new($before.NameTable)
   $ns.AddNamespace('f','http://www.gribuser.ru/xml/fictionbook/2.0')
   $ns.AddNamespace('l','http://www.w3.org/1999/xlink')
   foreach($xpath in '/f:FictionBook/f:description/f:document-info/f:id',
       '//f:binary/@id','//f:binary','//f:image/@l:href',
       '//f:a[@type="note"]/@l:href','//f:a[@type="note"]',
       '//f:body[@name="notes" or @name="comments"]//f:section/@id',
       '//f:body[@name="notes" or @name="comments"]'){
    $previous=@($before.SelectNodes($xpath,$ns) | ForEach-Object { $_.InnerText -replace '\s+',' ' })
    $current=@($after.SelectNodes($xpath,$ns) | ForEach-Object { $_.InnerText -replace '\s+',' ' })
    if(($previous -join '|') -cne ($current -join '|')){ throw "Save As changed recovered content at $xpath" }
   }
  }
 } finally {
  foreach($entry in $environment.GetEnumerator()){ [Environment]::SetEnvironmentVariable($entry.Key,$entry.Value,'Process') }
 }
 $passed=$true
}finally{if($desktop){$desktop.Dispose()};Complete-IsolatedFbeRuntime -Isolation $isolation -Passed $passed}
Write-Host 'Normal recovery runtime regression passed.'
