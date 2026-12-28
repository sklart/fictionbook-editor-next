#pragma once

#include "MobiConversion.h"

namespace FbeMobi {

// The job runs in its own STA. It receives thread-safe callbacks and may
// return value data, but cannot access interfaces from the calling apartment.
using ImportJob = std::function<HRESULT(const IsCancelled&, const ImportProgress&)>;

HRESULT RunMobiImportWithProgress(HINSTANCE instance, HWND owner, const ImportJob& job,
    const IsCancelled& hostCancelled, const ImportProgress& report);

}
