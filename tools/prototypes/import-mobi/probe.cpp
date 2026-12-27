#include "../../../src/import-mobi/MobiPackage.h"

#include <filesystem>
#include <fstream>
#include <memory>

namespace fs = std::filesystem;

int wmain(int argc, wchar_t** argv)
{
    if (argc != 3)
        return 2;
    FILE* stream = nullptr;
    if (_wfopen_s(&stream, argv[1], L"rb"))
        return 3;
    const std::unique_ptr<FILE, decltype(&std::fclose)> input(stream, std::fclose);
    const fs::path directory(argv[2]);
    std::error_code error;
    if (!fs::create_directory(directory, error))
        return 3;

    // Budgets for the synthetic smoke. Product entry points supply their own.
    constexpr FbeMobi::PackageLimits limits{64 * 1024 * 1024, 32 * 1024 * 1024, 96 * 1024 * 1024};
    const auto result = FbeMobi::WriteMobiPackage(input.get(), limits,
        [&](std::string_view entry, std::string_view bytes) {
            const auto path = directory / fs::path(entry);
            fs::create_directories(path.parent_path(), error);
            if (error)
                return false;
            std::ofstream output(path, std::ios::binary);
            output.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
            output.close();
            return output.good();
        });
    if (result.status != FbeMobi::PackageStatus::Ok) {
        const char* diagnostic = result.status == FbeMobi::PackageStatus::FormatRejected ?
            FbeMobi::ProbeDiagnostic(result.probeStatus) : FbeMobi::PackageDiagnostic(result.status);
        std::fprintf(stderr, "%s\n", diagnostic);
        return result.status == FbeMobi::PackageStatus::FormatRejected ? 4 : 5;
    }
    std::fprintf(stderr, "hybrid=%d\n", result.kind == FbeMobi::BookKind::Hybrid);
    return 0;
}
