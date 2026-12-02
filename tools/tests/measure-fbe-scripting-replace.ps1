[CmdletBinding()]
param(
    [string]$FbeExe = (Join-Path $PSScriptRoot '../../out/Release/FBE.exe'),
    [string]$Evidence = (Join-Path $PSScriptRoot '../../build/scripting-replace-benchmark'),
    [ValidateRange(1, 5)][int]$Repeats = 3
)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
$iso = New-IsolatedFbeRuntime -FbeExe $FbeExe -Name 'scripting-replace-benchmark'
$old = @{}
$passed = $false
foreach ($key in 'FBE_NEXT_TEST_MODE', 'FBE_NEXT_TEST_SCENARIO', 'FBE_NEXT_TEST_AUTOMATION_SCRIPT', 'FBE_NEXT_TEST_SETTINGS_DIRECTORY', 'FBE_NEXT_TRACE') {
    $old[$key] = [Environment]::GetEnvironmentVariable($key)
}
try {
    $null = [IO.Directory]::CreateDirectory([IO.Path]::GetFullPath($Evidence))
    $scripts = Join-Path $iso.Root 'suite'
    $null = New-IsolatedFbeSettingsSeed -Isolation $iso -StartupScriptsDirectory $scripts
    $utf8 = [Text.UTF8Encoding]::new($true)
    $env:FBE_NEXT_TEST_MODE = '1'
    $env:FBE_NEXT_TEST_SCENARIO = 'document-automation-runtime'
    $env:FBE_NEXT_TEST_AUTOMATION_SCRIPT = Join-Path $scripts 'replace-benchmark.batch.js'
    $env:FBE_NEXT_TEST_SETTINGS_DIRECTORY = Join-Path $iso.DataPath 'Settings'
    $env:FBE_NEXT_TRACE = '0'
    $template = @'
<?xml version="1.0" encoding="utf-8"?>
<FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0">
<description><title-info><genre>prose</genre><author><nickname>Test</nickname></author>
<book-title>Replacement benchmark</book-title><lang>en</lang></title-info>
<document-info><author><nickname>Test</nickname></author><date>2026</date><id>replace-benchmark</id><version>1.0</version></document-info></description>
<body><section>@@PARAGRAPHS@@</section></body></FictionBook>
'@
    $script = @'
function Run() {
    var api = window.external, data = @@CASE@@;
    var regex = data.kind === "regex", pattern = regex ? "needle([0-9]+)" : "needle";
    var replacement = regex ? "found-$1" : "found";
    var options = JSON.stringify({regex:regex, caseSensitive:true});
    function check(ok, label) { if (!ok) throw new Error(label + " | " + api.GetLastScriptingError()); }
    function scan(replace) {
        var paragraphs = window.document.getElementById("fbw_body").getElementsByTagName("P");
        var count = 0, length = paragraphs.length, re = new RegExp(pattern, "g");
        for (var i = 0; i < length; ++i) {
            var paragraph = paragraphs.item(i), text = String(paragraph.innerText);
            if (!regex) {
                var parts = text.split(pattern);
                count += parts.length - 1;
                if (replace && parts.length > 1) paragraph.innerText = parts.join(replacement);
            } else if (replace) {
                var hits = text.match(re);
                if (!hits) continue;
                paragraph.innerText = text.replace(re, replacement);
                count += hits.length;
            } else {
                var found = text.match(re);
                count += found ? found.length : 0;
            }
        }
        return count;
    }
    try {
        check(api.OpenDocument(data.fixture), "open fixture");
        var before = api.GetXML(), useNative = data.engine === "native";
        var clock = new Date();
        function search() { return useNative ? JSON.parse(api.CountMatches(pattern, options)).count : scan(false); }
        check(search() === data.matches, "cold match count");
        var cold = new Date() - clock;
        clock = new Date();
        for (var i = 0; i < 10; ++i) check(search() === data.matches, "repeat match count");
        var warm = (new Date() - clock) / 10;

        clock = new Date();
        var changed;
        if (useNative) {
            changed = JSON.parse(api.ReplaceAllText(pattern, replacement, options)).replaced;
        } else {
            api.BeginUndoUnit(window.document, "replace all");
            try { changed = scan(true); }
            finally { api.EndUndoUnit(window.document); }
        }
        var duration = new Date() - clock;
        var output = api.GetXML();
        check(changed === data.matches && output !== before && api.IsDocumentModified(), "replacement and dirty state");
        check(api.Undo() && api.GetXML() === before && !api.IsDocumentModified(), "single Undo");
        check(api.Redo() && api.GetXML() === output, "single Redo");
        check(api.WriteTextFileEx(data.output, output, true, "utf-8"), "serialize result");
        check(api.CloseCurrentDocument("discard") && api.NewDocument() && api.ExitApplication(), "discard fixture changes");
        check(api.WriteTextFileEx(data.result, JSON.stringify({
            coldSearchMs:cold, warmSearchMs:warm, replaceMs:duration, matches:changed
        }), true, "utf-8"), "write measurement");
    } catch (error) {
        api.WriteTextFileEx(data.result, JSON.stringify({error:String(error.message || error)}), true, "utf-8");
        throw error;
    }
}
'@
    $measurements = foreach ($paragraphs in 500, 5000) {
        $fixture = Join-Path $scripts "book-$paragraphs.fb2"
        $body = for ($i = 1; $i -le $paragraphs; ++$i) {
            if ($i % 5 -eq 0) { "<p>Example paragraph $i with needle$i and needle0 as replacement targets.</p>" }
            else { "<p>Example paragraph $i with ordinary text and a longer line to retain.</p>" }
        }
        [IO.File]::WriteAllText($fixture, $template.Replace('@@PARAGRAPHS@@', ($body -join "`r`n")), $utf8)
        $original = (Get-FileHash -LiteralPath $fixture).Hash
        foreach ($kind in 'literal', 'regex') {
            $equivalent = $null
            for ($repeat = 1; $repeat -le $Repeats; ++$repeat) {
                $engines = if ($repeat % 2 -eq 1) { 'native', 'jscript' } else { 'jscript', 'native' }
                foreach ($engine in $engines) {
                    $suffix = "$paragraphs-$kind-$engine-$repeat"
                    $run = @{
                        engine = $engine; kind = $kind; fixture = $fixture; matches = 2 * ($paragraphs / 5)
                        output = Join-Path $scripts "$suffix.fb2"; result = Join-Path $scripts "$suffix.json"
                    }
                    $report = Join-Path $iso.Root "$suffix.txt"
                    $source = $script.Replace('@@CASE@@', ($run | ConvertTo-Json -Compress))
                    [IO.File]::WriteAllText($env:FBE_NEXT_TEST_AUTOMATION_SCRIPT, $source, $utf8)
                    $process = Start-Process $iso.Exe -WorkingDirectory $iso.Root -ArgumentList @('--portable', '-b', $report) -WindowStyle Hidden -PassThru
                    $peak = 0L
                    $end = [DateTime]::UtcNow.AddSeconds(90)
                    while (!$process.HasExited -and [DateTime]::UtcNow -lt $end) {
                        $process.Refresh()
                        try { $peak = [Math]::Max($peak, $process.PeakWorkingSet64) }
                        catch [InvalidOperationException] { if (!$process.HasExited) { throw } }
                        Start-Sleep -Milliseconds 25
                    }
                    $code = Wait-IsolatedFbeProcess -Process $process -Isolation $iso -Scenario $suffix -Report $report -TimeoutSeconds 3
                    $result = Get-Content -LiteralPath $run.result -Raw | ConvertFrom-Json
                    $failure = $result.PSObject.Properties['error']
                    if ($code -ne 0 -or $failure -or $peak -le 0) {
                        $detail = if ($failure) { $failure.Value } else { Get-Content -LiteralPath $report -Raw }
                        throw "$suffix failed (exit=$code): $detail"
                    }
                    if ((Get-FileHash -LiteralPath $fixture).Hash -cne $original) { throw "Original changed in $suffix" }
                    $fingerprint = (Get-FileHash -LiteralPath $run.output).Hash
                    if ($null -eq $equivalent) { $equivalent = $fingerprint }
                    elseif ($equivalent -cne $fingerprint) { throw "Different replacement result in $suffix" }
                    [pscustomobject]@{
                        paragraphs = $paragraphs; bytes = (Get-Item -LiteralPath $fixture).Length
                        kind = $kind; engine = $engine; repeat = $repeat; matches = $result.matches
                        coldSearchMs = $result.coldSearchMs; warmSearchMs = $result.warmSearchMs
                        replaceMs = $result.replaceMs; peakWorkingSetBytes = $peak; outputSha256 = $fingerprint
                    }
                }
            }
        }
    }
    $measurements | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath (Join-Path $Evidence 'measurements.json') -Encoding utf8
    $measurements | Format-Table paragraphs, kind, engine, repeat, matches, coldSearchMs, warmSearchMs, replaceMs, peakWorkingSetBytes -AutoSize
    $passed = $true
} finally {
    foreach ($key in $old.Keys) { [Environment]::SetEnvironmentVariable($key, $old[$key]) }
    Complete-IsolatedFbeRuntime -Isolation $iso -Passed $passed
}
