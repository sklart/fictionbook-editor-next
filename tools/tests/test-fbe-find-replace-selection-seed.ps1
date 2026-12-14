<# Guards the consistent Design and Source policy for seeding a newly opened Find/Replace dialog. #>
[CmdletBinding()]
param()
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$design = Get-Content -Raw -LiteralPath (Join-Path $root 'src\fbe\FBEview.cpp')
$source = Get-Content -Raw -LiteralPath (Join-Path $root 'src\fbe\mainfrm.cpp')
$dialog = Get-Content -Raw -LiteralPath (Join-Path $root 'src\fbe\SearchReplace.h')
function Require([string]$text, [string]$pattern, [string]$description) { if($text -notmatch $pattern) { throw "Missing $description." } }
Require $design 'if \(!selection\.IsEmpty\(\) && selection\.GetLength\(\) <= 120 && selection\.FindOneOf\([^)]*\) < 0\)\s*m_fo\.pattern = selection;' 'Design useful-selection policy that retains the query otherwise'
Require $design '(?s)const bool openingFind.*?if \(openingFind\) SeedSearchPatternFromSelection' 'Design Find only seeds a newly opened dialog'
Require $design '(?s)const bool openingReplace.*?if \(openingReplace\) SeedSearchPatternFromSelection' 'Design Replace only seeds a newly opened dialog'
Require $source 'if \(!view\.RememberSourceDialogSelection\(source\)\) return false;' 'Source retains the expression for an already processed selection'
Require $source 'mode == XmlSearchMode::Extended\) selection = EncodeXmlSearchEscapes' 'Extended accepts a literal multiline selection'
Require $source 'mode == XmlSearchMode::Pcre2\) selection = QuoteXmlPcre2Literal' 'PCRE2 quotes the selected text'
foreach($dialogClass in @('CSciFindDlg', 'CSciReplaceDlg')) { Require $source ("class {0}[\s\S]*?PrefillSourceSelection\(\) override[\s\S]*?SeedSourceFindPattern" -f $dialogClass) "$dialogClass Source policy" }
Require $dialog 'PopulateXmlModeControl\(\);\s*PrefillSourceSelection\(\);' 'Source converts the selection after restoring the mode'
if($source -match "while \(\*p && \*p!='\\r'") { throw 'Source selection must not silently truncate a multiline selection.' }
if($dialog -match 'first=str') { throw 'Search history must not auto-select its first item.' }
function ShouldSeed([string]$selection) { return -not [string]::IsNullOrEmpty($selection) -and $selection.Length -le 120 -and $selection.IndexOfAny([char[]]"`r`n") -lt 0 }
foreach($value in @('word', 'short phrase', ('x' * 120))) { if(-not (ShouldSeed $value)) { throw 'Useful selection must seed the query.' } }
foreach($value in @('', ('x' * 121), "first`r`nsecond")) { if(ShouldSeed $value) { throw 'Unsuitable Design selection must leave the previous query intact.' } }
Write-Host 'Find/Replace selection prefill policy passed.'
