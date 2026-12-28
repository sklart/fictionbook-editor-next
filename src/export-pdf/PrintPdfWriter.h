#pragma once

#include "PrintBookLayout.h"

namespace FbePrint {

inline constexpr HRESULT PrintFontCannotEmbed = HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);

HRESULT CheckPrintFontEmbedding(IDWriteFactory& factory, PrintBookPlan& plan,
    const std::function<bool()>& cancelled = {});

HRESULT WritePrintPdf(const PrintBookPlan& plan, const wchar_t* destination, bool overwrite,
    const std::function<bool()>& cancelled = {});

}
