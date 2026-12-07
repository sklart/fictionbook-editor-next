#include <windows.h>
#include <dia2.h>
#include <diacreate.h>
#include <wrl/client.h>
#include <fcntl.h>
#include <io.h>
#include <stdio.h>
using Microsoft::WRL::ComPtr;

int wmain(int argc, wchar_t** argv) {
    if (argc != 4) {
        fputws(L"usage: fbe-dia-sections <msdia140.dll> <release.exe> <PDB directory>\n", stderr);
        return 1;
    }
    _setmode(_fileno(stdout), _O_U8TEXT);
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    ComPtr<IDiaDataSource> source;
    HRESULT hr = NoRegCoCreate(argv[1], __uuidof(DiaSource), __uuidof(IDiaDataSource),
        reinterpret_cast<void**>(source.GetAddressOf()));
    if (FAILED(hr)) { fprintf(stderr, "DIA: %08lx\n", hr); return 2; }
    hr = source->loadDataForExe(argv[2], argv[3], nullptr);
    if (FAILED(hr)) { fprintf(stderr, "PDB: %08lx\n", hr); return 3; }
    ComPtr<IDiaSession> session;
    if (FAILED(source->openSession(&session))) return 4;
    ComPtr<IDiaEnumTables> tables;
    if (FAILED(session->getEnumTables(&tables))) return 5;
    ComPtr<IDiaTable> table;
    ULONG read;
    bool hasContributions = false;
    while (tables->Next(1, &table, &read) == S_OK) {
        ComPtr<IDiaEnumSectionContribs> contribs;
        if (SUCCEEDED(table.As(&contribs))) {
            ComPtr<IDiaSectionContrib> item;
            while (contribs->Next(1, &item, &read) == S_OK) {
                hasContributions = true;
                DWORD rva = 0, size = 0, section = 0;
                item->get_relativeVirtualAddress(&rva);
                item->get_length(&size);
                item->get_addressSection(&section);
                ComPtr<IDiaSymbol> owner;
                BSTR library = nullptr, object = nullptr;
                if (SUCCEEDED(item->get_compiland(&owner)) && owner) {
                    owner->get_libraryName(&library);
                    owner->get_name(&object);
                }
                wprintf(L"C\t%lu\t%lu\t%lu\t%ls\t%ls\n", section, rva, size,
                    library ? library : L"", object ? object : L"");
                SysFreeString(library);
                SysFreeString(object);
                item.Reset();
            }
        }
        table.Reset();
    }
    ComPtr<IDiaEnumSymbolsByAddr> symbols;
    if (FAILED(session->getSymbolsByAddr(&symbols))) return 6;
    ComPtr<IDiaSymbol> symbol;
    if (FAILED(symbols->symbolByAddr(1, 0, &symbol))) return 7;
    while (symbols->Next(1, &symbol, &read) == S_OK) {
        DWORD rva = 0, tag = 0;
        ULONGLONG size = 0;
        BSTR name = nullptr;
        symbol->get_symTag(&tag);
        symbol->get_relativeVirtualAddress(&rva);
        symbol->get_length(&size);
        if (size >= 256 && SUCCEEDED(symbol->get_name(&name)) && name) {
            wprintf(L"S\t%lu\t%lu\t%llu\t%ls\n", tag, rva, size, name);
            SysFreeString(name);
        }
        symbol.Reset();
    }
    return hasContributions ? 0 : 8;
}
