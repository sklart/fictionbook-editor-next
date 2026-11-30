[CmdletBinding()]
param([string]$FbeExe, [int]$TimeoutSeconds = 90, [string]$MetricsPath, [string]$InputBook)
$ErrorActionPreference = 'Stop'
if (-not $FbeExe) { $FbeExe = Join-Path $PSScriptRoot '..\..\out\Release\FBE.exe' }
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
$isolation = New-IsolatedFbeRuntime -FbeExe $FbeExe -Name 'spellcheck-scroll'
$dir = $isolation.Root
$FbeExe = $isolation.Exe
$passed = $false
try {
  $null = New-IsolatedFbeSettingsSeed -Isolation $isolation
  $report = Join-Path $dir 'scroll.tsv'
  if ($InputBook) {
    $fixture = (Resolve-Path -LiteralPath $InputBook).Path
  } else {
    $fixture = Join-Path $dir 'scroll.fb2'
    $body = (1..2000 | ForEach-Object { "<p>scroll spell paragraph $_</p>" }) -join ''
    "<?xml version=`"1.0`" encoding=`"utf-8`"?><FictionBook xmlns=`"http://www.gribuser.ru/xml/fictionbook/2.0`"><description><title-info><genre>prose</genre><author><first-name>T</first-name><last-name>T</last-name></author><book-title>scroll</book-title><lang>en</lang></title-info><document-info><program-used>test</program-used><id>scroll</id><version>1.0</version></document-info></description><body><section>$body</section></body></FictionBook>" | Set-Content -LiteralPath $fixture -Encoding utf8
  }
  $oldMode,$oldScenario=$env:FBE_NEXT_TEST_MODE,$env:FBE_NEXT_TEST_SCENARIO; $env:FBE_NEXT_TEST_MODE='1';$env:FBE_NEXT_TEST_SCENARIO='spellcheck-scroll'
  try { $p=Start-Process -FilePath $FbeExe -ArgumentList ('--portable -b "{0}" "{1}"' -f $report,$fixture) -WorkingDirectory (Split-Path $FbeExe) -WindowStyle Hidden -PassThru; if(!$p.WaitForExit($TimeoutSeconds*1000)){Stop-Process $p -Force;throw 'spell scroll runtime timed out'} } finally {$env:FBE_NEXT_TEST_MODE,$env:FBE_NEXT_TEST_SCENARIO=$oldMode,$oldScenario}
  if($p.ExitCode -ne 0 -or !(Test-Path $report)){throw 'spell scroll runtime failed'}; $r=@{};Get-Content $report|%{$x=$_-split "`t",2;if($x.Count-eq 2){$r[$x[0]]=[UInt64]$x[1]}}
  if($r.spell_scroll_checks -lt 1 -or $r.command_state_updates -ne 0 -or $r.selection_context_builds -ne 0 -or $r.toolbar_updates -ne 0 -or $r.spell_dirty_preserved -ne 1 -or $r.spell_content_preserved -ne 1){throw "scroll metrics or unsaved edit preservation invalid: $($r|ConvertTo-Json -Compress)"}; Write-Host 'Spellcheck scroll runtime passed.'
  if ($MetricsPath) {
    $pairs = @(1..5 | ForEach-Object {
      $uncached = $r["spell_uncached_us_$_"]
      $cached = $r["spell_cached_us_$_"]
      if (!$uncached -or !$cached) { throw "Missing page-check timings for pair $_" }
      [ordered]@{ repeat = $_; uncached_us = $uncached; cached_us = $cached }
    })
    [ordered]@{
      exe_sha256 = (Get-FileHash -LiteralPath $FbeExe).Hash
      fixture_sha256 = (Get-FileHash -LiteralPath $fixture).Hash
      timed_operation = 'CheckCurrentPage after returning from scroll position 600'
      pairs = $pairs
    } | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath $MetricsPath -Encoding utf8
  }
  $passed = $true
} finally {Complete-IsolatedFbeRuntime -Isolation $isolation -Passed $passed}
