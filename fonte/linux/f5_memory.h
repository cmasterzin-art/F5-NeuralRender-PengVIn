#pragma once
// Video memory that F5 lets go of stays here for its next use. A running title takes every free megabyte at once, and memory asked for again then
// lands in system RAM, where the network runs many times slower. One thread at a time (the host's calls hold F5's lock). SPDX-License-Identifier: GPL-3.0-only
#include <algorithm>
#include <cstdint>
#include <vector>
#include <vulkan/vulkan.h>
namespace F5Memory
{
struct Block { VkDevice device; VkDeviceMemory memory; uint64_t size; uint32_t type; };
inline std::vector<Block> held, given;
inline unsigned quiet = 0; // calls since the last change
inline uint64_t Bytes() { uint64_t n = 0; for (auto& b : held) n += b.size; for (auto& b : given) n += b.size; return n; }
inline void Purge(VkDevice device) { for (auto i = held.begin(); i != held.end();) if (i->device == device) { vkFreeMemory(device, i->memory, nullptr); i = held.erase(i); } else ++i; }
inline VkResult Take(VkDevice device, uint64_t size, uint32_t type, VkDeviceMemory* out)
{
    quiet = 0; auto best = held.end();
    for (auto i = held.begin(); i != held.end(); ++i)
        if (i->device == device && i->type == type && i->size >= size && i->size - size <= size / 2 + (4u << 20) && (best == held.end() || i->size < best->size)) best = i;
    if (best != held.end()) { *out = best->memory; given.push_back(*best); held.erase(best); return VK_SUCCESS; }
    VkMemoryAllocateFlagsInfo flags { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO, nullptr, VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT };
    const VkMemoryAllocateInfo info { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, &flags, size, type };
    // Blocks that fit nothing give their room back right before the new one is asked for.
    if (size > (4u << 20)) for (auto i = held.begin(); i != held.end();) if (i->device == device && i->size < size) { vkFreeMemory(device, i->memory, nullptr); i = held.erase(i); } else ++i;
    VkResult r = vkAllocateMemory(device, &info, nullptr, out);
    if (r != VK_SUCCESS && !held.empty()) { Purge(device); r = vkAllocateMemory(device, &info, nullptr, out); }
    if (r == VK_SUCCESS) given.push_back({ device, *out, size, type });
    return r;
}
// The card has finished with it, and its buffer or image is gone.
inline void Give(VkDevice device, VkDeviceMemory memory)
{
    quiet = 0; const auto i = std::find_if(given.begin(), given.end(), [&](auto& b) { return b.device == device && b.memory == memory; });
    if (i == given.end()) { vkFreeMemory(device, memory, nullptr); return; }
    held.push_back(*i); given.erase(i);
}
}
