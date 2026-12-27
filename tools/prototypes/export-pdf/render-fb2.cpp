#include "../../../src/export-pdf/PrintPdfWriter.h"
#include "../../../src/export-pdf/PrintPreview.h"

#include <shlwapi.h>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string_view>

namespace {

bool WriteBitmap(const std::filesystem::path& path, const FbePrint::PrintPreviewBitmap& bitmap)
{
    BITMAPFILEHEADER file{};
    BITMAPINFOHEADER info{};
    file.bfType = 0x4D42;
    file.bfOffBits = sizeof(file) + sizeof(info);
    file.bfSize = file.bfOffBits + static_cast<DWORD>(bitmap.pixels.size());
    info.biSize = sizeof(info);
    info.biWidth = static_cast<LONG>(bitmap.width);
    info.biHeight = -static_cast<LONG>(bitmap.height);
    info.biPlanes = 1;
    info.biBitCount = 32;
    std::ofstream output(path, std::ios::binary);
    output.write(reinterpret_cast<const char*>(&file), sizeof(file));
    output.write(reinterpret_cast<const char*>(&info), sizeof(info));
    output.write(reinterpret_cast<const char*>(bitmap.pixels.data()),
        static_cast<std::streamsize>(bitmap.pixels.size()));
    output.close();
    return static_cast<bool>(output);
}

bool VerifyPreview(const FbePrint::PrintBookPlan& plan, const std::filesystem::path& directory)
{
    FbePrint::PrintPreviewBitmap bitmap;
    for (std::size_t page = 0; page < plan.pages.size(); ++page) {
        if (FAILED(FbePrint::RenderPrintPreview(plan, page, 2, false, bitmap)) ||
            !WriteBitmap(directory / (L"preview-" + std::to_wstring(page + 1) + L".bmp"), bitmap))
            return false;
    }
    if (FAILED(FbePrint::RenderPrintPreview(plan, 1, 2, true, bitmap)) ||
        !WriteBitmap(directory / L"preview-guides.bmp", bitmap))
        return false;
    return FbePrint::RenderPrintPreview(plan, 0, 100, false, bitmap) == HRESULT_FROM_WIN32(ERROR_FILE_TOO_LARGE) &&
        bitmap.pixels.empty() &&
        FbePrint::RenderPrintPreview(plan, 0, 2, false, bitmap, [] { return true; }) ==
            HRESULT_FROM_WIN32(ERROR_CANCELLED) && bitmap.pixels.empty();
}

}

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
    if (argc == 4 && std::wstring_view(argv[3]) == L"--preview" &&
        !VerifyPreview(plan, std::filesystem::path(argv[2]).parent_path()))
        return 9;
    return 0;
}
