#Requires -Version 7.0
<# Compare the XML infosets of two schema-valid FB2 documents. #>
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Expected,
    [Parameter(Mandatory)][string]$Actual
)

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$fb2 = 'http://www.gribuser.ru/xml/fictionbook/2.0'
$schemas = [Xml.Schema.XmlSchemaSet]::new()
$schemas.XmlResolver = [Xml.XmlUrlResolver]::new()
$null = $schemas.Add($fb2, (Join-Path $root 'runtime\FictionBook.xsd'))

function Read-Fb2([string]$Path) {
    $document = [Xml.XmlDocument]::new()
    $document.PreserveWhitespace = $true
    $document.Schemas = $schemas
    $settings = [Xml.XmlReaderSettings]::new()
    $reader = [Xml.XmlReader]::Create((Resolve-Path -LiteralPath $Path).Path, $settings)
    try { $document.Load($reader) } finally { $reader.Dispose() }
    $document.Validate($null)
    return $document
}

function Add-Children([Xml.XmlNode]$Node, [Collections.Generic.List[string]]$Tokens) {
    $type = if ($Node -is [Xml.XmlElement]) { $Node.SchemaInfo.SchemaType }
    $elementOnly = $Node.NodeType -eq [Xml.XmlNodeType]::Document -or
        ($type -is [Xml.Schema.XmlSchemaComplexType] -and
            $type.ContentType -in @([Xml.Schema.XmlSchemaContentType]::ElementOnly, [Xml.Schema.XmlSchemaContentType]::Empty))
    $binary = $Node.NamespaceURI -eq $fb2 -and $Node.LocalName -eq 'binary'
    $text = [Text.StringBuilder]::new()
    foreach ($child in $Node.ChildNodes) {
        if ($child.NodeType -in @('Text','CDATA','Whitespace','SignificantWhitespace')) {
            if (!$elementOnly -or $child.Value -notmatch '^[ \t\r\n]*$') { $null = $text.Append($child.Value) }
            continue
        }
        if ($text.Length -and !$binary) { $Tokens.Add('#text ' + $text.ToString()); $null = $text.Clear() }
        switch ($child.NodeType) {
            'Element' {
                $Tokens.Add(('<{0}>{1}' -f $child.NamespaceURI, $child.LocalName))
                $attributes = [Collections.Generic.List[string]]::new()
                foreach ($attribute in $child.Attributes) {
                    if ($attribute.NamespaceURI -ne 'http://www.w3.org/2000/xmlns/') {
                        $attributes.Add(('@{0} {1}={2}' -f $attribute.NamespaceURI, $attribute.LocalName, $attribute.Value))
                    }
                }
                $attributes.Sort([StringComparer]::Ordinal)
                $Tokens.AddRange($attributes)
                Add-Children $child $Tokens
                $Tokens.Add('</>')
            }
            'Comment' { $Tokens.Add('#comment ' + $child.Value) }
            'ProcessingInstruction' { $Tokens.Add('<?' + $child.Name + ' ' + $child.Value) }
            'XmlDeclaration' { }
            default { throw "Unexpected XML node type $($child.NodeType)" }
        }
    }
    if ($binary) {
        $bytes = [Convert]::FromBase64String($text.ToString())
        $Tokens.Add('#binary ' + [Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($bytes)))
    } elseif ($text.Length) {
        $Tokens.Add('#text ' + $text.ToString())
    }
}

$left = [Collections.Generic.List[string]]::new()
$right = [Collections.Generic.List[string]]::new()
Add-Children (Read-Fb2 $Expected) $left
Add-Children (Read-Fb2 $Actual) $right
for ($index = 0; $index -lt [Math]::Max($left.Count, $right.Count); ++$index) {
    $before = if ($index -lt $left.Count) { $left[$index] } else { '<end>' }
    $after = if ($index -lt $right.Count) { $right[$index] } else { '<end>' }
    if (![string]::Equals($before, $after, [StringComparison]::Ordinal)) {
        throw "FB2 structure differs at XML token $index (expected [$before], actual [$after])."
    }
}
Write-Host "Semantic FB2 comparison passed ($($left.Count) XML tokens)."
