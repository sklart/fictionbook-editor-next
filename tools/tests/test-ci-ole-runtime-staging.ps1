[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '../build/ArtifactTasks.ps1')
. (Join-Path $PSScriptRoot 'CiOleRuntimeStaging.ps1')
$repo = (Get-FbeArtifactPolicy).Paths.Repository

Invoke-FbeArtifactTask -Name 'ci-ole-staging-contract' -Kind Scratch -Operation {
    foreach ($full in @($false, $true)) {
        $staging = Join-Path $env:TEMP "ole-$full"
        Copy-FbeCiOleRuntimeStaging $repo $staging -FullNativeMatrix:$full
        $expected = @(Get-FbeCiOleStagedFiles -FullNativeMatrix:$full)
        $files = @(Get-FbeArtifactTree $staging | Where-Object { !$_.PSIsContainer })
        if ($files.Count -ne $expected.Count -or (Test-Path (Join-Path $staging 'test-fbe-scripting-stage3c.ps1'))) {
            throw 'OLE staging contains a duplicate or an unexpected file.'
        }
        foreach ($entry in 'test-fbe-scripting-stage3c.ps1','test-fbe-native-copy-paste-runtime.ps1') {
            & {
                $entryPath = Join-Path $staging "tools/tests/$entry"
                if (!(Test-Path -LiteralPath $entryPath -PathType Leaf)) { throw "Missing entry point: $entryPath" }
                . (Join-Path (Split-Path -Parent $entryPath) 'RuntimeTestIsolation.ps1')
                $runtimeRoot = Get-IsolatedFbeRoot
                if ($runtimeRoot -ine (Join-Path $staging 'out/r')) { throw 'OLE runtime escaped its staging root.' }
                $saved = $env:FBE_RUNTIME_FAILURE_ARTIFACTS
                try {
                    $env:FBE_RUNTIME_FAILURE_ARTIFACTS = Join-Path $staging 'evidence'
                    $runtime = New-IsolatedFbeScratchDirectory -Name 'ole-contract'
                    [IO.File]::WriteAllText((Join-Path $runtime.Root 'result.txt'), 'controlled OLE staging evidence')
                    $passed = $entry -eq 'test-fbe-scripting-stage3c.ps1'
                    Complete-IsolatedFbeRuntime -Isolation $runtime -Passed $passed
                    if (Test-Path -LiteralPath $runtime.Root) { throw 'Private OLE runtime remained after finalization.' }
                    $result = Join-Path $env:FBE_RUNTIME_FAILURE_ARTIFACTS ((Split-Path -Leaf $runtime.Root) + '/result.txt')
                    if ((Test-Path -LiteralPath $result -PathType Leaf) -eq $passed) {
                        throw 'Private OLE failure evidence retention did not match the test outcome.'
                    }
                } finally { $env:FBE_RUNTIME_FAILURE_ARTIFACTS = $saved }
            }
        }
        Remove-Item -LiteralPath (Join-Path $staging 'tools/build/ArtifactPolicy.psd1')
        $rejected = $false
        try { Assert-FbeCiOleRuntimeStaging $staging -FullNativeMatrix:$full }
        catch {
            if ($_.Exception.Message -notlike '*missing tools/build/ArtifactPolicy.psd1*') { throw }
            $rejected = $true
        }
        if (!$rejected) { throw 'Incomplete OLE staging passed preflight.' }
    }
}
Write-Host 'Private OLE staging PASS: isolated paths, focused and extended dependencies, missing-policy rejection and fixture cleanup.'
