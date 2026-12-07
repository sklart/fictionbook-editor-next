[CmdletBinding()] param([string]$SourcePath = (Join-Path $PSScriptRoot '..\..\src\fbe\mainfrm.cpp'))
$source = Get-Content -LiteralPath $SourcePath -Raw
$importHandler = [regex]::Match($source, '(?ms)^LRESULT CMainFrame::OnToolsImport\(.*?^\}').Value
$importBook = [regex]::Match($source, '(?ms)^void CMainFrame::ImportBook\(.*?^\}').Value
$exportHandler = [regex]::Match($source, '(?ms)^LRESULT CMainFrame::OnToolsExport\(.*?^\}').Value
if ($importHandler -cnotmatch '\bImportBook\(wID\s*-\s*ID_IMPORT_BASE\)') {
    throw 'The import command must pass the import plug-in index to ImportBook.'
}
if ($importBook -cnotmatch 'm_plugins\.SetLastCommand\(static_cast<UINT>\(pluginIndex\s*\+\s*ID_IMPORT_BASE\)\)') {
    throw 'ImportBook must save the command ID for its import plug-in index.'
}
if ($exportHandler -cnotmatch 'wID\s*-=\s*ID_EXPORT_BASE;(?s:.*?)m_plugins\.SetLastCommand\(wID\s*\+\s*ID_EXPORT_BASE\)') {
    throw 'Export must restore the export command ID after converting it to a plug-in index.'
}
Write-Host 'Last Plugin routing passed.'
