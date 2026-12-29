function New-DevelopmentToolEntry {
    param($Name, $DisplayName, $Version, $Provider, $Repository, $Kind = 'DevelopmentTool', $Requirements)
    [pscustomobject]@{
        Name = $Name; DisplayName = $DisplayName; LocalVersion = $Version
        Provider = $Provider; Repository = $Repository; Kind = $Kind; Compatibility = $Requirements
    }
}

function Get-DevelopmentToolCatalog {
    $root = Get-ThirdPartyRepoRoot
    $quality = Get-Content -Raw (Join-Path $root 'tools/quality/toolchain.json') | ConvertFrom-Json
    $resources = Get-Content -Raw (Join-Path $PSScriptRoot 'toolbar-hidpi-tools.json') | ConvertFrom-Json
    $lock = Get-Content -Raw (Join-Path $root 'package-lock.json') | ConvertFrom-Json -AsHashtable
    $pvs = Get-Content -Raw (Join-Path $root 'tools/quality/pvs-studio.json') | ConvertFrom-Json
    if ($quality.'tracy-tools'.version -cne $quality.'tracy-source'.version) { throw 'Tracy source and capture tool pins disagree.' }

    New-DevelopmentToolEntry llvm-static 'LLVM (Clang-Tidy)' $quality.llvm.version github 'llvm/llvm-project' -Requirements 'Windows x64 Clang-Tidy and compile database compatibility'
    New-DevelopmentToolEntry llvm-runtime 'LLVM (UBSan and Coverage)' $quality.llvm.version github 'llvm/llvm-project' -Requirements 'Matching x64 host, i686 compiler-rt, clang-cl, lld-link, llvm-cov and llvm-profdata'
    New-DevelopmentToolEntry cppcheck Cppcheck $quality.cppcheck.version github 'cppcheck-opensource/cppcheck' -Requirements 'Windows CLI and diagnostics baseline'
    New-DevelopmentToolEntry osv-scanner OSV-Scanner $quality.osv.version github 'google/osv-scanner' -Requirements 'Windows x64 CLI, canary and exit codes'
    New-DevelopmentToolEntry tracy 'Tracy Profiler' $quality.'tracy-tools'.version github 'wolfpld/tracy' -Requirements 'Matching capture utilities and Win32 client'
    New-DevelopmentToolEntry pvs-studio PVS-Studio $pvs.release pvs $pvs.releasePage -Requirements 'Official Windows package and CompilerCommandsAnalyzer CLI'
    New-DevelopmentToolEntry pillow Pillow $resources.pillow pypi Pillow ResourceTool 'Python and reproducible raster output'
    New-DevelopmentToolEntry resvg-py resvg-py $resources.'resvg-py' pypi resvg-py ResourceTool 'Python and reproducible SVG rendering'
    New-DevelopmentToolEntry oxipng OxiPNG $resources.oxipng github 'shssoichiro/oxipng' ResourceTool 'Windows CLI and lossless optimization flags'
    New-DevelopmentToolEntry eslint ESLint $lock.packages.'node_modules/eslint'.version npm eslint -Requirements 'Node.js, configuration and existing lint rules'
}

function Get-CachedDevelopmentReleaseData {
    param([string]$Uri, [hashtable]$Cache, [switch]$Json)
    if (!$Cache.ContainsKey($Uri)) {
        try {
            $headers = @{ 'User-Agent' = 'FBeditor-third-party-update-check' }
            if ($Uri.StartsWith('https://api.github.com/') -and $env:GH_TOKEN) { $headers.Authorization = "Bearer $env:GH_TOKEN" }
            $response = Invoke-WebRequest -Uri $Uri -Headers $headers -TimeoutSec 40
            $Cache[$Uri] = @{ Data = if ($Json) { ConvertFrom-Json -AsHashtable -InputObject $response.Content } else { $response.Content } }
        } catch { $Cache[$Uri] = @{ Error = "Release lookup failed at $Uri ($($_.Exception.Message))" } }
    }
    if ($Cache[$Uri].Error) { throw $Cache[$Uri].Error }
    return ,$Cache[$Uri].Data
}

function ConvertTo-StableDevelopmentVersion {
    param([string]$Tag)
    if ($Tag -match '^(?:llvmorg-|v)?(?<version>\d+(?:\.\d+){1,3})$') {
        return $Matches.version
    }
}

function Get-WindowsReleaseAssetArchitecture {
    param([string]$Name)

    if ($Name -notmatch '(?i)windows|(?:^|[-_.])win(?:32|64)?(?:[-_.]|$)|x64-setup|w64' -or
        $Name -notmatch '(?i)\.(exe|msi|zip|7z|tar\.(gz|xz|zst))$') { return }
    if ($Name -match '(?i)(?:^|[-_.])(?:arm64|aarch64)(?:[-_.]|$)') { return 'ARM64' }
    if ($Name -match '(?i)(?:^|[-_.])(?:x86_64|amd64|x64|win64)(?:[-_.]|$)') { return 'x64' }
    if ($Name -match '(?i)(?:^|[-_.])(?:x86|i[3-6]86|win32)(?:[-_.]|$)') { return 'x86' }
    return 'Unknown'
}

function Get-DevelopmentToolUpdateInfo {
    param($Entry, [hashtable]$Cache)
    $result = [ordered]@{
        Name = $Entry.Name; DisplayName = $Entry.DisplayName; Kind = $Entry.Kind
        Repository = $Entry.Repository; LocalVersion = $Entry.LocalVersion
        RemoteVersion = $null; RemoteTag = $null; RemoteSource = $null; ReleaseUrl = $null
        Status = 'NeedsReview'; CompatibilityStatus = $null; Compatibility = $null; WindowsAssets = @(); WindowsArchitectures = @(); Error = $null
    }
    try {
        if (!(ConvertTo-StableDevelopmentVersion $Entry.LocalVersion)) { throw "Invalid pinned version for $($Entry.Name)." }
        $name = $Entry.Repository
        $candidates = @(switch ($Entry.Provider) {
            github {
                $result.RemoteSource = "https://github.com/$name/releases"
                foreach ($release in (Get-CachedDevelopmentReleaseData "https://api.github.com/repos/$name/releases?per_page=100" $Cache -Json)) {
                    if ($release.draft -or $release.prerelease -or !$release.published_at) { continue }
                    $version = ConvertTo-StableDevelopmentVersion $release.tag_name
                    if ($version) {
                        @{ Version = $version; Tag = $release.tag_name; Url = $release.html_url
                           WindowsAssets = @($release.assets.name | Where-Object { Get-WindowsReleaseAssetArchitecture $_ }) }
                    }
                }
            }
            pypi {
                $result.RemoteSource = "https://pypi.org/project/$name/"
                $data = Get-CachedDevelopmentReleaseData "https://pypi.org/pypi/$name/json" $Cache -Json
                foreach ($key in $data.releases.Keys) {
                    if ((ConvertTo-StableDevelopmentVersion $key) -and @($data.releases[$key] | Where-Object { !$_.yanked }).Count) {
                        @{ Version = $key; Tag = $key; Url = "https://pypi.org/project/$name/$key/" }
                    }
                }
            }
            npm {
                $result.RemoteSource = "https://www.npmjs.com/package/$name"
                $data = Get-CachedDevelopmentReleaseData "https://registry.npmjs.org/$name" $Cache -Json
                foreach ($key in $data.versions.Keys) {
                    if ((ConvertTo-StableDevelopmentVersion $key) -and !$data.versions[$key].deprecated -and $data.time[$key]) {
                        @{ Version = $key; Tag = $key; Url = "https://www.npmjs.com/package/$name/v/$key" }
                    }
                }
            }
            pvs {
                $result.RemoteSource = $name
                $page = Get-CachedDevelopmentReleaseData $name $Cache
                if ($page -match '(?is)<h1\b[^>]*>\s*What(?:[\u2019\u2032\x27]|&#x27;)s new in PVS-Studio\s+(?<version>\d+\.\d+(?:\.\d+)?)\s*</h1>') {
                    $version = $Matches.version
                    @{ Version = $version; Tag = $version; Url = $name }
                }
            }
        })
        $latest = $candidates | Sort-Object { [version]$_.Version } -Descending | Select-Object -First 1
        if ($latest) {
            $result.RemoteVersion = $latest.Version
            $result.RemoteTag = $latest.Tag
            $result.ReleaseUrl = $latest.Url
            # Pad omitted components so 8.02 and 8.2.0 compare as the same release.
            $local = [version](($Entry.LocalVersion + '.0.0.0').Split('.')[0..3] -join '.')
            $remote = [version](($latest.Version + '.0.0.0').Split('.')[0..3] -join '.')
            $result.Status = if ($local -lt $remote) { 'UpdateAvailable' } elseif ($local -gt $remote) { 'LocalNewer' } else { 'UpToDate' }
            if ($Entry.Provider -eq 'github') {
                $result.WindowsAssets = $latest.WindowsAssets
                $result.WindowsArchitectures = @($latest.WindowsAssets | ForEach-Object { Get-WindowsReleaseAssetArchitecture $_ } | Sort-Object -Unique)
            }
            if ($result.Status -eq 'UpdateAvailable') {
                $result.CompatibilityStatus = 'CompatibilityNotVerified'
                $result.Compatibility = "compatibility not verified. Check $($Entry.Compatibility)."
                if ($Entry.Provider -eq 'github') {
                    $assets = if ($result.WindowsAssets.Count) { $result.WindowsAssets -join ', ' } else { 'none identified by file name' }
                    $result.Compatibility += " Windows assets in release metadata: $assets."
                }
                if ($Entry.Name -eq 'llvm-runtime' -and $Entry.LocalVersion -eq '21.1.8' -and $latest.Version -eq '23.1.7') {
                    $result.Status = 'UpdateBlocked'
                    $result.CompatibilityStatus = 'UpdateBlocked'
                    $result.Compatibility = 'The verified Windows x64 archive and MSI lack i386 UBSan and profile libraries. Recheck when matching i386 compiler-rt can be built reproducibly or a new release supplies it.'
                } elseif ($Entry.Name -ceq 'resvg-py' -and $Entry.Provider -ceq 'pypi' -and
                          $Entry.LocalVersion -ceq '0.5.0' -and $latest.Version -ceq '0.6.0') {
                    $result.Status = 'UpdateBlocked'
                    $result.CompatibilityStatus = 'UpdateBlocked'
                    $result.Compatibility = 'With Python 3.15.3, Pillow 13.0.0 and OxiPNG 10.2.1, resvg-py 0.6.0 changes RGBA pixels in all 11 committed toolbar PNGs and fails generate-toolbar-hidpi.py --check.'
                } elseif ($Entry.Name -in 'llvm-static','llvm-runtime','osv-scanner' -and 'x64' -notin $result.WindowsArchitectures) {
                    $result.Status = 'UpdateBlocked'
                    $result.CompatibilityStatus = 'UpdateBlocked'
                    $result.Compatibility = "No confirmed official Windows x64 package. Published Windows architectures: $($result.WindowsArchitectures -join ', '). Recheck release assets on every run."
                }
            }
        } else { throw 'No stable published release could be determined.' }
    } catch { $result.Status = 'Error'; $result.Error = $_.Exception.Message }
    [pscustomobject]$result
}
