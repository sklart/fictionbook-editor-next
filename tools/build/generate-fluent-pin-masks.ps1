[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$OutputDirectory,
    [switch]$Check
)

$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$sourceDirectory = Join-Path $repoRoot 'src\fbe\res\icons\fluent-pin'
$outputPath = Join-Path $OutputDirectory 'FluentPinMasks.generated.h'
Add-Type -AssemblyName PresentationCore
Add-Type -AssemblyName WindowsBase

function Add-SvgMask($TargetLines, [string]$Source, [string]$Name, [int]$Size) {
    [xml]$svg = Get-Content -LiteralPath $Source -Raw -Encoding UTF8
    if(@($svg.svg.path).Count -ne 1 -or $svg.svg.width -ne $svg.svg.height) {
        throw "Unsupported icon SVG: $Source"
    }
    $visual = [System.Windows.Media.DrawingVisual]::new()
    $drawing = $visual.RenderOpen()
    $scale = $Size / [int]$svg.svg.width
    $drawing.PushTransform([System.Windows.Media.ScaleTransform]::new($scale,$scale))
    $drawing.DrawGeometry([System.Windows.Media.Brushes]::Black, $null, [System.Windows.Media.Geometry]::Parse($svg.svg.path.d))
    $drawing.Pop()
    $drawing.Close()
    $bitmap = [System.Windows.Media.Imaging.RenderTargetBitmap]::new($Size,$Size,96,96,[System.Windows.Media.PixelFormats]::Pbgra32)
    $bitmap.Render($visual)
    $pixels = [byte[]]::new($Size * $Size * 4)
    $bitmap.CopyPixels($pixels,$Size * 4,0)
    $mask = [System.Collections.Generic.List[string]]::new()
    for($index=0; $index -lt $Size * $Size; ++$index) { $mask.Add($pixels[$index * 4 + 3].ToString()) }
    if(-not ($mask | Where-Object { $_ -ne '0' } | Select-Object -First 1)) { throw "Empty icon mask: $Source" }
    $TargetLines.Add("static const unsigned char $Name[] = {")
    for($offset=0; $offset -lt $mask.Count; $offset+=32) {
        $last=[Math]::Min($offset+31,$mask.Count-1)
        $TargetLines.Add('    ' + (($mask[$offset..$last]) -join ', ') + ',')
    }
    $TargetLines.Add('};')
}

$lines = [System.Collections.Generic.List[string]]::new()
$lines.Add('// Generated from Microsoft Fluent UI System Icons Pin SVGs. Do not edit.')
$lines.Add('#pragma once')
$lines.Add('namespace FbeFluentPin {')
$lines.Add('struct Mask { int size; const unsigned char* alpha; };')
foreach($size in 16,20,24,28,32) {
    foreach($style in 'regular','filled') {
        $source = Join-Path $sourceDirectory "ic_fluent_pin_${size}_${style}.svg"
        if(-not (Test-Path -LiteralPath $source)) { throw "Missing Fluent Pin asset: $source" }
        Add-SvgMask $lines $source "kPin${size}${style}" $size
    }
}
$lines.Add('inline Mask Select(unsigned dpi, bool pinned) {')
$lines.Add('    const int size = dpi < 108 ? 16 : dpi < 132 ? 20 : dpi < 156 ? 24 : dpi < 180 ? 28 : 32;')
$lines.Add('    switch(size) {')
foreach($size in 16,20,24,28) { $lines.Add("    case ${size}: return { ${size}, pinned ? kPin${size}filled : kPin${size}regular };") }
$lines.Add('    default: return { 32, pinned ? kPin32filled : kPin32regular };')
$lines.Add('    }')
$lines.Add('}')
$lines.Add('}')
function Publish-Masks([string]$Path, $SourceLines) {
    $content = ($SourceLines -join "`n") + "`n"
    if((Test-Path -LiteralPath $Path) -and [IO.File]::ReadAllText($Path) -ceq $content) { return }
    if($Check) { throw "Stale icon masks: $Path" }
    [IO.Directory]::CreateDirectory($OutputDirectory) | Out-Null
    [IO.File]::WriteAllText($Path,$content,[Text.UTF8Encoding]::new($false))
}
Publish-Masks $outputPath $lines

$gear = [System.Collections.Generic.List[string]]::new()
$gear.Add('// Generated from Bootstrap Icons 1.13.1 (MIT), gear-fill.svg. Do not edit.')
$gear.Add('#pragma once')
$gear.Add('namespace FbeFormatGear {')
$gear.Add('struct Mask { int size; const unsigned char* alpha; };')
foreach($size in 14,17,21,24,28) {
    Add-SvgMask $gear (Join-Path $repoRoot 'src\fbe\res\icons\bootstrap-gear-fill.svg') "kGear$size" $size
}
$gear.Add('inline Mask Select(unsigned dpi) {')
foreach($entry in @(@(108,14),@(132,17),@(156,21),@(180,24))) {
    $gear.Add("    if (dpi < $($entry[0])) return { $($entry[1]), kGear$($entry[1]) };")
}
$gear.Add('    return { 28, kGear28 };')
$gear.Add('}')
$gear.Add('}')
Publish-Masks (Join-Path $OutputDirectory 'FormatSettingsGear.generated.h') $gear
Write-Host "UI icon masks available: $OutputDirectory"
