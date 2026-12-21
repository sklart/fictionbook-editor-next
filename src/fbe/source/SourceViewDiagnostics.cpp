#include "../stdafx.h"
#include "SourceViewDiagnostics.h"
#include "VirtualAddressRange.h"
#include "../StartupTrace.h"
#include "../testing/RuntimeTestScenarioMode.h"
#include <algorithm>
#include <psapi.h>

namespace FbeSourceDiagnostics
{
namespace
{
std::vector<SourceProfileSample> g_profileSamples;
}

SourceViewPhaseProfiler::SourceViewPhaseProfiler(bool enabled) :
	m_enabled(enabled), m_frequency(0), m_start(0)
{
	if (!m_enabled) return;
	LARGE_INTEGER frequency = {}; LARGE_INTEGER start = {};
	::QueryPerformanceFrequency(&frequency); ::QueryPerformanceCounter(&start);
	m_frequency = frequency.QuadPart; m_start = start.QuadPart;
	g_profileSamples.clear();
}

void SourceViewPhaseProfiler::Mark(const char* phase, const wchar_t* traceCode) const
{
	if (!m_enabled) return;
	LARGE_INTEGER now = {}; ::QueryPerformanceCounter(&now);
	SourceProfileSample sample = {};
	sample.phase = phase;
	sample.elapsedMilliseconds = (now.QuadPart - m_start) * 1000.0 / m_frequency;
	g_profileSamples.push_back(sample);
	if (traceCode && StartupTrace::Enabled() && RuntimeTests::IsScenario(L"large-text-workload"))
	{
		wchar_t enabled[2] = {};
		if (::GetEnvironmentVariableW(L"FBE_PHASE_D_TRACE_PHASES", enabled, _countof(enabled)) == 1 && enabled[0] == L'1')
			StartupTrace::Event(L"source-phase", traceCode, L"");
	}
}

const std::vector<SourceProfileSample>& ProfileSamples()
{
	return g_profileSamples;
}

ProcessMemorySnapshot GetProcessMemorySnapshot()
{
	ProcessMemorySnapshot snapshot = {};
	PROCESS_MEMORY_COUNTERS_EX counters = {}; counters.cb = sizeof(counters);
	if (::GetProcessMemoryInfo(::GetCurrentProcess(),
		reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters), sizeof(counters)))
	{
		snapshot.privateBytes = counters.PrivateUsage;
		snapshot.workingSetBytes = counters.WorkingSetSize;
	}
	SYSTEM_INFO systemInfo = {}; ::GetSystemInfo(&systemInfo);
	const std::uintptr_t maximum = reinterpret_cast<std::uintptr_t>(systemInfo.lpMaximumApplicationAddress);
	for (std::uintptr_t address = 0; address < maximum; )
	{
		MEMORY_BASIC_INFORMATION memory = {};
		const SIZE_T result = ::VirtualQuery(reinterpret_cast<LPCVOID>(address), &memory, sizeof(memory));
		if (result == 0) break;
		if (memory.State == MEM_COMMIT) snapshot.committedBytes += memory.RegionSize;
		else if (memory.State == MEM_RESERVE) snapshot.reservedBytes += memory.RegionSize;
		else if (memory.State == MEM_FREE) snapshot.largestFreeRegionBytes =
			(std::max)(snapshot.largestFreeRegionBytes, memory.RegionSize);
		std::uintptr_t nextAddress = 0;
		if (!NextVirtualRegion(reinterpret_cast<std::uintptr_t>(memory.BaseAddress), memory.RegionSize, address, nextAddress)) break;
		address = nextAddress;
	}
	return snapshot;
}

void TraceLargeTextMemory(const wchar_t* stage)
{
	if (!StartupTrace::Enabled() || !RuntimeTests::IsScenario(L"large-text-workload")) return;
	wchar_t enabled[2] = {};
	if (::GetEnvironmentVariableW(L"FBE_PHASE_D_TRACE_PHASES", enabled, _countof(enabled)) != 1 ||
		enabled[0] != L'1') return;
	try
	{
		const auto memory = GetProcessMemorySnapshot();
		CString details;
		details.Format(L"source-private-bytes=%Iu; source-working-set-bytes=%Iu; source-committed-bytes=%Iu; "
			L"source-reserved-bytes=%Iu; source-largest-free-region-bytes=%Iu",
			memory.privateBytes, memory.workingSetBytes, memory.committedBytes, memory.reservedBytes,
			memory.largestFreeRegionBytes);
		StartupTrace::Event(L"source-memory", stage, details);
	}
	catch (...) {} // Diagnostics must not change the transition result under memory pressure.
}
}
