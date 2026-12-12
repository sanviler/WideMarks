// Process statistics for the technical overlays (Insert): CPU use of the process (% of one core, averaged since the
// last call) and the memory it uses (MB). No SDL.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <chrono>
#include <cstdint>
#include <cstdio>
#if defined(_WIN32)
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#  include <psapi.h>
// the Windows headers define words that other code uses as names (rpcndr.h: small, hyper)
#  undef small
#  undef hyper
#  undef min
#  undef max
#else
#  include <sys/resource.h>
#  include <unistd.h>
#endif

namespace wm {

class ProcStat {
public:
    // call about once a second: updates cpu() and memMb()
    void update() {
        const double wall = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
        const double cpuNow = cpuSeconds();
        if (lastWall_ > 0 && wall > lastWall_) cpu_ = 100.0 * (cpuNow - lastCpu_) / (wall - lastWall_);
        lastWall_ = wall; lastCpu_ = cpuNow;
        mem_ = memBytes() / (1024.0 * 1024.0);
    }
    double cpu() const { return cpu_; }              // % of one core (can pass 100 with threads)
    double memMb() const { return mem_; }
    static int cores() {
#if defined(_WIN32)
        SYSTEM_INFO si; GetSystemInfo(&si); return int(si.dwNumberOfProcessors);
#else
        const long n = sysconf(_SC_NPROCESSORS_ONLN); return n > 0 ? int(n) : 1;
#endif
    }
private:
    double lastWall_ = 0, lastCpu_ = 0, cpu_ = 0, mem_ = 0;
    static double cpuSeconds() {
#if defined(_WIN32)
        FILETIME c, e, k, u;
        if (!GetProcessTimes(GetCurrentProcess(), &c, &e, &k, &u)) return 0;
        auto v = [](const FILETIME& f) { return double((uint64_t(f.dwHighDateTime) << 32) | f.dwLowDateTime) * 1e-7; };
        return v(k) + v(u);
#else
        rusage r{};
        getrusage(RUSAGE_SELF, &r);
        return double(r.ru_utime.tv_sec + r.ru_stime.tv_sec) + double(r.ru_utime.tv_usec + r.ru_stime.tv_usec) * 1e-6;
#endif
    }
    static double memBytes() {
#if defined(_WIN32)
        PROCESS_MEMORY_COUNTERS pmc{};
        if (K32GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof pmc)) return double(pmc.WorkingSetSize);
        return 0;
#elif defined(__linux__)
        long pages = 0, rss = 0;
        if (FILE* f = std::fopen("/proc/self/statm", "r")) {
            if (std::fscanf(f, "%ld %ld", &pages, &rss) != 2) rss = 0;
            std::fclose(f);
        }
        return double(rss) * double(sysconf(_SC_PAGESIZE));
#else
        rusage r{};
        getrusage(RUSAGE_SELF, &r);
        return double(r.ru_maxrss);                  // macOS: bytes (peak)
#endif
    }
};

} // namespace wm
