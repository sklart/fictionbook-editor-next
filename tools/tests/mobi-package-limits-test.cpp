#include "../../src/import-mobi/MobiPackage.h"

#include <cassert>
#include <memory>

int wmain(int argc, wchar_t** argv)
{
    using namespace FbeMobi;
    if (argc != 2)
        return 2;
    FILE* stream = nullptr;
    if (_wfopen_s(&stream, argv[1], L"rb"))
        return 3;
    const std::unique_ptr<FILE, decltype(&std::fclose)> input(stream, std::fclose);
    constexpr PackageLimits limits{1024 * 1024, 1024 * 1024, 1024 * 1024};
    int calls = 0;
    const auto sink = [&](std::string_view, std::string_view) {
        ++calls;
        return true;
    };
    const auto run = [&](const PackageLimits& policy, const IsCancelled& cancelled = {}) {
        assert(_fseeki64(stream, 0, SEEK_SET) == 0);
        calls = 0;
        return WriteMobiPackage(stream, policy, sink, cancelled).status;
    };
    assert(run({1, limits.decodedTextBytes, limits.packageBytes}) == PackageStatus::SizeLimit);
    assert(calls == 0);
    assert(run({limits.sourceBytes, 1, limits.packageBytes}) == PackageStatus::SizeLimit);
    assert(calls == 0);
    assert(run({limits.sourceBytes, limits.decodedTextBytes, 1}) == PackageStatus::SizeLimit);
    assert(calls == 0);
    assert(run(limits, [] { return true; }) == PackageStatus::Cancelled);
    assert(calls == 0);
    assert(run(limits, [&] { return calls > 0; }) == PackageStatus::Cancelled);
    assert(calls == 1);
    assert(_fseeki64(stream, 0, SEEK_SET) == 0);
    const auto failure = WriteMobiPackage(stream, limits,
        [](std::string_view, std::string_view) { return false; });
    assert(failure.status == PackageStatus::WriteError);
    assert(run(limits) == PackageStatus::Ok);
    assert(calls >= 4);
}
