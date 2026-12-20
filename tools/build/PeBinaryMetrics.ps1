function Get-FbePeMetrics {
    param([Parameter(Mandatory)][string]$Path)

    $bytes = [IO.File]::ReadAllBytes($Path)
    function Read-U16([int]$Offset) { [BitConverter]::ToUInt16($bytes, $Offset) }
    function Read-U32([int]$Offset) { [BitConverter]::ToUInt32($bytes, $Offset) }

    if ($bytes.Length -lt 64 -or (Read-U16 0) -ne 0x5a4d) { throw "Invalid DOS header: $Path" }
    $pe = [long](Read-U32 60)
    if ($pe + 24 -gt $bytes.Length -or (Read-U32 $pe) -ne 0x4550) { throw "Invalid PE header: $Path" }
    $optional = $pe + 24
    $optionalSize = Read-U16 ($pe + 20)
    $numberOfSections = Read-U16 ($pe + 6)
    $sectionTable = $optional + $optionalSize
    if ($optionalSize -lt 96 -or $sectionTable + 40 * $numberOfSections -gt $bytes.Length) {
        throw "Truncated PE headers: $Path"
    }
    $magic = Read-U16 $optional
    if ($magic -ne 0x10b -and $magic -ne 0x20b) { throw "Unknown PE optional header: $Path" }
    $pe32Plus = $magic -eq 0x20b
    $directoryStart = $optional + $(if ($pe32Plus) { 112 } else { 96 })
    if ($directoryStart -gt $sectionTable) { throw "Truncated PE optional header: $Path" }
    $directoryCount = [Math]::Min([long](Read-U32 ($directoryStart - 4)), [Math]::Floor(($sectionTable - $directoryStart) / 8))

    $sections = @(
        for ($i = 0; $i -lt $numberOfSections; $i++) {
            $entry = $sectionTable + 40 * $i
            $rawSize = Read-U32 ($entry + 16)
            $rawOffset = Read-U32 ($entry + 20)
            if ($rawSize -and ([long]$rawOffset + $rawSize -gt $bytes.Length)) {
                throw "Truncated PE section: $Path"
            }
            [pscustomobject]@{
                name = [Text.Encoding]::ASCII.GetString($bytes, $entry, 8).TrimEnd([char]0)
                virtualAddress = Read-U32 ($entry + 12)
                virtualBytes = Read-U32 ($entry + 8)
                fileOffset = $rawOffset
                fileBytes = $rawSize
            }
        }
    )

    function Find-FileOffset([long]$Rva, [long]$Length) {
        foreach ($section in $sections) {
            $relative = $Rva - $section.virtualAddress
            if ($relative -ge 0 -and $relative + $Length -le $section.fileBytes) {
                return [int]($section.fileOffset + $relative)
            }
        }
        throw "PE directory points outside file-backed sections: $Path"
    }

    function Get-Directory([int]$Index) {
        if ($Index -ge $directoryCount) { return @{ rva = 0; size = 0 } }
        $entry = $directoryStart + 8 * $Index
        return @{ rva = Read-U32 $entry; size = Read-U32 ($entry + 4) }
    }

    $resourceNames = @{
        1 = 'CURSOR'; 2 = 'BITMAP'; 3 = 'ICON'; 4 = 'MENU'; 5 = 'DIALOG'; 6 = 'STRING'
        7 = 'FONTDIR'; 8 = 'FONT'; 9 = 'ACCELERATOR'; 10 = 'RCDATA'; 11 = 'MESSAGETABLE'
        12 = 'GROUP_CURSOR'; 14 = 'GROUP_ICON'; 16 = 'VERSION'; 17 = 'DLGINCLUDE'
        19 = 'PLUGPLAY'; 20 = 'VXD'; 21 = 'ANICURSOR'; 22 = 'ANIICON'; 23 = 'HTML'; 24 = 'MANIFEST'
        241 = 'TOOLBAR'
    }
    $resourceDirectory = Get-Directory 2
    $resourceTypes = [ordered]@{}
    $seenPayloads = [System.Collections.Generic.HashSet[string]]::new()
    if ($resourceDirectory.size) {
        $resourceBase = Find-FileOffset $resourceDirectory.rva $resourceDirectory.size
        function Assert-ResourceOffset([long]$Relative, [long]$Length) {
            if ($Relative + $Length -gt $resourceDirectory.size) { throw "Truncated PE resource directory: $Path" }
        }

        function Read-ResourceDirectory([long]$Relative, [int]$Depth, [string]$Type) {
            Assert-ResourceOffset $Relative 16
            $offset = $resourceBase + $Relative
            $entries = (Read-U16 ($offset + 12)) + (Read-U16 ($offset + 14))
            Assert-ResourceOffset $Relative (16 + 8 * $entries)
            for ($i = 0; $i -lt $entries; $i++) {
                $entry = $offset + 16 + 8 * $i
                $id = Read-U32 $entry
                $target = Read-U32 ($entry + 4)
                $address = $target -band 0x7fffffff
                if ($Depth -eq 0) {
                    if ($id -ge 0x80000000L) {
                        $name = $id -band 0x7fffffff
                        Assert-ResourceOffset $name 2
                        $length = 2 * (Read-U16 ($resourceBase + $name))
                        Assert-ResourceOffset $name (2 + $length)
                        $typeKey = 'Name:' + [Text.Encoding]::Unicode.GetString($bytes, $resourceBase + $name + 2, $length)
                    } else {
                        $typeKey = if ($resourceNames.ContainsKey([int]$id)) { $resourceNames[[int]$id] } else { "#$id" }
                    }
                } else {
                    $typeKey = $Type
                }
                if ($Depth -lt 2 -and $target -ge 0x80000000L) {
                    Read-ResourceDirectory $address ($Depth + 1) $typeKey
                } elseif ($Depth -eq 2 -and $target -lt 0x80000000L) {
                    Assert-ResourceOffset $address 16
                    $rva = Read-U32 ($resourceBase + $address)
                    $size = Read-U32 ($resourceBase + $address + 4)
                    if ($size) { [void](Find-FileOffset $rva $size) }
                    if (!$resourceTypes.Contains($typeKey)) {
                        $resourceTypes[$typeKey] = [ordered]@{ type = $typeKey; count = 0; logicalBytes = [long]0; fileBytes = [long]0 }
                    }
                    $stats = $resourceTypes[$typeKey]
                    $stats.count++
                    $stats.logicalBytes += $size
                    if ($seenPayloads.Add("$rva,$size")) { $stats.fileBytes += $size }
                } else {
                    throw "Unexpected PE resource tree depth: $Path"
                }
            }
        }

        Read-ResourceDirectory 0 0 ''
    }

    $loadConfig = Get-Directory 10
    $loadSize = 0
    if ($loadConfig.size -ge 4) {
        $loadOffset = Find-FileOffset $loadConfig.rva 4
        # LINK can advertise a legacy directory size while the structure's Size includes CFG.
        $loadSize = Read-U32 $loadOffset
        [void](Find-FileOffset $loadConfig.rva $loadSize)
    }
    function Read-LoadField([int]$Offset32, [int]$Offset64, [switch]$Dword) {
        $offset = if ($pe32Plus) { $Offset64 } else { $Offset32 }
        $length = if ($pe32Plus -and !$Dword) { 8 } else { 4 }
        if ($offset + $length -gt $loadSize) { return 0 }
        if ($length -eq 8) { return [BitConverter]::ToUInt64($bytes, $loadOffset + $offset) }
        return Read-U32 ($loadOffset + $offset)
    }

    $dllCharacteristics = Read-U16 ($optional + 70)
    $coffCharacteristics = Read-U16 ($pe + 22)
    $imageBase = if ($pe32Plus) { [BitConverter]::ToUInt64($bytes, $optional + 24) } else { Read-U32 ($optional + 28) }
    $relocations = Get-Directory 5
    $guardFlags = Read-LoadField 88 144 -Dword
    $guardCount = Read-LoadField 84 136
    $guardIatCount = Read-LoadField 108 168
    $guardLongJumpCount = Read-LoadField 116 184
    $sehCount = if (!$pe32Plus) { Read-LoadField 68 104 } else { $null }
    function Get-LoadTableRva([int]$Offset32, [int]$Offset64) {
        $address = Read-LoadField $Offset32 $Offset64
        if ($address -ge $imageBase -and $address) { return $address - $imageBase }
        return $null
    }
    $machine = Read-U16 ($pe + 4)
    [pscustomobject]@{
        bytes = $bytes.LongLength
        machine = '0x{0:x4}' -f $machine
        subsystemVersion = '{0}.{1}' -f (Read-U16 ($optional + 48)), (Read-U16 ($optional + 50))
        sections = $sections
        resources = @($resourceTypes.Values | ForEach-Object { [pscustomobject]$_ })
        resourceDirectoryBytes = $resourceDirectory.size
        protection = [pscustomobject]@{
            largeAddressAware = [bool]($coffCharacteristics -band 0x20)
            highEntropyVA = [bool]($dllCharacteristics -band 0x20)
            dynamicBase = [bool]($dllCharacteristics -band 0x40)
            nxCompatible = [bool]($dllCharacteristics -band 0x100)
            guardCfFlag = [bool]($dllCharacteristics -band 0x4000)
            guardCfInstrumented = [bool]($guardFlags -band 0x100)
            guardCfTablePresent = [bool](($guardFlags -band 0x400) -and (Read-LoadField 80 128) -and $guardCount)
            guardCfFunctions = $guardCount
            guardCfTableBytes = [long]$guardCount * (4 + ($guardFlags -shr 28))
            guardCfTableRva = Get-LoadTableRva 80 128
            guardAddressTakenIatTableBytes = [long]$guardIatCount * 4
            guardAddressTakenIatTableRva = Get-LoadTableRva 104 160
            guardLongJumpTableBytes = [long]$guardLongJumpCount * 4
            guardLongJumpTableRva = Get-LoadTableRva 112 176
            safeSehTablePresent = if ($machine -eq 0x14c) { [bool]((Read-LoadField 64 96) -and $sehCount) } else { $null }
            safeSehHandlers = $sehCount
            safeSehTableBytes = if ($machine -eq 0x14c) { [long]$sehCount * 4 } else { $null }
            safeSehTableRva = if ($machine -eq 0x14c) { Get-LoadTableRva 64 96 } else { $null }
            noSeh = [bool]($dllCharacteristics -band 0x400)
            securityCookiePresent = [bool](Read-LoadField 60 88)
            relocationsStripped = [bool]($coffCharacteristics -band 1)
            relocationDirectoryBytes = $relocations.size
        }
    }
}
