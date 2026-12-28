#pragma once

#include <windows.h>
#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>

namespace PrintPdfIoFault {

inline char Mode()
{
    char value[2]{};
    return GetEnvironmentVariableA("FBE_NEXT_TEST_PDF_IO_FAULT", value, _countof(value)) == 1 ? value[0] : '\0';
}

inline std::size_t Write(const void* source, std::size_t size, std::size_t count, FILE* file)
{
    const auto mode = Mode();
    if ((mode != 'w' && mode != 's') || !size)
        return std::fwrite(source, size, count, file);
    static thread_local std::size_t remaining = 512;
    const auto allowed = (std::min)(count, remaining / size);
    const auto written = std::fwrite(source, size, allowed, file);
    remaining -= written * size;
    if (written == allowed && written != count && mode == 'w') {
        _set_doserrno(ERROR_DISK_FULL);
        errno = ENOSPC;
    }
    return written;
}

inline int Close(FILE* file)
{
    const auto result = std::fclose(file);
    if (result == 0 && Mode() == 'c') {
        _set_doserrno(ERROR_HANDLE_DISK_FULL);
        errno = ENOSPC;
        return EOF;
    }
    return result;
}

}

// Forced into the PDF writer translation unit of the fault-test DLL only.
#define fwrite PrintPdfIoFault::Write
#define fclose PrintPdfIoFault::Close
