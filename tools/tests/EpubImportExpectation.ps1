function Assert-FbeEpubImportResult {
    param(
        [string]$InputPath, [string]$OutputPath, [bool]$ExpectSuccess,
        [int]$ExitCode, [string]$Stderr, [string]$LogPath
    )
    if ($ExpectSuccess) {
        if ($ExitCode -notin 0,1 -or ![IO.File]::Exists($OutputPath)) {
            throw "Valid EPUB import failed ($ExitCode): $LogPath"
        }
        try {
            [xml]$document = [IO.File]::ReadAllText($OutputPath)
        } catch {
            throw "Valid EPUB import produced malformed XML: $LogPath"
        }
        $text = $document.DocumentElement.InnerText
        if ($document.DocumentElement.LocalName -cne 'FictionBook' -or
            $document.DocumentElement.NamespaceURI -cne 'http://www.gribuser.ru/xml/fictionbook/2.0' -or
            !$text.Contains('FIRST_REQUIRED_CHAPTER') -or !$text.Contains('LAST_REQUIRED_CHAPTER')) {
            throw "Valid EPUB import lost the FB2 root or a required chapter: $LogPath"
        }
        return
    }

    $errorPrefix = '(?im)^' + [regex]::Escape($InputPath) + ': *\S'
    if ($ExitCode -ne 5 -or [IO.File]::Exists($OutputPath) -or $Stderr -notmatch $errorPrefix) {
        throw "Expected CLI refusal (exit 5, no FB2, input-specific diagnostic) for $InputPath, got exit ${ExitCode}: $LogPath"
    }
}
