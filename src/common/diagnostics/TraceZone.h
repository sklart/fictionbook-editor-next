#pragma once

#if defined(FBE_TRACY_DIAGNOSTIC)
#include <chrono>
#include <cstdlib>
#include <thread>

namespace FbeDiagnostics
{
    constexpr const char* TraceFileName(const char* path) noexcept
    {
        const char* filename = path;
        for (; *path; ++path)
        {
            if (*path == '/' || *path == '\\')
                filename = path + 1;
        }
        return filename;
    }
}

#define TracyFile ::FbeDiagnostics::TraceFileName(__FILE__)
#include <tracy/Tracy.hpp>

namespace FbeDiagnostics
{
    inline bool TraceActive() noexcept
    {
        static const bool ready = [] {
            std::size_t size = 0;
            if (::getenv_s(&size, nullptr, 0, "FBE_TRACY_WAIT_FOR_CAPTURE") == 0 && size != 0)
            {
                const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(8);
                while (!TracyIsConnected && std::chrono::steady_clock::now() < deadline)
                    std::this_thread::sleep_for(std::chrono::milliseconds(15));
            }
            return true;
        }();
        return ready;
    }
}

#define FBE_TRACE_ZONE(name) ZoneNamedN(TracyConcat(fbeTraceZone, __LINE__), name, ::FbeDiagnostics::TraceActive())
#else
#define FBE_TRACE_ZONE(name) ((void)0)
#endif
