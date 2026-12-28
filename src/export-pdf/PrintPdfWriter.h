#pragma once

#include "PrintBookLayout.h"

namespace FbePrint {

inline constexpr HRESULT PrintFontCannotEmbed = MAKE_HRESULT(SEVERITY_ERROR, FACILITY_ITF, 0x706);

HRESULT CheckPrintFontEmbedding(IDWriteFactory& factory, PrintBookPlan& plan,
    const std::function<bool()>& cancelled = {});

HRESULT WritePrintPdf(const PrintBookPlan& plan, const wchar_t* destination, bool overwrite,
    const std::function<bool()>& cancelled = {});

}
