[CmdletBinding()]
param()
$ErrorActionPreference='Stop'
$root=(Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$tokens=$null;$errors=$null
$ast=[Management.Automation.Language.Parser]::ParseFile((Join-Path $root 'tools/build/verify-release.ps1'),[ref]$tokens,[ref]$errors)
if($errors){throw 'Release gate parse failure'}
$calls=@($ast.FindAll({param($node) $node -is [Management.Automation.Language.CommandAst] -and $node.Extent.Text -match '^&\s*\(Join-Path[^\r\n]*test-issue64-runtime\.ps1'},$true))
if($calls.Count -ne 1){throw "Expected exactly one mandatory issue64 step, got $($calls.Count)"}
for($parent=$calls[0].Parent;$parent;$parent=$parent.Parent){if($parent -is [Management.Automation.Language.IfStatementAst] -or $parent -is [Management.Automation.Language.LoopStatementAst]){throw 'Issue64 runtime must be unconditional in the release gate'}}
if($calls[0].Extent.Text -notmatch '-Mode portable'){throw 'Mandatory issue64 test must use an isolated portable profile'}
if($calls[0].Extent.Text -notmatch '-DeferSettingsDiscovery'){throw 'Mandatory issue64 test must exercise delayed custom-control readiness'}
$menuCalls=@($ast.FindAll({param($node) $node -is [Management.Automation.Language.CommandAst] -and $node.Extent.Text -match '^&\s*\(Join-Path[^\r\n]*test-fbe-ui-defects-runtime\.ps1'},$true))
if($menuCalls.Count -ne 3){throw 'Expected three separate mandatory menu and Settings scenarios'}
foreach($required in @('-Part Menu -MenuCycles 1', '-Part Settings', '-ScaledMenuThemesOnly')) {
    $matching = @($menuCalls | Where-Object { $_.Extent.Text -match [regex]::Escape($required) })
    if($matching.Count -ne 1){throw "Missing or duplicated mandatory scenario $required"}
    for($parent=$matching[0].Parent;$parent;$parent=$parent.Parent){
        if($parent -is [Management.Automation.Language.IfStatementAst] -or $parent -is [Management.Automation.Language.LoopStatementAst]){
            throw "Scenario $required must be unconditional in the release gate"
        }
    }
}
Write-Host 'Issue64 mandatory release-step contract PASS'
