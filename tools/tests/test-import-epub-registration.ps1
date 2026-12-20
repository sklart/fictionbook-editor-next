# Проверяет COM-регистрацию ImportEPUB и базовые COM-зависимости,
# необходимые для импорта EPUB из установленного или собранного FBE.

[CmdletBinding()]
param(
    [ValidateSet('Win32','x64')][string]$Platform = 'Win32',
    [string]$Configuration = "Release",
    [string]$DllPath,

    # This test writes real per-user COM and FBE plug-in registration.
    [switch]$AllowUserRegistration
)

$ErrorActionPreference = "Stop"
if (-not $AllowUserRegistration) {
    throw 'ImportEPUB registration smoke changes the real user registry; run only with -AllowUserRegistration in a disposable user profile.'
}

$repoRoot = Resolve-Path (Join-Path $PSScriptRoot "..\..")
$repoRootPath = $repoRoot.Path

$arch = if ($Platform -eq 'x64') { 'x64' } else { 'x86' }
$outputPrefix = if ($Platform -eq 'x64') { 'out/x64' } else { 'out' }
if (-not $DllPath) {
    $DllPath = Join-Path $repoRootPath "$outputPrefix/$Configuration/Plugins/ImportEPUB.dll"
}

$DllPath = [IO.Path]::GetFullPath($DllPath)
if (-not (Test-Path -LiteralPath $DllPath)) {
    throw "ImportEPUB.dll не найден: $DllPath"
}

if ($Platform -eq 'x64' -and ![Environment]::Is64BitProcess) { throw 'Use 64-bit PowerShell for the x64 registration probe.' }
$systemDirectory = if ($Platform -eq 'Win32' -and [Environment]::Is64BitOperatingSystem) { 'SysWOW64' } else { 'System32' }
$regsvr32 = Join-Path $env:WINDIR "$systemDirectory/regsvr32.exe"
$registryView = if ($Platform -eq 'x64') { [Microsoft.Win32.RegistryView]::Registry64 } else { [Microsoft.Win32.RegistryView]::Registry32 }
if (-not (Test-Path -LiteralPath $regsvr32)) {
    throw "regsvr32.exe не найден."
}

Write-Host "Регистрирую ImportEPUB для smoke-теста: $DllPath"
$registration = Start-Process -FilePath $regsvr32 -ArgumentList @('/s', $DllPath) -Wait -PassThru
if ($registration.ExitCode -ne 0) {
    throw "Регистрация ImportEPUB.dll завершилась с кодом $($registration.ExitCode)."
}

$importEpubClsid = '{3C19F5A2-2EC8-4EC7-B7A9-F4910B4CDD82}'
$perUserInprocPath = "Software\\Classes\\CLSID\\$importEpubClsid\\InprocServer32"
$currentUser = [Microsoft.Win32.RegistryKey]::OpenBaseKey(
    [Microsoft.Win32.RegistryHive]::CurrentUser,
    $registryView)
try {
    $perUserInprocKey = $currentUser.OpenSubKey($perUserInprocPath)
    if (-not $perUserInprocKey) {
        throw "После regsvr32 отсутствует $Platform пользовательская COM-регистрация $perUserInprocPath."
    }
    try {
        $registeredDll = [string]$perUserInprocKey.GetValue('')
        if (-not [string]::Equals($registeredDll, $DllPath, [StringComparison]::OrdinalIgnoreCase)) {
            throw "$Platform пользовательская COM-регистрация ImportEPUB указывает на '$registeredDll', ожидалось '$DllPath'."
        }
    }
    finally {
        $perUserInprocKey.Dispose()
    }
}
finally {
    $currentUser.Dispose()
}

# На повышенном токене COM игнорирует HKCU\\Software\\Classes. GitHub-hosted
# runner запускает job именно так, хотя продукт намеренно использует per-user
# регистрацию. Для smoke-активации временно дублируем уже проверенную запись в
# соответствующее представление HKLM и удаляем её в finally ниже.
$temporaryMachineRegistration = $false
$machineClasses = $null
$isElevated = ([Security.Principal.WindowsPrincipal] [Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole(
    [Security.Principal.WindowsBuiltInRole]::Administrator)
if ($isElevated) {
    $machineClasses = [Microsoft.Win32.RegistryKey]::OpenBaseKey(
        [Microsoft.Win32.RegistryHive]::LocalMachine,
        $registryView).CreateSubKey('Software\\Classes')
    $machineClassPath = "CLSID\\$importEpubClsid"
    if ($machineClasses.OpenSubKey($machineClassPath)) {
        throw "Отказ от smoke-теста: в HKLM уже зарегистрирован CLSID ImportEPUB $importEpubClsid."
    }

    $machineClassKey = $machineClasses.CreateSubKey($machineClassPath)
    $machineClassKey.SetValue('', 'FBE EPUB Import Plugin', [Microsoft.Win32.RegistryValueKind]::String)
    $machineInprocKey = $machineClassKey.CreateSubKey('InprocServer32')
    $machineInprocKey.SetValue('', $DllPath, [Microsoft.Win32.RegistryValueKind]::String)
    $machineInprocKey.SetValue('ThreadingModel', 'Apartment', [Microsoft.Win32.RegistryValueKind]::String)
    $machineInprocKey.Dispose()
    $machineClassKey.Dispose()
    $temporaryMachineRegistration = $true
}

$testRoot = Join-Path $repoRoot "${outputPrefix}/tests/import-epub-registration"
try {
    New-Item -ItemType Directory -Force -Path $testRoot | Out-Null

$sourcePath = Join-Path $testRoot "import-epub-registration-smoke.cpp"
$exePath = Join-Path $testRoot "import-epub-registration-smoke.exe"

@'
#include <windows.h>
#include <objbase.h>
#include <shobjidl.h>
#include <shldisp.h>
#include <stdio.h>

static int TestClsid(const wchar_t* name, REFCLSID clsid)
{
    IUnknown* object = nullptr;
    HRESULT hr = CoCreateInstance(clsid, nullptr, CLSCTX_INPROC_SERVER, IID_IUnknown, reinterpret_cast<void**>(&object));
    wprintf(L"%s: 0x%08X\n", name, static_cast<unsigned int>(hr));
    if (object)
        object->Release();
    return SUCCEEDED(hr) ? 0 : 1;
}

static int TestProgId(const wchar_t* progId)
{
    CLSID clsid = CLSID_NULL;
    HRESULT hr = CLSIDFromProgID(progId, &clsid);
    wprintf(L"CLSIDFromProgID(%s): 0x%08X\n", progId, static_cast<unsigned int>(hr));
    if (FAILED(hr))
        return 1;
    return TestClsid(progId, clsid);
}

int wmain()
{
    HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(hr))
    {
        wprintf(L"CoInitializeEx: 0x%08X\n", static_cast<unsigned int>(hr));
        return 2;
    }

    int failed = 0;
    // CLSID FBE Next: не пересекается с ImportEPUB старого FBE.
    const CLSID importEpubClsid = {0x3C19F5A2, 0x2EC8, 0x4EC7, {0xB7, 0xA9, 0xF4, 0x91, 0x0B, 0x4C, 0xDD, 0x82}};
    failed += TestClsid(L"ImportEPUB plugin", importEpubClsid);
    failed += TestProgId(L"Msxml2.DOMDocument.6.0");
    failed += TestProgId(L"Msxml2.SAXXMLReader.6.0");
    failed += TestProgId(L"Msxml2.XMLSchemaCache.6.0");
    failed += TestProgId(L"Msxml2.MXXMLWriter.6.0");
    failed += TestClsid(L"CLSID_FileOpenDialog", CLSID_FileOpenDialog);
    failed += TestClsid(L"Shell.Application", CLSID_Shell);

    CoUninitialize();
    return failed == 0 ? 0 : 1;
}
'@ | Set-Content -LiteralPath $sourcePath -Encoding UTF8

    & (Join-Path $repoRoot "tools\build\Import-VsDevEnvironment.ps1") -Arch $arch -HostArch x64

    & cl.exe /nologo /EHsc /W3 "/Fo:$testRoot\\" "/Fe:$exePath" $sourcePath ole32.lib uuid.lib
    if ($LASTEXITCODE -ne 0) {
        throw "Сборка smoke-теста ImportEPUB завершилась с кодом $LASTEXITCODE."
    }

    & $exePath
    if ($LASTEXITCODE -ne 0) {
        throw "Smoke-тест COM-регистрации $Platform ImportEPUB завершился с кодом $LASTEXITCODE."
    }
}
finally {
    if ($temporaryMachineRegistration) {
        $machineClasses.DeleteSubKeyTree("CLSID\\$importEpubClsid", $false)
    }
    if ($machineClasses) {
        $machineClasses.Dispose()
    }
}

Write-Host "Smoke-тест COM-регистрации $Platform ImportEPUB прошёл успешно."
