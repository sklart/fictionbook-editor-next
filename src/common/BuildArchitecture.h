#pragma once

namespace FbeBuild {

#ifdef _WIN64
inline constexpr wchar_t Architecture[] = L"x64";
#else
inline constexpr wchar_t Architecture[] = L"Win32";
#endif

} // namespace FbeBuild
