#include "pch.h"
#include <Logger.h>
#include "probe.h"
#include <dlssnr/DlssNrFeature_Vk.h>
#include <algorithm>
#include <atomic>
#include <cstring>
#include <thread>
#include <vector>

namespace
{
constexpr unsigned kGrid = 12, kTile = 8, kTexels = kGrid * kGrid * kTile * kTile, kBytes = kTexels * 8, kLater = 16;
struct State
{
    VkDevice d {}; VkBuffer buffer {}; VkDeviceMemory memory {}; const uint16_t* at = nullptr; bool failed = false;
    unsigned calls = 0, turn = ~0u, wait = 0, taken = 0, format = 0, queued = 0;
} g;
std::atomic<bool> g_reading; // a thread is on the buffer
float Half(uint16_t h)
{
    const int e = h >> 10 & 31, m = h & 1023; const float v = e == 31 ? (m ? NAN : INFINITY) : e ? std::ldexp(1.f + m / 1024.f, e - 15) : std::ldexp(m / 1024.f, -14); return h >> 15 ? -v : v;
}
bool Make(const F5Seam& s)
{
    g.d = s.device; VkBufferCreateInfo b { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO }; b.size = 2 * kBytes; b.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT; if (vkCreateBuffer(g.d, &b, nullptr, &g.buffer)) return false;
    VkMemoryRequirements r; vkGetBufferMemoryRequirements(g.d, g.buffer, &r); VkPhysicalDeviceMemoryProperties mem; vkGetPhysicalDeviceMemoryProperties(s.gpu, &mem);
    // Cached where there is such a type: RADV's first visible one is write-combined, which the processor reads very slowly.
    constexpr VkMemoryPropertyFlags seen = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT; uint32_t type = ~0u;
    for (const VkMemoryPropertyFlags want : { seen | VK_MEMORY_PROPERTY_HOST_CACHED_BIT, seen }) for (uint32_t k = 0; k < mem.memoryTypeCount && type == ~0u; ++k) if ((r.memoryTypeBits >> k & 1) && (mem.memoryTypes[k].propertyFlags & want) == want) type = k;
    VkMemoryAllocateInfo a { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO }; a.allocationSize = r.size; a.memoryTypeIndex = type; void* p = nullptr;
    if (type == ~0u || vkAllocateMemory(g.d, &a, nullptr, &g.memory) || vkBindBufferMemory(g.d, g.buffer, g.memory, 0) || vkMapMemory(g.d, g.memory, 0, VK_WHOLE_SIZE, 0, &p)) return false;
    g.at = (const uint16_t*) p; return true;
}
// On a thread of its own: the host records its frame meanwhile.
void Report(const uint16_t* at, unsigned turn, unsigned queued, double white)
{
    std::vector<uint16_t> copy(kBytes); memcpy(copy.data(), at, 2 * kBytes); // both pictures, read once
    std::vector<float> light; light.reserve(kTexels); double change = 0, sum = 0; unsigned moved = 0, broken = 0; const uint16_t *a = copy.data(), *b = a + kBytes / 2;
    for (unsigned i = 0; i < kTexels; ++i, a += 4, b += 4)
    {
        float l[2]; bool ok = true; double d = 0;
        for (int v = 0; v < 2; ++v) { const uint16_t* p = v ? b : a; const float c[3] { Half(p[0]), Half(p[1]), Half(p[2]) }; l[v] = .2126f * c[0] + .7152f * c[1] + .0722f * c[2]; ok &= std::isfinite(l[v]); }
        if (!ok) { ++broken; continue; }
        for (int k = 0; k < 3; ++k) d += std::fabs(Half(a[k]) - Half(b[k])) / 3; change += d; sum += std::fabs(l[0]); moved += d > .01 * std::fabs(l[0]); light.push_back(l[0]);
    }
    if (light.empty()) return;
    std::sort(light.begin(), light.end()); auto part = [&](double q) { return light[size_t(q * (light.size() - 1))]; };
    fprintf(stderr, "F5-PROOF %s Super Resolution, queue work %u: the picture given to F5 is %.4g / %.4g / %.4g (dark / middle / bright), white point %.4g; F5 changed it by %.1f%%, %.0f%% of the points; %u not numbers\n",
            turn ? "before" : "after", queued, part(.05), part(.5), part(.95), white, sum > 0 ? 100 * change / sum : 0., 100. * moved / light.size(), broken);
}
}

void F5Probe::Next(const F5Seam& s)
{
    if (s.before > 1 || g.failed) return;
    if (g.wait && !--g.wait) 
    {
        if (g.taken == 3 && !g_reading.exchange(true))
            try { std::thread([at = g.at, turn = g.turn, queued = g.queued, white = double(DlssNr::HostWhitePointVk())] { try { Report(at, turn, queued, white); } catch (const std::exception&) {} g_reading = false; g_reading.notify_all(); }).detach(); }
            catch (const std::exception&) { g_reading = false; }
        g.taken = 0;
    }
}

void F5Probe::Take(const F5Seam& s, const F5Image& i, VkImageLayout layout, int which)
{
    if (s.before > 1 || g.failed || g.wait) return;
    if (!which && g_reading) return;
    if (!which)
    {
        if (g.turn != s.before) { g.turn = s.before; g.calls = 0; }
        if (const unsigned n = ++g.calls; n != 90 && n % 600) return;
        if (!g.d && !Make(s)) { g.failed = true; LOG_WARN("no samples of the host's picture"); return; }
        g.taken = 0;
    }
    else if (g.taken != 1) return;
    if (i.format != VK_FORMAT_R16G16B16A16_SFLOAT || i.width < kGrid * kTile || i.height < kGrid * kTile) { if (g.format != unsigned(i.format)) { g.format = i.format; fprintf(stderr, "F5-PROOF the picture has format %u, %ux%u: not sampled\n", unsigned(i.format), i.width, i.height); } g.taken = 0; return; }
    auto turn = [&](VkImageLayout from, VkImageLayout to)
    {
        const VkImageMemoryBarrier b { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, nullptr, VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT, VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT, from, to, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, i.image, { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
        vkCmdPipelineBarrier(s.cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr, 0, nullptr, 1, &b);
    };
    // The same places of both pictures, which have one size.
    VkBufferImageCopy r[kGrid * kGrid] {};
    for (unsigned k = 0; k < kGrid * kGrid; ++k)
    {
        r[k].bufferOffset = VkDeviceSize(which) * kBytes + VkDeviceSize(k) * kTile * kTile * 8; r[k].imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }; r[k].imageExtent = { kTile, kTile, 1 };
        r[k].imageOffset = { int((i.width - kTile) * (2 * (k % kGrid) + 1) / (2 * kGrid) & ~7u), int((i.height - kTile) * (2 * (k / kGrid) + 1) / (2 * kGrid) & ~7u), 0 };
    }
    turn(layout, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL); vkCmdCopyImageToBuffer(s.cmd, i.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, g.buffer, kGrid * kGrid, r); turn(VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, layout);
    const VkBufferMemoryBarrier seen { VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER, nullptr, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_HOST_READ_BIT, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, g.buffer, 0, VK_WHOLE_SIZE };
    vkCmdPipelineBarrier(s.cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 0, nullptr, 1, &seen, 0, nullptr);
    g.taken |= 1 << which; if (which) { g.wait = kLater * 2; ++g.queued; } // two calls a frame
}

void F5Probe::Drop()
{
    g_reading.wait(true); if (!g.d) return;
    vkDestroyBuffer(g.d, g.buffer, nullptr); vkFreeMemory(g.d, g.memory, nullptr); g = {};
}
