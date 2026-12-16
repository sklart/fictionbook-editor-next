[CmdletBinding()]
param(
    [Parameter(Mandatory)][ValidateSet('Win32', 'x64')][string]$Platform,
    [string]$BinaryDirectory,
    [string]$Installer,
    [string]$Uninstaller
)

$ErrorActionPreference = 'Stop'
if (-not ($BinaryDirectory -or $Installer -or $Uninstaller)) { throw 'Specify a binary directory or an installer to verify.' }
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '../..')).Path

if (-not ('FbeIconResources' -as [type])) {
    Add-Type -TypeDefinition @"
using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Security.Cryptography;

public static class FbeIconResources
{
    private delegate bool ResourceNameCallback(IntPtr module, IntPtr type, IntPtr name, IntPtr state);
    [DllImport("kernel32.dll", EntryPoint = "LoadLibraryExW", CharSet = CharSet.Unicode, SetLastError = true)]
    private static extern IntPtr LoadLibraryEx(string path, IntPtr file, uint flags);
    [DllImport("kernel32.dll")]
    private static extern bool FreeLibrary(IntPtr module);
    [DllImport("kernel32.dll", EntryPoint = "EnumResourceNamesW", SetLastError = true)]
    private static extern bool EnumResourceNames(IntPtr module, IntPtr type, ResourceNameCallback callback, IntPtr state);
    [DllImport("kernel32.dll", EntryPoint = "FindResourceW", SetLastError = true)]
    private static extern IntPtr FindResource(IntPtr module, IntPtr name, IntPtr type);
    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern uint SizeofResource(IntPtr module, IntPtr resource);
    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern IntPtr LoadResource(IntPtr module, IntPtr resource);
    [DllImport("kernel32.dll")]
    private static extern IntPtr LockResource(IntPtr resource);

    private static byte[] ReadResource(IntPtr module, IntPtr name, int type)
    {
        IntPtr resource = FindResource(module, name, (IntPtr)type);
        if (resource == IntPtr.Zero) throw new Win32Exception();
        int length = checked((int)SizeofResource(module, resource));
        IntPtr handle = LoadResource(module, resource);
        if (handle == IntPtr.Zero) throw new Win32Exception();
        IntPtr pointer = LockResource(handle);
        if (pointer == IntPtr.Zero || length == 0) throw new InvalidDataException("Empty icon resource.");
        var bytes = new byte[length];
        Marshal.Copy(pointer, bytes, 0, bytes.Length);
        return bytes;
    }

    private static string Frame(byte[] directory, int offset, byte[] payload)
    {
        // Compare geometry and the complete PNG or DIB payload, including alpha and masks.
        using (var hash = SHA256.Create())
            return directory[offset] + ":" + directory[offset + 1] + ":" + BitConverter.ToString(hash.ComputeHash(payload));
    }

    private static string[] ReadIco(string path)
    {
        byte[] file = File.ReadAllBytes(path);
        int count = BitConverter.ToUInt16(file, 4);
        var frames = new string[count];
        for (int index = 0; index < count; ++index)
        {
            int entry = 6 + 16 * index;
            int length = BitConverter.ToInt32(file, entry + 8);
            int start = BitConverter.ToInt32(file, entry + 12);
            byte[] payload = new byte[length];
            Buffer.BlockCopy(file, start, payload, 0, length);
            frames[index] = Frame(file, entry, payload);
        }
        return frames;
    }

    public static void Verify(string executable, string ico, int groupId, bool firstGroup)
    {
        IntPtr module = LoadLibraryEx(executable, IntPtr.Zero, 0x22);
        if (module == IntPtr.Zero) throw new Win32Exception();
        try
        {
            var groups = new SortedSet<int>();
            if (!EnumResourceNames(module, (IntPtr)14, (dll, type, name, state) =>
            {
                if (name.ToInt64() > 0 && name.ToInt64() <= ushort.MaxValue) groups.Add(name.ToInt32());
                return true;
            }, IntPtr.Zero)) throw new Win32Exception();

            if (firstGroup && groupId != 0 && groups.Min != groupId)
                throw new InvalidDataException(executable + " has an unexpected first icon group.");
            var expected = ReadIco(ico).OrderBy(frame => frame).ToArray();
            foreach (int candidate in groups)
            {
                if (groupId != 0 && groupId != candidate) continue;
                if (firstGroup && candidate != groups.Min) continue;
                byte[] group = ReadResource(module, (IntPtr)candidate, 14);
                int count = BitConverter.ToUInt16(group, 4);
                if (count != expected.Length) continue;
                var frames = new string[count];
                for (int index = 0; index < count; ++index)
                {
                    int entry = 6 + 14 * index;
                    int imageId = BitConverter.ToUInt16(group, entry + 12);
                    frames[index] = Frame(group, entry, ReadResource(module, (IntPtr)imageId, 3));
                }
                if (frames.OrderBy(frame => frame).SequenceEqual(expected)) return;
            }
            throw new InvalidDataException(executable + " has no matching icon group for " + ico + " (ID " + groupId + ").");
        }
        finally { FreeLibrary(module); }
    }
}
"@
}

function Assert-Icon([string]$Executable, [string]$Icon, [int]$GroupId = 0, [switch]$FirstGroup) {
    $binaryPath = (Resolve-Path -LiteralPath $Executable).Path
    $iconPath = Join-Path $root $Icon
    [FbeIconResources]::Verify($binaryPath, $iconPath, $GroupId, $FirstGroup.IsPresent)
    Write-Output ("{0} matches {1}" -f (Split-Path -Leaf $binaryPath), (Split-Path -Leaf $iconPath))
}

if ($BinaryDirectory) {
    $expectedIcons = if ($Platform -eq 'x64') {
        @('src/fbe/res/FBE2-x64.ico', 'src/fbv/res/FBV-x64.ico', 'src/fbe-convert/res/Terminal-x64.ico')
    } else {
        @('src/fbe/res/FBE2.ico', 'src/fbe/res/FBE.ico', 'src/fbe-convert/res/Terminal.ico')
    }
    $editor = Join-Path $BinaryDirectory 'FBE.exe'
    Assert-Icon $editor $expectedIcons[0] 128 -FirstGroup
    Assert-Icon (Join-Path $BinaryDirectory 'FBV.exe') $expectedIcons[1] 102 -FirstGroup
    Assert-Icon (Join-Path $BinaryDirectory 'FBEConvertCLI.exe') $expectedIcons[2] 101 -FirstGroup
    Assert-Icon $editor 'src/fbe/res/FBE.ico' 255
    Assert-Icon $editor 'src/fbe-convert/res/FBEConvert.ico' 16003

    $documentIds = Get-Content -Raw -LiteralPath (Join-Path $root 'src/fbe/DocumentIconResourceIds.h')
    foreach ($extension in 'FB2', 'FBD') {
        $definition = [regex]::Match($documentIds, "(?m)^#define IDI_DOCUMENT_${extension} ([0-9]+)\r?$")
        if (-not $definition.Success) { throw "Missing document resource ID for $extension." }
        Assert-Icon $editor "src/fbe/res/Document-$extension.ico" ([int]$definition.Groups[1].Value)
    }
}
if ($Installer) {
    # NSIS replaces the setup frames in the uninstaller by resource slot.
    $iconLayouts = foreach ($name in 'Setup-x86.ico', 'Setup-x64.ico', 'Uninstall.ico') {
        $bytes = [IO.File]::ReadAllBytes((Join-Path $root "packaging/nsis/Installer/icons/$name"))
        $count = [BitConverter]::ToUInt16($bytes, 4)
        $entries = for ($index = 0; $index -lt $count; ++$index) {
            [BitConverter]::ToString($bytes, 6 + 16 * $index, 12)
        }
        $entries -join ','
    }
    if (@($iconLayouts | Select-Object -Unique).Count -ne 1) { throw 'NSIS icons must share one frame layout.' }
    $setupIcon = if ($Platform -eq 'x64') { 'Setup-x64.ico' } else { 'Setup-x86.ico' }
    Assert-Icon $Installer "packaging/nsis/Installer/icons/$setupIcon" -FirstGroup
}
if ($Uninstaller) {
    Assert-Icon $Uninstaller 'packaging/nsis/Installer/icons/Uninstall.ico' -FirstGroup
}
