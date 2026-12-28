[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$FbeConvertExe,
    [Parameter(Mandatory)][string]$WorkRoot,
    [ValidateSet('Win32', 'x64')][string]$Platform = 'x64'
)

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$sourceRuntime = Split-Path -Parent (Resolve-Path -LiteralPath $FbeConvertExe).Path
$work = (New-Item -ItemType Directory -Force $WorkRoot).FullName
$runtime = Join-Path $work 'runtime'
$plugins = Join-Path $runtime 'Plugins'
New-Item -ItemType Directory -Force $plugins | Out-Null
$faultHeader = [Security.SecurityElement]::Escape((Join-Path $PSScriptRoot 'print-pdf-io-fault.h'))
$targets = Join-Path $work 'PdfIoFault.targets'
@"
<Project>
  <ItemGroup>
    <ClCompile Update="PrintPdfWriter.cpp">
      <ForcedIncludeFiles>$faultHeader;%(ForcedIncludeFiles)</ForcedIncludeFiles>
    </ClCompile>
  </ItemGroup>
</Project>
"@ | Set-Content -LiteralPath $targets -Encoding utf8
$arch = if ($Platform -eq 'Win32') { 'x86' } else { 'x64' }
. (Join-Path $root 'tools/build/Import-VsDevEnvironment.ps1') -Arch $arch -PlatformToolset v143 -VcVarsVersion 14.44
$build = @(
    (Join-Path $root 'src/export-pdf/ExportPDF.vcxproj'), '/nologo', '/m:1', '/v:minimal',
    '/p:Configuration=Release', "/p:Platform=$Platform", '/p:TreatWarningAsError=true', '/p:BuildProjectReferences=false',
    "/p:OutDir=$plugins/", "/p:IntDir=$work/obj/", "/p:ForceImportAfterCppTargets=$targets"
)
& msbuild.exe @build
if ($LASTEXITCODE) { throw 'Could not build the PDF writer with simulated I/O faults.' }
Copy-Item -LiteralPath $FbeConvertExe -Destination "$runtime/FBEConvertCLI.exe"
Copy-Item -LiteralPath "$sourceRuntime/Plugins/plugins.json" -Destination $plugins
[IO.File]::WriteAllText("$runtime/portable.ini", "[Portable]`r`nDataPath=ProfileA`r`n")
& (Join-Path $root 'tools/localization/export-runtime-lang.ps1') -OutputDirectory "$runtime/Lang"
if ($LASTEXITCODE) { throw 'Could not export the language packages.' }
$source = Join-Path $work 'book.fb2'
Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'fb2-validate-valid-smoke.fb2') -Destination $source
$sourceHash = (Get-FileHash -LiteralPath $source).Hash
$previous = Join-Path $work 'previous.pdf'
$cli = Join-Path $runtime 'FBEConvertCLI.exe'
$previousLocale = $env:FBE_NEXT_UI_LOCALE
$previousFault = $env:FBE_NEXT_TEST_PDF_IO_FAULT
try {
    $env:FBE_NEXT_TEST_PDF_IO_FAULT = $null
    & $cli export $source --format pdf --output-file $previous --no-report
    if ($LASTEXITCODE) { throw 'Could not prepare the previous PDF.' }
    $previousHash = (Get-FileHash -LiteralPath $previous).Hash
    foreach ($case in @(
        @{ Name = 'write-existing'; Fault = 'w'; Previous = $true; Locale = 'ru-RU'; Code = -2147024784 },
        @{ Name = 'write-new'; Fault = 'w'; Previous = $false; Locale = 'en-US'; Code = -2147024784 },
        @{ Name = 'close-existing'; Fault = 'c'; Previous = $true; Locale = 'ru-RU'; Code = -2147024857 },
        @{ Name = 'short-existing'; Fault = 's'; Previous = $true; Locale = 'en-US'; Code = -2147287011 }
    )) {
        $folder = Join-Path $work $case.Name
        New-Item -ItemType Directory $folder | Out-Null
        $target = Join-Path $folder 'result.pdf'
        if ($case.Previous) { Copy-Item -LiteralPath $previous -Destination $target }
        $env:FBE_NEXT_TEST_PDF_IO_FAULT = $case.Fault
        $env:FBE_NEXT_UI_LOCALE = $case.Locale
        $report = Join-Path $work ($case.Name + '.json')
        & $cli export $source --format pdf --output-file $target --overwrite --report $report
        if ($LASTEXITCODE -ne 5) { throw "Expected a failed PDF job in $($case.Name)." }
        $jobs = (Get-Content -LiteralPath $report -Raw | ConvertFrom-Json).jobs
        $strings = (Get-Content -LiteralPath "$runtime/Lang/$($case.Locale)/fbe.json" -Raw | ConvertFrom-Json).strings
        $key = if ($case.Fault -eq 's') { 'fbe.export_pdf.report.write_failed' } else { 'fbe.export_pdf.report.disk_full' }
        if ($jobs.Count -ne 1 -or $jobs[0].status -ne 'error' -or
            !$jobs[0].message.Contains($strings.$key) -or !$jobs[0].message.Contains([string]$case.Code)) {
            throw "Unexpected PDF diagnostic in $($case.Name)."
        }
        if ($case.Previous -and (Get-FileHash -LiteralPath $target).Hash -cne $previousHash) {
            throw "The previous PDF changed in $($case.Name)."
        }
        if (@(Get-ChildItem -LiteralPath $folder -Force).Count -ne [int]$case.Previous) {
            throw "A failed operation left an output or staging file in $folder."
        }
    }
    if ((Get-FileHash -LiteralPath $source).Hash -cne $sourceHash) { throw 'The input FB2 changed.' }
} finally {
    $env:FBE_NEXT_UI_LOCALE = $previousLocale
    $env:FBE_NEXT_TEST_PDF_IO_FAULT = $previousFault
}
Write-Host "PDF write and close fault tests passed ($Platform). Evidence: $work"
$global:LASTEXITCODE = 0
