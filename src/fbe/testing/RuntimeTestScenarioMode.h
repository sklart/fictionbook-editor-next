#pragma once

#include <cwchar>

namespace RuntimeTests
{
inline bool IsScenario(const wchar_t* expectedScenario)
{
	if (!expectedScenario)
		return false;

	wchar_t testMode[4] = {}, scenario[64] = {};
	const DWORD testModeLength = ::GetEnvironmentVariable(L"FBE_NEXT_TEST_MODE", testMode, _countof(testMode));
	const DWORD scenarioLength = ::GetEnvironmentVariable(L"FBE_NEXT_TEST_SCENARIO", scenario, _countof(scenario));
	return testModeLength == 1 && testMode[0] == L'1' &&
		scenarioLength == std::wcslen(expectedScenario) && std::wcscmp(scenario, expectedScenario) == 0;
}

inline bool ConsumeXmlMemoryFault(const wchar_t* point, const wchar_t* scenario = L"xml-script-backend-runtime")
{
    wchar_t fault[48] = {};
    if (!IsScenario(scenario) ||
        ::GetEnvironmentVariableW(L"FBE_NEXT_TEST_XML_MEMORY_FAULT", fault, _countof(fault)) != std::wcslen(point) ||
        std::wcscmp(fault, point) != 0) return false;
    ::SetEnvironmentVariableW(L"FBE_NEXT_TEST_XML_MEMORY_FAULT", nullptr);
    return true;
}
}
