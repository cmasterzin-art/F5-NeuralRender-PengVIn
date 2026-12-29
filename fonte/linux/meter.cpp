// SPDX-License-Identifier: GPL-3.0-only
#include "pch.h"
#include <dlssnr/DlssNrFeature_Vk.h>
#include "f5_memory.h"
#include "f5_model.h"
#include "meter.h"
#include <dirent.h>
#include <thread>
#include <time.h>
#include <unistd.h>
namespace
{
long long Now(clockid_t c) { timespec t; clock_gettime(c, &t); return t.tv_sec * 1000000000ll + t.tv_nsec; }
struct Sum { long long wall = 0, cpu = 0, worst = 0; unsigned calls = 0; } g_sum;
long long g_since = 0; unsigned long long g_ran = 0; double g_gpu = 0; unsigned g_gpuSeen = 0;

// Every thread's processor time so far, by name (threads of a pool share one, without its number), and this process's memory on the card.
struct Threads { std::map<std::string, std::pair<long long, int>> by; long long at = 0; };
Threads Read()
{
    Threads r; r.at = Now(CLOCK_MONOTONIC); const long tick = sysconf(_SC_CLK_TCK);
    if (DIR* d = opendir("/proc/self/task"))
    {
        while (const dirent* e = readdir(d))
        {
            char path[64], text[512]; snprintf(path, sizeof path, "/proc/self/task/%.20s/stat", e->d_name); FILE* f = fopen(path, "r"); if (!f) continue;
            const size_t n = fread(text, 1, sizeof text - 1, f); fclose(f); text[n] = 0; char* open = strchr(text, '('); char* close = strrchr(text, ')'); if (!open || !close) continue;
            unsigned long user = 0, system = 0; if (sscanf(close + 2, "%*c %*d %*d %*d %*d %*d %*u %*u %*u %*u %*u %lu %lu", &user, &system) != 2) continue;
            std::string name(open + 1, close); while (!name.empty() && (isdigit((unsigned char) name.back()) || strchr("-_#: ", name.back()))) name.pop_back();
            auto& t = r.by[name]; t.first += (user + system) * 1000ll / tick; ++t.second;
        }
        closedir(d);
    }
    return r;
}
std::string Card()
{
    std::string out; std::set<std::string> seen;
    if (DIR* d = opendir("/proc/self/fdinfo"))
    {
        long vram = 0, ram = 0, evicted = 0, used = 0, total = 0;
        while (const dirent* e = readdir(d))
        {
            char path[64]; snprintf(path, sizeof path, "/proc/self/fdinfo/%.20s", e->d_name); FILE* f = fopen(path, "r"); if (!f) continue;
            char line[256], client[64] = ""; long v = 0, g = 0, x = 0; bool drm = false;
            while (fgets(line, sizeof line, f))
            {
                if (!strncmp(line, "drm-", 4)) drm = true; sscanf(line, "drm-client-id: %63s", client); sscanf(line, "drm-memory-vram: %ld", &v); sscanf(line, "drm-memory-gtt: %ld", &g);
                sscanf(line, "nouveau-evicted-vram: %ld", &x); sscanf(line, "nouveau-vram-used: %ld", &used); sscanf(line, "nouveau-vram-total: %ld", &total);
            }
            fclose(f); if (drm && seen.insert(client).second) { vram += v; ram += g; evicted += x; }
        }
        closedir(d); out = std::format("this process {} MB on the card, {} in RAM, {} pushed out; whole card {} of {}", vram >> 10, ram >> 10, evicted >> 10, used >> 10, total >> 10);
    }
    return out;
}
void Report(std::string f5)
{
    static std::mutex one; std::unique_lock lock(one, std::try_to_lock); if (!lock) return;
    static Threads last; Threads now = Read(); const double seconds = (now.at - last.at) * 1e-9; std::string cpu;
    if (last.at)
    {
        std::vector<std::pair<double, std::string>> most; double all = 0;
        for (auto& [name, t] : now.by) { const auto i = last.by.find(name); const double p = std::max(0.0, (t.first - (i == last.by.end() ? 0 : i->second.first)) / seconds / 10); all += p; most.push_back({ p, std::format("{} x{} {:.0f}%", name, t.second, p) }); }
        std::sort(most.rbegin(), most.rend()); cpu = std::format("processor {:.0f}% (100 = one core):", all); for (size_t i = 0; i < std::min<size_t>(most.size(), 10); ++i) cpu += (i ? ", " : " ") + most[i].second;
    }
    last = std::move(now); fprintf(stderr, "F5-METER %s; %s\n", f5.c_str(), Card().c_str()); if (!cpu.empty()) fprintf(stderr, "F5-METER %s\n", cpu.c_str());
}
}
F5Meter::Call::Call(unsigned t) : turn(t), wall(Now(CLOCK_MONOTONIC)), cpu(Now(CLOCK_THREAD_CPUTIME_ID)) {}
F5Meter::Call::~Call()
{
    const long long end = Now(CLOCK_MONOTONIC), took = end - wall; g_sum.wall += took; g_sum.cpu += Now(CLOCK_THREAD_CPUTIME_ID) - cpu; g_sum.worst = std::max(g_sum.worst, took); ++g_sum.calls;
    if (const auto ms = DlssNr::LastGpuTimeVk()) { g_gpu += *ms; ++g_gpuSeen; }
    if (!g_since) g_since = end; const double seconds = (end - g_since) * 1e-9; if (seconds < 30) return;
    const auto c = F5Host::Counters(); const double pictures = double(c.evaluated - g_ran);
    auto line = std::format("{:.1f} calls/s, {:.1f} network runs/s, {} passes' networks, graphics {:.2f} ms a picture, processor {:.3f} ms a call (longest {:.2f}), F5's own memory {} MB", g_sum.calls / seconds, pictures / seconds, c.features,
                            g_gpuSeen ? g_gpu / g_gpuSeen : 0.0, g_sum.cpu * 1e-6 / g_sum.calls, g_sum.worst * 1e-6, F5Memory::Bytes() >> 20);
    if (finished) line += std::format(", {} of {} finished pictures without motion vectors", blind, finished);
    finished = blind = 0; g_sum = {}; g_since = end; g_ran = c.evaluated; g_gpu = 0; g_gpuSeen = 0;
    try { std::thread(Report, std::move(line)).detach(); } catch (const std::exception&) {}
}
