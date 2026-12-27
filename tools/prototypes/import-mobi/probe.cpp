#include <cstdio>
#include <fcntl.h>
#include <io.h>
#include <memory>

// The build harness prepares a consumer copy of the upstream Windows header.
#include "mobi.h"
#include "../../../src/import-mobi/MobiFormatProbe.h"

namespace {
using File = std::unique_ptr<FILE, decltype(&std::fclose)>;

}

int wmain(int argc, wchar_t** argv)
{
    if (argc != 2)
        return 2;
    if (_setmode(_fileno(stdout), _O_BINARY) < 0)
        return 2;
    FILE* stream = nullptr;
    if (_wfopen_s(&stream, argv[1], L"rb"))
        return 3;
    File input(stream, std::fclose);
    const auto format = FbeMobi::ProbeFormat(input.get());
    if (format.status != FbeMobi::ProbeStatus::Ok) {
        std::fprintf(stderr, "%s\n", FbeMobi::ProbeDiagnostic(format.status));
        return 4;
    }
    std::unique_ptr<MOBIData, decltype(&mobi_free)> book(mobi_init(), mobi_free);
    if (!book)
        return 5;
    const auto load = mobi_load_file(book.get(), input.get());
    if (load != MOBI_SUCCESS) {
        std::fprintf(stderr, "load %d\n", static_cast<int>(load));
        return 6;
    }
    if (!book->rh || book->rh->encryption_type != 0 ||
        (book->next && (!book->next->rh || book->next->rh->encryption_type != 0))) {
        std::fputs("protected-or-invalid\n", stderr);
        return 7;
    }
    if ((format.kind == FbeMobi::BookKind::Hybrid) != mobi_is_hybrid(book.get()) ||
        (format.kind == FbeMobi::BookKind::Hybrid || format.kind == FbeMobi::BookKind::Kf8) !=
            mobi_is_kf8(book.get())) {
        std::fputs("mismatched-book-kind\n", stderr);
        return 7;
    }
    std::unique_ptr<MOBIRawml, decltype(&mobi_free_rawml)> raw(
        mobi_init_rawml(book.get()), mobi_free_rawml);
    if (!raw)
        return 8;
    const auto parse = mobi_parse_rawml_opt(raw.get(), book.get(), true, false, true);
    if (parse != MOBI_SUCCESS || !raw->markup) {
        std::fprintf(stderr, "markup %d\n", static_cast<int>(parse));
        return 9;
    }
    std::fprintf(stderr, "version=%zu hybrid=%d\n",
        mobi_get_fileversion(book.get()), mobi_is_hybrid(book.get()));
    for (const auto* part = raw->markup; part; part = part->next) {
        if (std::fwrite(part->data, 1, part->size, stdout) != part->size)
            return 10;
    }
    return std::fflush(stdout) != 0;
}
