#include "../../../src/export-pdf/PrintPdfWriter.h"

#include <shlwapi.h>
#include <cstdio>
#include <string_view>

int wmain(int argc, wchar_t** argv)
{
    if (argc != 3 && argc != 4)
        return 2;
    if (FAILED(::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)))
        return 3;
    struct Apartment { ~Apartment() { ::CoUninitialize(); } } apartment;
    ATL::CComPtr<IStream> snapshot;
    if (FAILED(::SHCreateStreamOnFileEx(argv[1], STGM_READ | STGM_SHARE_DENY_WRITE,
        FILE_ATTRIBUTE_NORMAL, FALSE, nullptr, &snapshot)))
        return 4;
    const auto parsed = FbePrint::ReadPrintDocument(snapshot, {16ULL << 20, 200000});
    if (!parsed.book)
        return 5;
    ATL::CComPtr<IDWriteFactory> factory;
    if (FAILED(::DWriteCreateFactory(DWRITE_FACTORY_TYPE_ISOLATED, __uuidof(IDWriteFactory),
        reinterpret_cast<IUnknown**>(&factory.p))))
        return 6;

    const FbePrint::BookLayoutOptions options{
        {}, {L"Segoe UI", L"ru-RU", 11.0f, 1.25, false}, 500, 30000, FbePrint::BreakBefore::Recto
    };
    FbePrint::PrintBookPlan plan;
    auto hr = FbePrint::LayoutPrintBook(*factory, nullptr, *parsed.book, options, plan);
    if (FAILED(hr)) {
        std::fprintf(stderr, "layout %08lX\n", static_cast<unsigned long>(hr));
        return 7;
    }
    const bool cancel = argc == 4 && std::wstring_view(argv[3]) == L"--cancel";
    hr = FbePrint::WritePrintPdf(plan, argv[2], true, [cancel] { return cancel; });
    if (FAILED(hr)) {
        std::fprintf(stderr, "writer %08lX\n", static_cast<unsigned long>(hr));
        return 8;
    }
    return 0;
}
