#pragma once

#include "PrintBookLayout.h"

namespace FbePrint {

BookLayoutOptions DefaultBookLayout();
bool ApplyPrintProfile(const std::wstring& profile, BookLayoutOptions& options);

}
