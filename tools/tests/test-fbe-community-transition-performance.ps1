[CmdletBinding()]
param(
 [Parameter(Mandatory)][string]$BaselineExe,
 [Parameter(Mandatory)][string]$CandidateExe,
 [Parameter(Mandatory)][string]$EvidenceDirectory,
 [int[]]$SizesMiB=@(1,20,50),
 [ValidateSet('baseline','candidate')][string[]]$Builds=@('baseline','candidate'),
 [ValidateRange(1,2147483647)][long]$AffinityMask=1,
 [ValidateRange(1,600)][int]$TimeoutSeconds=600,
 [switch]$CompareRibbon
)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot RuntimeTestIsolation.ps1)
$evidence=$ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($EvidenceDirectory)
New-Item -ItemType Directory -Path $evidence -Force | Out-Null
$names=@('FBE_NEXT_TEST_MODE','FBE_NEXT_TEST_SCENARIO','FBE_NEXT_TRACE','FBE_NEXT_TEST_PERF_LEGACY','FBE_NEXT_TEST_PERF_AFFINITY','FBE_NEXT_TEST_PERF_KIND');$saved=@{};foreach($name in $names){$saved[$name]=[Environment]::GetEnvironmentVariable($name)}
$utf8=[Text.UTF8Encoding]::new($false)
$summary=[Collections.Generic.List[object]]::new()
$entries = @(@{Name='baseline';Exe=$BaselineExe}, @{Name='candidate';Exe=$CandidateExe}) |
    Where-Object { $_.Name -in $Builds }
if ($CompareRibbon) {
    if ($Builds.Count -ne 2 -or 'baseline' -notin $Builds -or 'candidate' -notin $Builds) {
        throw 'CompareRibbon requires the baseline and the feature build.'
    }
    if (-not ('FbeHiddenWindowsDesktop' -as [type])) {
        Add-Type -Path (Join-Path $PSScriptRoot 'HiddenWindowsDesktop.cs')
    }
    $entries = @(
        @{Name='baseline';Exe=$BaselineExe;Interface=''}
        @{Name='classic';Exe=$CandidateExe;Interface='<InterfaceStyle>classic</InterfaceStyle>'}
        @{Name='ribbon';Exe=$CandidateExe;Interface='<InterfaceStyle>ribbon</InterfaceStyle>'}
    )
}
$desktop = $null
[ordered]@{cpu=(Get-CimInstance Win32_Processor).Name;logicalCpus=[Environment]::ProcessorCount;os=[Environment]::OSVersion.VersionString;affinityMask=$AffinityMask;affinityScope='UI thread';priority='Normal';priorityBoost=$false;warmups=1;measuredRepeats=5;compareRibbon=[bool]$CompareRibbon} | ConvertTo-Json | Set-Content (Join-Path $evidence environment.json)
try {
 if ($CompareRibbon) { $desktop = [FbeHiddenWindowsDesktop]::new() }
 foreach($size in $SizesMiB) {
  if($size -le 0) { throw "Invalid fixture size: $size MiB" }
  $fixture=Join-Path $evidence "fixture-$size.fb2"
  [long]$requiredBytes=256MB
  if(!(Test-Path -LiteralPath $fixture)) { $requiredBytes += ([long]$size * 1MB) + 1MB }
  Assert-IsolatedFbeFreeSpace -Path $evidence -RequiredBytes $requiredBytes
  if(!(Test-Path -LiteralPath $fixture)) {
   $header='<?xml version="1.0" encoding="utf-8"?><FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0" xmlns:l="http://www.w3.org/1999/xlink"><description><title-info><genre>prose</genre><author><nickname>Fixture</nickname></author><book-title>Followup performance</book-title><lang>ru</lang></title-info><document-info><author><nickname>Fixture</nickname></author><date value="2026-10-28">2026-10-28</date><id>followup-perf</id><version>1.0</version></document-info></description><body>'
   $tail='<section><p id="perf-last">Last Unicode '+[char]0x0416+' '+[char]0x00a0+' '+[char]0x03a9+' repeated text <strong>bold</strong> tail</p></section></body><body name="notes"><section id="note"><p>Note text</p></section></body></FictionBook>'
   $line='<p>Repeated identical phrase '+[char]0x0416+' '+[char]0x00a0+' '+[char]::ConvertFromUtf32(0x1F600)+' &amp; <strong>bold <emphasis>inline</emphasis></strong> <a l:href="#note" type="note">1</a> '+('ordinary prose ' * 20)+'</p>'
   $chunk='<section><title><p>Repeated section</p></title><section>'+($line*8)+'</section><section><p>Nested repeated phrase</p></section></section>'
   $writer=[IO.StreamWriter]::new($fixture,$false,$utf8);$bytes=$utf8.GetByteCount($header)+$utf8.GetByteCount($tail);$chunkBytes=$utf8.GetByteCount($chunk)
   try{$writer.Write($header);while($bytes -lt $size*1MB){$writer.Write($chunk);$bytes+=$chunkBytes};$writer.Write($tail)}finally{$writer.Dispose()}
  }
  $schema=New-Object -ComObject Msxml2.XMLSchemaCache.6.0
  $schema.add('http://www.gribuser.ru/xml/fictionbook/2.0',(Join-Path $PSScriptRoot '../../runtime/FictionBook.xsd'))
  $validation=New-Object -ComObject Msxml2.DOMDocument.6.0;$validation.async=$false;$validation.schemas=$schema
  try{if(!$validation.load($fixture)){throw "Invalid performance FB2: $($validation.parseError.reason)"}}finally{[void][Runtime.InteropServices.Marshal]::FinalReleaseComObject($validation);[void][Runtime.InteropServices.Marshal]::FinalReleaseComObject($schema)}
  Get-FileHash -LiteralPath $fixture | ConvertTo-Json | Set-Content (Join-Path $evidence "fixture-$size-hash.json")
  foreach($entry in $entries) {
   # Separate 50 MiB caret/range processes retain the same per-process timeout
   # and avoid carrying a preceding scenario's heap high-water mark forward.
   foreach($scenarioKind in $(if($size -ge 50){@('caret','range')}else{@('both')})) {
   $iso=New-IsolatedFbeRuntime -FbeExe $entry.Exe -Name transition-perf -AbandonedRuntimeSweepDone:$CompareRibbon;$passed=$false
   try {
    $settings = New-IsolatedFbeSettingsSeed -Isolation $iso -StartupScriptsDirectory (Join-Path $iso.Root empty-scripts)
    if ($CompareRibbon) {
        $xml = [IO.File]::ReadAllText($settings).Replace('</Settings>', ($entry.Interface + '</Settings>'))
        [IO.File]::WriteAllText($settings, $xml, $utf8)
    }
    $env:FBE_NEXT_TEST_MODE='1';$env:FBE_NEXT_TEST_SCENARIO='community-transition-performance';$env:FBE_NEXT_TRACE='0';$env:FBE_NEXT_TEST_PERF_AFFINITY=$AffinityMask.ToString();$env:FBE_NEXT_TEST_PERF_KIND=$scenarioKind;$env:FBE_NEXT_TEST_PERF_LEGACY=if(!$CompareRibbon -and $entry.Name -eq 'baseline'){'1'}else{'0'}
    $reportName=if($scenarioKind -eq 'both'){"{0}-{1}.tsv" -f $entry.Name,$size}else{"{0}-{1}-{2}.tsv" -f $entry.Name,$size,$scenarioKind}
    $report=Join-Path $evidence $reportName
    $arguments = @('--portable','-b',$report,$fixture)
    $process = if ($desktop) { $desktop.Start($iso.Exe, $iso.Runtime, $arguments, $null) }
        else { Start-Process -FilePath $iso.Exe -WorkingDirectory $iso.Runtime -ArgumentList $arguments -WindowStyle Hidden -PassThru }
    $process.PriorityClass=[Diagnostics.ProcessPriorityClass]::Normal
    $process.PriorityBoostEnabled=$false
    $exitCode=Wait-IsolatedFbeProcess -Process $process -Isolation $iso -Scenario $env:FBE_NEXT_TEST_SCENARIO -Report $report -TimeoutSeconds $TimeoutSeconds
    Get-FileHash -LiteralPath $entry.Exe | ConvertTo-Json | Set-Content (Join-Path $evidence ($entry.Name+'-exe.json'))
    if($exitCode -ne 0){throw "Performance process failed: $($entry.Name), $size MiB, exit=$exitCode"}
    $rows=@(Import-Csv -LiteralPath $report -Delimiter "`t" | Where-Object { [int]$_.repeat -ge 0 })
    if($rows.Count -ne $(if($scenarioKind -eq 'both'){10}else{5})){throw "Expected five measured caret and range repeats: $report"}
    foreach($kind in $(if($scenarioKind -eq 'both'){@('caret','range')}else{@($scenarioKind)})) {
     $samples=@($rows | Where-Object kind -eq $kind)
     foreach($metric in @('body_source_ms','source_body_ms','index_ms','map_body_ms','map_source_ms','private_bytes','peak_private_bytes','index_live_delta','heartbeat_max_ms','heartbeat_timeouts')) {
      $values=@($samples | ForEach-Object { [double]::Parse($_.$metric,[Globalization.CultureInfo]::InvariantCulture) } | Sort-Object)
      $summary.Add([pscustomobject]@{Build=$entry.Name;SizeMiB=$size;FixtureBytes=(Get-Item $fixture).Length;Kind=$kind;Metric=$metric;Median=$values[2];Minimum=$values[0];Maximum=$values[4]})
     }
    }
    $passed=$true;Write-Host "PASS measurements: $($entry.Name), $size MiB"
   } finally {Complete-IsolatedFbeRuntime -Isolation $iso -Passed $passed;$summary | Export-Csv -LiteralPath (Join-Path $evidence summary.csv) -NoTypeInformation}
  }
 }
}
} finally {
    if ($desktop) { $desktop.Dispose() }
    foreach($name in $names){[Environment]::SetEnvironmentVariable($name,$saved[$name])}
}
