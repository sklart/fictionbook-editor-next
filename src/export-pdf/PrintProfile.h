#pragma once

#include "PrintBookLayout.h"
#include <filesystem>

namespace FbePrint {

BookLayoutOptions DefaultBookLayout();
enum class PrintPreset { BookA5, OfficeA4, BookSixByNine, EconomyGray };
BookLayoutOptions MakePrintPreset(PrintPreset preset);
bool ApplyPrintProfile(const std::wstring& profile, BookLayoutOptions& options);
HRESULT LoadPrintProfile(const std::filesystem::path& path, BookLayoutOptions& options);
HRESULT SavePrintProfile(const std::filesystem::path& path, const BookLayoutOptions& options);

}
