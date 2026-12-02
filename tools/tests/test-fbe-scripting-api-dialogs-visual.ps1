[CmdletBinding()]
param(
    [string]$FbeExe = (Join-Path $PSScriptRoot '../../out/Release/FBE.exe'),
    [string]$Evidence = (Join-Path $PSScriptRoot '../../build/scripting-dialog-visual')
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'RuntimeTestIsolation.ps1')
$iso = New-IsolatedFbeRuntime -FbeExe $FbeExe -Name 'scripting-api-dialog-visual'
$passed = $false
$variables = @('FBE_NEXT_TEST_MODE', 'FBE_NEXT_TEST_SCENARIO', 'FBE_NEXT_TEST_SETTINGS_DIRECTORY',
    'FBE_NEXT_TEST_AUTOMATION_SCRIPT', 'FBE_NEXT_TEST_AUTOMATION_VISUAL', 'FBE_NEXT_TEST_AUTOMATION_DPI')
$previous = @{}
foreach ($key in $variables) { $previous[$key] = [Environment]::GetEnvironmentVariable($key) }
try {
    $runtime = Join-Path $iso.Root 'visual'
    $settings = New-IsolatedFbeSettingsSeed -Isolation $iso -StartupScriptsDirectory $runtime
    $baseSettings = [IO.File]::ReadAllText($settings)
    $env:FBE_NEXT_TEST_MODE = '1'
    $env:FBE_NEXT_TEST_SCENARIO = 'document-automation-runtime'
    $env:FBE_NEXT_TEST_SETTINGS_DIRECTORY = Join-Path $iso.DataPath 'Settings'
    $env:FBE_NEXT_TEST_AUTOMATION_SCRIPT = Join-Path $runtime 'api-dialogs.batch.js'
    $script = @'
function Run() {
    var api = window.external, evidence = @@EVIDENCE@@;
    function check(ok, label) { if (!ok) throw new Error(label); }
    try {
        var fields = [
            {id:"name", type:"text", required:true, label:"Очень длинная подпись к первому полю с пояснением для проверки переноса строк", "default":"Длинное значение поля"},
            {id:"number", type:"number", required:true, min:1, max:10, label:"Число"},
            {id:"comments", type:"multiline", label:"Многострочный комментарий с дополнительными сведениями о книге",
                "default":"Строка 1\r\nСтрока 2\r\nСтрока 3"}
        ];
        for (var i = 3; i < 24; ++i) fields.push({id:"field" + i, type:"text", label:"Поле " + (i + 1), "default":"значение"});
        var form = JSON.parse(api.ShowForm(JSON.stringify({title:"Scripting form probe", fields:fields})));
        check(form.status === "ok" && form.values.number === 7 && form.values.field23 === "значение", "form " + JSON.stringify(form));
        check(JSON.parse(api.ShowForm('{"title":"Scripting form cancel","fields":[{"type":"text","id":"a","label":"Отмена ввода"}]}')).status === "cancelled", "cancel");
        var rows = [["z,1",0], ["a",1]];
        for (i = 0; i < 80; ++i) rows.push(["название " + i, i]);
        var table = JSON.parse(api.ShowTable(JSON.stringify({title:"Scripting table probe", columns:["Книга","Ошибки"], rows:rows})));
        check(table.status === "ok" && table.selectedRows[0] === 1 && api.GetClipboardText().indexOf("Книга\tОшибки") >= 0, "table copy");
        var report = "Строка 1\r\nСтрока 2\r\nСтрока 3";
        check(JSON.parse(api.ShowTextReport("Scripting report probe", report)).status === "ok" &&
            api.GetClipboardText() === report, "report copy");
        var common = "\n";
        for (i=0; i<20; ++i) common += "Неизменённый абзац " + i + "\n";
        var preview = JSON.parse(api.ShowPreview("Введение\nСтарый заголовок" + common + "Конец старый",
            "Введение\nНовый заголовок" + common + "Конец новый",
            '{"title":"Scripting preview probe","collapseUnchanged":true}'));
        var copied = api.GetClipboardText();
        check(preview.status === "ok" && preview.added === 2 && preview.unchanged === 21 &&
            copied.indexOf("− Старый заголовок") >= 0 && copied.indexOf("Неизменённый абзац 10") >= 0, "preview copy");
        check(api.ExitApplication(), "exit");
        api.WriteTextFileEx(api.CombinePath(evidence,"dialog-result.txt"), "PASS", true, "utf-8");
    } catch (error) {
        api.WriteTextFileEx(api.CombinePath(evidence,"dialog-result.txt"), String(error.message || error), true, "utf-8");
    }
}
'@
    foreach ($theme in @{ name='light'; value=1 }, @{ name='dark'; value=2 }) {
        foreach ($dpi in 96, 144, 192) {
            $output = [IO.Path]::GetFullPath((Join-Path $Evidence "$($theme.name)-$dpi"))
            $null = [IO.Directory]::CreateDirectory($output)
            # Use a unique subdirectory to avoid an overwrite prompt when testing again.
            $output = Join-Path $output ([guid]::NewGuid().ToString('N').Substring(0,8))
            $null = [IO.Directory]::CreateDirectory($output)
            $xml = $baseSettings -replace '<(IntefaceLangID|InterfaceTheme)>[^<]*</\1>', ''
            $xml = $xml.Replace('</Settings>', "<IntefaceLangID>16506882</IntefaceLangID><InterfaceTheme>$($theme.value)</InterfaceTheme></Settings>")
            [IO.File]::WriteAllText($settings, $xml, [Text.UTF8Encoding]::new($false))
            [IO.File]::WriteAllText($env:FBE_NEXT_TEST_AUTOMATION_SCRIPT,
                $script.Replace('@@EVIDENCE@@', ($output | ConvertTo-Json -Compress)), [Text.UTF8Encoding]::new($true))
            $env:FBE_NEXT_TEST_AUTOMATION_VISUAL = $output
            $env:FBE_NEXT_TEST_AUTOMATION_DPI = [string]$dpi
            $native = Join-Path $output 'native.txt'
            $process = Start-Process $iso.Exe -WorkingDirectory $iso.Root -ArgumentList @('--portable', '-b', ('"' + $native + '"')) -WindowStyle Hidden -PassThru
            $code = Wait-IsolatedFbeProcess -Process $process -Isolation $iso -Scenario "dialogs-$($theme.name)-$dpi" -Report $native -TimeoutSeconds 75
            $result = Get-Content -LiteralPath (Join-Path $output 'dialog-result.txt') -Raw
            if ($code -ne 0 -or $result -cne 'PASS') {
                $checks = Get-Content -LiteralPath $native -Raw
                throw "Dialog probe failed at $output (exit=$code): $result`n$checks"
            }
            foreach ($image in 'form','form-cancel','form-scrolled','table','report','preview') {
                if ((Get-Item -LiteralPath (Join-Path $output "$image.png")).Length -lt 2000) { throw "Missing rendering: $output\$image" }
            }
            $csv = [IO.File]::ReadAllText((Join-Path $output 'table.csv'))
            $tsv = [IO.File]::ReadAllText((Join-Path $output 'table.tsv'))
            $report = [IO.File]::ReadAllText((Join-Path $output 'report.txt'))
            $preview = [IO.File]::ReadAllText((Join-Path $output 'preview.txt'))
            if (!$csv.StartsWith("Книга,Ошибки`r`n`"z,1`",0") -or !$tsv.StartsWith("Книга`tОшибки`r`nz,1`t0") -or
                $report -cne "Строка 1`r`nСтрока 2`r`nСтрока 3" -or !$preview.Contains('Неизменённый абзац 10')) {
                throw "Incorrect report contents at $output"
            }
            Write-Host "PASS $($theme.name) $dpi DPI $output"
        }
    }
    $passed = $true
} finally {
    foreach ($key in $variables) { [Environment]::SetEnvironmentVariable($key, $previous[$key]) }
    Complete-IsolatedFbeRuntime -Isolation $iso -Passed $passed
}
