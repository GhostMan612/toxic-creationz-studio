#pragma once

#include <cstdint>

#if defined(_WIN32)
// NOMINMAX first: a bare <windows.h> defines min/max macros that break
// every std::min/std::max use after this header in the including TU
// (MSVC C2589 "'(' illegal token on right side of '::'") — that is what
// failed the Windows leg of PR #73 (VocalSpecAnalyzer.h + Main.cpp).
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <psapi.h>
#elif defined(__APPLE__)
#include <mach/mach.h>
#elif defined(__linux__)
#include <cstdio>
#include <cstring>
#endif

//==============================================================================
// Current-process RSS in bytes (A-07 soak block). One small #ifdef helper,
// no dependency: Windows GetProcessMemoryInfo (WorkingSetSize), Linux
// /proc/self/status VmRSS, macOS task_info resident_size. Returns 0 when
// the platform value cannot be read — the soak block treats 0 as "no
// measurement" and fails loudly rather than asserting on a missing number.
//==============================================================================
namespace tcs
{
    inline std::uint64_t getCurrentRssBytes()
    {
#if defined(_WIN32)
        PROCESS_MEMORY_COUNTERS pmc {};
        if (GetProcessMemoryInfo (GetCurrentProcess(), &pmc, sizeof (pmc)) == 0)
            return 0;
        return static_cast<std::uint64_t> (pmc.WorkingSetSize);
#elif defined(__APPLE__)
        task_basic_info info {};
        mach_msg_type_number_t count = TASK_BASIC_INFO_COUNT;
        if (task_info (mach_task_self(), TASK_BASIC_INFO,
                       reinterpret_cast<task_info_t> (&info), &count) != KERN_SUCCESS)
            return 0;
        return static_cast<std::uint64_t> (info.resident_size);
#elif defined(__linux__)
        std::FILE* f = std::fopen ("/proc/self/status", "r");
        if (f == nullptr)
            return 0;
        char line[256];
        std::uint64_t rssKb = 0;
        while (std::fgets (line, sizeof (line), f) != nullptr)
        {
            if (std::strncmp (line, "VmRSS:", 6) == 0)
            {
                unsigned long long kb = 0;
                if (std::sscanf (line + 6, "%llu", &kb) == 1)
                    rssKb = static_cast<std::uint64_t> (kb);
                break;
            }
        }
        std::fclose (f);
        return rssKb * 1024ULL;
#else
        return 0;
#endif
    }
}
