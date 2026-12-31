// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <algorithm>
#include <condition_variable>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <mutex>
#include <sched.h>
#include <string>
#include <thread>

namespace f5build
{
// Compilation is also used by the launcher while a game is running. Respect a
// container's cgroup v2 headroom in addition to the machine's available pages.
inline uint64_t headroomMiB()
{
    std::ifstream mem("/proc/meminfo");
    std::string key;
    uint64_t kb = 0, bytes = UINT64_MAX;
    while (mem >> key >> kb) {
        if (key == "MemAvailable:") { bytes = kb * 1024; break; }
        mem.ignore(128, '\n');
    }
    std::ifstream groups("/proc/self/cgroup");
    std::string path = "/sys/fs/cgroup";
    while (std::getline(groups, key)) {
        if (key.compare(0, 4, "0::/") == 0 && key.find("..") == std::string::npos) {
            if (key.size() > 4) path += key.substr(3);
            break;
        }
    }
    for (;;) {
        uint64_t used = 0, limit = 0;
        if (std::ifstream(path + "/memory.current") >> used)
            for (const char* file : {"/memory.max", "/memory.high"})
                if (std::ifstream(path + file) >> limit)
                    bytes = std::min(bytes, limit > used ? limit - used : uint64_t(0));
        if (path == "/sys/fs/cgroup") break;
        path.resize(path.find_last_of('/'));
    }
    return bytes == UINT64_MAX ? 0 : bytes >> 20;
}

// An individual persistent or attention shader can take over 1 GiB. Admit
// only one such job at a time; smaller kernels may run in the remaining RAM.
// Keep at least one worker live even when memory telemetry is unavailable.
struct Budget
{
    static constexpr uint64_t reserve = 768, large = 1536, small = 384;
    uint64_t available = headroomMiB();
    unsigned threads(bool lookupOnly) const
    {
        if (lookupOnly || available <= reserve + large) return 1;
        unsigned cpus = std::thread::hardware_concurrency();
        cpu_set_t set;
        if (!sched_getaffinity(0, sizeof(set), &set)) cpus = unsigned(CPU_COUNT(&set));
        unsigned n = std::clamp(cpus * 2 / 3, 1u, 8u);
        if (const char* e = std::getenv("NR_PIPELINE_THREADS")) n = unsigned(std::clamp(std::atoi(e), 1, 64));
        return unsigned(std::min<uint64_t>(n, 1 + (available - reserve - large) / small));
    }
    std::mutex lock;
    std::condition_variable changed;
    bool busy = false;
    unsigned active = 0;

    // Called under lock. The live reading accounts for memory pressure from
    // outside F5, while the initial reservation covers jobs still starting up.
    bool admit(bool heavy) const
    {
        if (!active) return true;
        if (heavy && busy) return false;
        const uint64_t cost = heavy ? large : small;
        return reserve + cost + (busy ? large - small : 0) + active * small <= available &&
               reserve + cost <= headroomMiB();
    }
};
}
