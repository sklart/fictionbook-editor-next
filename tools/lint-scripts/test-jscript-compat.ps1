$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$parser = Join-Path $PSScriptRoot 'jscript-compat.js'
$fixtures = Join-Path $PSScriptRoot 'fixtures'
if(-not (Get-Command cscript.exe -ErrorAction SilentlyContinue)) { throw 'Windows Script Host cscript.exe is required for the JScript regression test.' }

# The parser accepts a runtime-shaped folder; use a temporary isolated copy so
# a modern token is verified by the real engine without executing it.
$temporary = Join-Path ([System.IO.Path]::GetTempPath()) ("fbe-jscript-" + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $temporary | Out-Null
try {
    Copy-Item -LiteralPath (Join-Path $fixtures 'jscript-valid.js') -Destination (Join-Path $temporary 'valid.js')
    [System.IO.File]::WriteAllText((Join-Path $temporary 'utf16.js'), 'var unicodeValue = 1;', [System.Text.Encoding]::Unicode)
    & cscript.exe //nologo $parser $temporary
    if($LASTEXITCODE -ne 0) { throw 'The compatible ES3 fixture was rejected by Microsoft JScript.' }
    $help = Join-Path $temporary 'Help'
    New-Item -ItemType Directory -Path $help | Out-Null
    $modern = Join-Path $fixtures 'jscript-modern-syntax.js'
    Copy-Item -LiteralPath $modern -Destination (Join-Path $help 'scripting-api.js')
    & cscript.exe //nologo $parser $temporary
    if($LASTEXITCODE -ne 0) { throw 'The system-browser help script was checked as Microsoft JScript.' }
    Copy-Item -LiteralPath $modern -Destination (Join-Path $temporary 'scripting-api.js')
    $modernResult = & cscript.exe //nologo $parser $temporary --list
    if($LASTEXITCODE -ne 0) { throw 'The JScript checker failed before analyzing the modern-syntax fixture.' }
    $failures = @($modernResult | Where-Object { $_ -match '^FAIL ' })
    if($failures.Count -ne 1 -or $failures[0] -notmatch '^FAIL runtime%2Fscripting-api\.js\|') {
        throw 'Microsoft JScript must reject the same filename outside Help.'
    }
} finally {
    Remove-Item -LiteralPath $temporary -Recurse -Force -ErrorAction SilentlyContinue
}
Write-Host 'Microsoft JScript modern-syntax regression passed.'
