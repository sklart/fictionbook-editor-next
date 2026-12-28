#include "../../../src/import-mobi/MobiConversion.h"

#include <psapi.h>

#include <chrono>
#include <climits>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>

namespace {

bool WriteUtf8(const wchar_t* path, BSTR text)
{
    const UINT length = ::SysStringLen(text);
    if (!length || length > INT_MAX)
        return false;
    const int size = ::WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS,
        text, static_cast<int>(length), nullptr, 0, nullptr, nullptr);
    if (!size)
        return false;
    std::string bytes(static_cast<std::size_t>(size), '\0');
    if (::WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text, static_cast<int>(length),
        bytes.data(), size, nullptr, nullptr) != size)
        return false;
    std::ofstream out(std::filesystem::path(path), std::ios::binary);
    out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    out.close();
    return out.good();
}

}

int wmain(int argc, wchar_t** argv)
{
#ifdef FBE_EPUB_DIRECTORY_PROTOTYPE
    const bool expanded = argc == 6 && std::wcscmp(argv[5], L"--expanded") == 0;
    if (argc != 5 && !expanded)
#else
    if (argc != 5)
#endif
        return 2;
    const auto init = ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(init))
        return 3;
    struct Apartment { ~Apartment() { ::CoUninitialize(); } } apartment;
    const std::unique_ptr<std::remove_pointer_t<HMODULE>, decltype(&::FreeLibrary)> module(
        ::LoadLibraryExW(argv[1], nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32),
        ::FreeLibrary);
    if (!module)
        return 3;
    const char* entry = "ImportEPUB_BuildFb2XmlW";
#ifdef FBE_EPUB_DIRECTORY_PROTOTYPE
    if (expanded)
        entry = "ImportEPUB_PrototypeBuildFromDirectoryW";
#endif
    const auto proc = ::GetProcAddress(module.get(), entry);
    if (!proc)
        return 3;
    FbeMobi::BuildEpubXml convert = nullptr;
    static_assert(sizeof(convert) == sizeof(proc));
    std::memcpy(&convert, &proc, sizeof(convert));

    constexpr FbeMobi::PackageLimits limits{64 * 1024 * 1024, 32 * 1024 * 1024, 96 * 1024 * 1024};
    FbeMobi::PackageResult result{};
    BSTR fb2 = nullptr, details = nullptr;
    using Clock = std::chrono::steady_clock;
    const auto start = Clock::now();
    auto extracting = start;
    auto converting = start;
    const auto progress = [&](FbeMobi::ImportPhase phase) {
        if (phase == FbeMobi::ImportPhase::Extracting)
            extracting = Clock::now();
        if (phase == FbeMobi::ImportPhase::Converting)
            converting = Clock::now();
    };
    const auto hr = FbeMobi::ConvertMobiFile(argv[2], argv[3], limits, convert, {}, result, &fb2, &details,
        {}, progress
#ifdef FBE_EPUB_DIRECTORY_PROTOTYPE
        , expanded
#endif
    );
    const auto finish = Clock::now();
    const std::unique_ptr<OLECHAR, decltype(&::SysFreeString)> book(fb2, ::SysFreeString);
    const std::unique_ptr<OLECHAR, decltype(&::SysFreeString)> warnings(details, ::SysFreeString);
    if (FAILED(hr)) {
        if (result.status == FbeMobi::PackageStatus::FormatRejected) {
            std::fprintf(stderr, "%s\n", FbeMobi::ProbeDiagnostic(result.probeStatus));
            return 4;
        }
        std::fprintf(stderr, "%s HRESULT=%08lX\n", FbeMobi::PackageDiagnostic(result.status),
            static_cast<unsigned long>(hr));
        return 5;
    }
    const auto milliseconds = [](Clock::duration elapsed) {
        return std::chrono::duration<double, std::milli>(elapsed).count();
    };
    PROCESS_MEMORY_COUNTERS memory{};
    memory.cb = sizeof(memory);
    if (!::K32GetProcessMemoryInfo(::GetCurrentProcess(), &memory, sizeof(memory)))
        return 7;
    if (!WriteUtf8(argv[4], fb2))
        return 6;
    std::fprintf(stderr, "hybrid=%d warning=%d\n",
        result.kind == FbeMobi::BookKind::Hybrid, ::SysStringLen(details) != 0);
    std::fprintf(stderr, "source_and_staging_ms=%.3f decode_and_stage_ms=%.3f package_to_fb2_ms=%.3f peak_working_set_bytes=%zu\n",
        milliseconds(extracting - start), milliseconds(converting - extracting),
        milliseconds(finish - converting), static_cast<std::size_t>(memory.PeakWorkingSetSize));
    return 0;
}
