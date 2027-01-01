function Get-FbeCiOleStagedFiles([switch]$FullNativeMatrix) {
    'tools/build/ArtifactTasks.ps1'
    'tools/build/ArtifactPolicy.psd1'
    'tools/tests/RuntimeTestIsolation.ps1'
    'tools/tests/test-fbe-scripting-stage3c.ps1'
    'tools/tests/test-fbe-native-copy-paste-runtime.ps1'
    if ($FullNativeMatrix) {
        'tools/tests/RuntimeClipboardSnapshot.ps1'
        'tools/tests/test-fbe-html-paste-runtime.ps1'
        'tools/tests/test-named-palette-core-runtime.ps1'
    }
}

function Assert-FbeCiOleRuntimeStaging([string]$StagingRoot, [switch]$FullNativeMatrix) {
    $root = [IO.Path]::GetFullPath($StagingRoot)
    foreach ($relative in Get-FbeCiOleStagedFiles -FullNativeMatrix:$FullNativeMatrix) {
        $file = Join-Path $root $relative
        if (!(Test-Path -LiteralPath $file -PathType Leaf)) {
            throw "Private OLE staging is missing $relative at $root."
        }
        Assert-FbeArtifactPath $file
    }
    # Import from the staged path in a child scope. This verifies the actual
    # helper and PSD1 lookup without replacing the launcher's artifact policy.
    & {
        . (Join-Path $root 'tools/tests/RuntimeTestIsolation.ps1')
        $policy = Get-FbeArtifactPolicy
        if ($policy.Paths.Repository -ine $root) { throw 'Private OLE artifact policy resolved outside its staging root.' }
    }
}

function Copy-FbeCiOleRuntimeStaging([string]$RepositoryRoot, [string]$StagingRoot, [switch]$FullNativeMatrix) {
    Assert-FbeArtifactPath $StagingRoot
    foreach ($relative in Get-FbeCiOleStagedFiles -FullNativeMatrix:$FullNativeMatrix) {
        $source = Join-Path $RepositoryRoot $relative
        if (!(Test-Path -LiteralPath $source -PathType Leaf)) {
            throw "Cannot prepare private OLE staging: missing source $relative."
        }
        $target = Join-Path $StagingRoot $relative
        Assert-FbeArtifactPath $target
        [IO.Directory]::CreateDirectory((Split-Path -Parent $target)) | Out-Null
        Copy-Item -LiteralPath $source -Destination $target -ErrorAction Stop
    }
    Assert-FbeCiOleRuntimeStaging $StagingRoot -FullNativeMatrix:$FullNativeMatrix
}
