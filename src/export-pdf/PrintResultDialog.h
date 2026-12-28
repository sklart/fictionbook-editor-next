#pragma once

#include <windows.h>
#include <filesystem>

namespace FbePrint {

enum class PrintResultAction { Close, OpenPdf, OpenFolder };

PrintResultAction ChoosePrintResultAction(HINSTANCE instance, HWND owner, const std::filesystem::path& destination);
void PresentPrintResult(HINSTANCE instance, HWND owner, const std::filesystem::path& destination) noexcept;

}
