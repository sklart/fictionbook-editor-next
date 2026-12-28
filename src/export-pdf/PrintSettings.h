#pragma once

#include "PrintBookLayout.h"
#include "../common/PluginSettingsStore.h"

namespace FbePrint {

class PrintSettings {
public:
    HRESULT Load(BookLayoutOptions& options);
    HRESULT Save(const BookLayoutOptions& options);

private:
    FbePluginSettings::Store store_{L"export-pdf", L"Software\\FBETeam\\FictionBook Editor Next\\ExportPDF"};
};

}
