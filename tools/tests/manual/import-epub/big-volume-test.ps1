<# Runs FBEConvertCLI against an explicitly supplied EPUB corpus. #>
[CmdletBinding()]
param([Parameter(Mandatory)][string]$InputDirectory, [string]$ConvertExecutable, [string]$OutputDirectory, [int]$MaxFiles = 0, [switch]$Resume)

$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..\..\..\..')).Path
if (-not (Test-Path -LiteralPath $InputDirectory -PathType Container)) { throw "InputDirectory does not exist: $InputDirectory" }
if (-not $ConvertExecutable) { $ConvertExecutable = Join-Path $repoRoot 'out\Release\FBEConvertCLI.exe' }
if (-not (Test-Path -LiteralPath $ConvertExecutable -PathType Leaf)) { throw "FBEConvertCLI.exe not found: $ConvertExecutable" }
if (-not $OutputDirectory) { $OutputDirectory = Join-Path $repoRoot ('out\manual\import-epub\run-' + (Get-Date -Format 'yyyyMMdd-HHmmss')) }
New-Item -ItemType Directory -Force -Path $OutputDirectory | Out-Null
$reportPath = Join-Path $OutputDirectory 'epub-import.csv'
$arguments = @('import', $InputDirectory, '--output', $OutputDirectory, '--format', 'epub',
    '--recursive', '--preserve-tree', '--epub-preset', 'full', '--set', 'import-epub.WriteImportLog=1',
    '--set', 'import-epub.SvgConversionMode=1', '--progress-every', '1', '--report', $reportPath)
if ($Resume) { $arguments += '--skip-existing' } else { $arguments += '--overwrite' }
if ($MaxFiles -gt 0) { $arguments += @('--limit', $MaxFiles) }
& $ConvertExecutable @arguments
if ($LASTEXITCODE -notin 0,1) { throw "FBEConvertCLI failed: $LASTEXITCODE. Report: $reportPath" }
Write-Host "Report: $reportPath"
