#pragma once

#include <windows.h>
#include <string>

namespace FbeConversion {

// Only diagnostic ASan builds call this. Hold a short-lived converter until
// the test runner has opened a handle and verified its instrumented image.
inline bool WaitForSanitizerProcessObservation()
{
    wchar_t token[33] = {};
    const DWORD length = ::GetEnvironmentVariableW(L"FBE_ASAN_PROCESS_OBSERVER", token, _countof(token));
    if (length == 0) return true;
    if (length != _countof(token) - 1) return false;
    for (DWORD i = 0; i < length; ++i) {
        const wchar_t value = token[i];
        if (!(value >= L'0' && value <= L'9') && !(value >= L'a' && value <= L'f')) return false;
    }

    std::wstring name = L"Local\\FbeAsanObserved-";
    name += token;
    name += L"-";
    name += std::to_wstring(::GetCurrentProcessId());
    const HANDLE observed = ::CreateEventW(nullptr, TRUE, FALSE, name.c_str());
    if (!observed) return false;
    const DWORD result = ::WaitForSingleObject(observed, 20000);
    ::CloseHandle(observed);
    return result == WAIT_OBJECT_0;
}

}
