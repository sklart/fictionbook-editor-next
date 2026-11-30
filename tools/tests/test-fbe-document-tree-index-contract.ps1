<# Verifies ancestor lookup by COM identity and branch-local index maintenance. #>
[CmdletBinding()]
param()
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$header = Get-Content -Raw (Join-Path $root 'src\fbe\TreeView.h')
$source = Get-Content -Raw (Join-Path $root 'src\fbe\TreeView.cpp')
foreach($token in @('std::map<IUnknown*, HTREEITEM>', 'm_identity_index', 'RebuildStructureIndex', 'UpdateStructureIndex', 'm_tree_index_lookup_count', 'm_tree_linear_fallback_count')) {
    if($header -notmatch [regex]::Escape($token) -and $source -notmatch [regex]::Escape($token)) { throw "Document-tree index contract is missing: $token" }
}
$lookup = [regex]::Match($source, 'CTreeItem CTreeView::LocatePosition[\s\S]*?(?=void\s+CTreeView::EraseStructureItem)').Value
if(-not $lookup -or $lookup -notmatch 'm_identity_index\.find\(identity\)' -or $lookup -notmatch 'current = current->parentElement') { throw 'Selection lookup does not walk ancestors by identity.' }
if($lookup.IndexOf('m_identity_index.find') -gt $lookup.IndexOf('SearchUnder')) { throw 'Linear SearchUnder runs before the indexed lookup.' }
if($lookup -notmatch '\+\+m_tree_linear_fallback_count') { throw 'Linear fallback is not diagnosed.' }
if($lookup -match 'sourceIndex|RebuildStructureIndex') { throw 'Selection lookup still uses the mutable source index or rebuilds the tree index.' }
$full = [regex]::Match($source, 'void\s+CTreeView::GetDocumentStructure[\s\S]*?(?=\nvoid|\z)').Value
if($full -notmatch 'RebuildStructureIndex\(\)') { throw 'Full tree construction does not build the identity index.' }
$local = [regex]::Match($source, 'void\s+CTreeView::UpdateDocumentStructure[\s\S]*?(?=\nBOOL|\z)').Value
if($local -notmatch 'UpdateStructureIndex\(ii\.GetChild\(\), false\);[\s\S]*?CompareTreesAndSet\([\s\S]*?UpdateStructureIndex\(ii\.GetChild\(\), true\);' -or $local -match 'RebuildStructureIndex') { throw 'Structural update does not replace just its branch in the index.' }
if($header -notmatch 'EraseStructureItem\(item, element\);\s*element->Release\(\);') { throw 'Tree removal does not erase the identity before releasing it.' }
Write-Host 'Document tree identity index contract passed.'
