param(
    [Parameter(Mandatory=$true)] [ValidatePattern('^final-[0-9a-f]{12}$')] [string]$Label
)

$ErrorActionPreference = 'Stop'
$os = Get-WmiObject -Class Win32_OperatingSystem
$cpu = @(Get-WmiObject -Class Win32_Processor)
if ($os.Version -ne '6.1.7601' -or $os.ServicePackMajorVersion -ne 1 -or
    [IntPtr]::Size -ne 4 -or $env:PROCESSOR_ARCHITEW6432 -or $env:PROCESSOR_ARCHITECTURE -ne 'x86' -or
    @($cpu | Where-Object {$_.AddressWidth -ne 32}).Count) {
    throw 'This harness requires x86 Windows 7 SP1. WoW64 is not an x86 operating system.'
}

$inputRoot = '\\VBOXSVR\FBE_CI21_INPUT'
$result = Join-Path '\\VBOXSVR\FBE_CI21_RESULT' $Label
$shellInput = Join-Path $inputRoot "$Label-shell"
$portableInput = Join-Path $inputRoot "portable-$Label"
$dependencies = @(
    'installer-3012.ps1', 'smoke-local-final.ps1', 'guest-hash-3012.ps1', 'gui-edit.ps1',
    'script-native-3012.cmd', 'wic-3012.ps1', 'formats-3012.ps1', 'spellcheck-3012.ps1',
    'spell-corpus-3012.ps1', 'file-close-3012.cmd', 'search.fb2', 'validate.fb2', "$Label-setup.exe"
)
$required = @($dependencies | ForEach-Object {Join-Path $inputRoot $_})
$required += @('shell-x86.exe','property-x86.exe','FBShell-x86.dll','cover.fb2' | ForEach-Object {Join-Path $shellInput $_})
$required += @('FBE.exe','FBV.exe','FBEConvertCLI.exe' | ForEach-Object {Join-Path $portableInput $_})
foreach ($file in $required) { if (!(Test-Path -LiteralPath $file -PathType Leaf)) {throw "Missing test input: $file"} }
if (Test-Path -LiteralPath $result) {throw 'Use a fresh guest snapshot and a clean, separate results share.'}
New-Item -ItemType Directory -Path $result | Out-Null

$report = Join-Path $result 'x86-acceptance.tsv'
$script:failed = $false
"check`tstatus`texitCode" | Set-Content -LiteralPath $report -Encoding UTF8
function Record([string]$name, [string]$status, [string]$code) {
    "$name`t$status`t$code" | Add-Content -LiteralPath $report -Encoding UTF8
    if ($status -eq 'FAIL') {$script:failed = $true}
}
function Invoke-GuestCheck([string]$name, [string]$file) {
    $scriptPath = Join-Path $inputRoot $file
    $log = Join-Path $result "$name.console.log"
    if ($file.EndsWith('.ps1')) {
        & "$PSHOME\powershell.exe" -NoProfile -STA -ExecutionPolicy Bypass -File $scriptPath -Label $Label > $log 2>&1
    } else {
        & $env:ComSpec /d /c "`"$scriptPath`" $Label" > $log 2>&1
    }
    $code = $LASTEXITCODE
    Record $name $(if ($code -eq 0) {'PASS'} else {'FAIL'}) $code
}

$os | Select-Object Version,ServicePackMajorVersion,OSArchitecture | Format-List | Out-File (Join-Path $result 'guest-os.txt')
Invoke-GuestCheck 'clean-install-uninstall' 'installer-3012.ps1'
Invoke-GuestCheck 'portable-fbv-xml-search' 'smoke-local-final.ps1'
Invoke-GuestCheck 'guest-hashes' 'guest-hash-3012.ps1'
Invoke-GuestCheck 'save-and-undo-redo' 'gui-edit.ps1'
Invoke-GuestCheck 'jscript' 'script-native-3012.cmd'
Invoke-GuestCheck 'wic-x86' 'wic-3012.ps1'
Invoke-GuestCheck 'import-export' 'formats-3012.ps1'
Invoke-GuestCheck 'hunspell' 'spellcheck-3012.ps1'
Invoke-GuestCheck 'spellcheck-scroll' 'spell-corpus-3012.ps1'
Invoke-GuestCheck 'file-close' 'file-close-3012.cmd'

$shellWork = Join-Path $env:TEMP ('fbe-shell-x86-' + [Guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $shellWork | Out-Null
foreach ($name in 'shell-x86.exe','property-x86.exe','FBShell-x86.dll','cover.fb2') {
    Copy-Item -LiteralPath (Join-Path $shellInput $name) -Destination $shellWork
}
$dll = Join-Path $shellWork 'FBShell-x86.dll'
$book = Join-Path $shellWork 'cover.fb2'
& certutil.exe -hashfile $dll SHA256 > (Join-Path $result 'shell-x86-sha256.txt')
foreach ($name in 'shell-x86','property-x86') {
    $log = Join-Path $result "$name.log"
    & (Join-Path $shellWork "$name.exe") $dll $book > $log 2>&1
    $code = $LASTEXITCODE
    Record $name $(if ($code -eq 0) {'PASS'} else {'FAIL'}) $code
}

Record 'upgrade-from-official-3.0.12' 'NOT_RUN' '-'
Record 'installed-first-launch' 'NOT_RUN' '-'
Record 'settings-after-restart' 'NOT_RUN' '-'
Record 'profile-transfer-and-handle-refusal' 'NOT_RUN' '-'
if ($failed) {exit 1}
exit 0
