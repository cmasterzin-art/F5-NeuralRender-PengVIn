#pragma once
// Video memory that F5 lets go of stays here for its next use. A running title takes every free megabyte at once, and memory asked for again then
// lands in system RAM, where the network runs many times slower. Any thread: a network may be built beside the frames. SPDX-License-Identifier: GPL-3.0-only
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <vector>
#include <vulkan/vulkan.h>
namespace F5Memory
{
struct Block { VkDevice device; VkDeviceMemory memory; uint64_t size; uint32_t type; uint64_t asked = 0; const char* what = ""; };
inline std::recursive_mutex& Lock() { static auto& m = *new std::recursive_mutex; return m; }
inline std::vector<Block> held, given;
inline unsigned quiet = 0; // calls since the last change
inline thread_local const char* what = ""; // whose the next block is, for the list below
inline uint64_t most = 0;                  // the highest Bytes() since the last list
inline uint64_t Bytes() { std::lock_guard l(Lock()); uint64_t n = 0; for (auto& b : held) n += b.size; for (auto& b : given) n += b.size; return n; }
inline void Purge(VkDevice device) { std::lock_guard l(Lock()); for (auto i = held.begin(); i != held.end();) if (i->device == device) { vkFreeMemory(device, i->memory, nullptr); i = held.erase(i); } else ++i; }
// F5_MEM=1: every block with its owner, once things have been quiet for a second (test only)
inline bool Lists() { static const bool on = getenv("F5_MEM"); return on; }
inline void List()
{
    std::lock_guard l(Lock()); uint64_t used = 0, idle = 0; for (auto& b : given) used += b.size; for (auto& b : held) idle += b.size;
    fprintf(stderr, "F5-MEM %.1f MB in %zu blocks, %.1f held in %zu, highest %.1f\n", used / 1048576., given.size(), idle / 1048576., held.size(), std::max(most, used + idle) / 1048576.); most = 0;
    auto all = given; std::sort(all.begin(), all.end(), [](auto& a, auto& b) { return a.size > b.size; });
    for (auto& b : all) if (b.size >= 1u << 20) fprintf(stderr, "F5-MEM   %7.1f (%7.1f) %s\n", b.size / 1048576., b.asked / 1048576., b.what);
    for (auto& b : held) fprintf(stderr, "F5-MEM   %7.1f held, was %s\n", b.size / 1048576., b.what);
}
inline VkResult Take(VkDevice device, uint64_t size, uint32_t type, VkDeviceMemory* out)
{
    std::lock_guard l(Lock()); quiet = 0; auto best = held.end();
    for (auto i = held.begin(); i != held.end(); ++i)
        if (i->device == device && i->type == type && i->size >= size && i->size - size <= size / 8 + (4u << 20) && (best == held.end() || i->size < best->size)) best = i;
    if (best != held.end()) { *out = best->memory; best->asked = size; best->what = what; given.push_back(*best); held.erase(best); return VK_SUCCESS; }
    VkMemoryAllocateFlagsInfo flags { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO, nullptr, VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT };
    const VkMemoryAllocateInfo info { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, &flags, size, type };
    // It does not fit any: as much as it takes is given back right before it is asked for, the largest first, so that a change of size needs no more
    // than the larger of the two. The rest may still fit what is asked for next.
    if (size > (4u << 20)) for (uint64_t back = 0; back < size;)
    {
        auto top = held.end(); for (auto i = held.begin(); i != held.end(); ++i) if (i->device == device && (top == held.end() || i->size > top->size)) top = i;
        if (top == held.end()) break;
        back += top->size; vkFreeMemory(device, top->memory, nullptr); held.erase(top);
    }
    VkResult r = vkAllocateMemory(device, &info, nullptr, out);
    if (r != VK_SUCCESS && !held.empty()) { Purge(device); r = vkAllocateMemory(device, &info, nullptr, out); }
    if (r == VK_SUCCESS) given.push_back({ device, *out, size, type, size, what });
    if (Lists()) most = std::max(most, Bytes());
    return r;
}
// The card has finished with it, and its buffer or image is gone.
inline void Give(VkDevice device, VkDeviceMemory memory)
{
    std::lock_guard l(Lock()); quiet = 0; const auto i = std::find_if(given.begin(), given.end(), [&](auto& b) { return b.device == device && b.memory == memory; });
    if (i == given.end()) { vkFreeMemory(device, memory, nullptr); return; }
    held.push_back(*i); given.erase(i);
}
}
