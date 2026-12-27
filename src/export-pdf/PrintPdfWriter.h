#pragma once

#include "PrintBookLayout.h"

namespace FbePrint {

HRESULT WritePrintPdf(const PrintBookPlan& plan, const wchar_t* destination, bool overwrite,
    const std::function<bool()>& cancelled = {});

}
