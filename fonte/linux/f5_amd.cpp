// SPDX-License-Identifier: GPL-3.0-only
#include "pch.h"
#include <Config.h>
#include <Logger.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <dlfcn.h>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>
#include "f5_amd.h"
#include "f5_seam.h"

namespace
{
// PengVIn's dlssnr::Controls and dlssnr::Motion
struct Controls { uint32_t style; float intensity, tone, structure, skin, history; bool mask, skinLinked, seedFixed, preHistory, grade, gradeFast, historyF16; };
struct Motion { VkImage image; VkFormat format; uint32_t width, height; float scale[2]; };
static_assert(sizeof(Controls) == 32 && sizeof(Motion) == 32);
using Lock = void* (*) (const void*); using Unlock = void (*)(void*);
struct Api
{
    void* (*create)(VkInstance, VkPhysicalDevice, VkDevice, VkQueue, uint32_t, const void*, Lock, Unlock, const char*, uint32_t, uint32_t, VkFormat, int, int, char*, size_t) = nullptr;
    int (*record)(void*, VkCommandBuffer, VkImage, VkFormat, uint32_t, uint32_t, bool, const Controls*, const Motion*, char*, size_t) = nullptr;
    void (*destroy)(void*) = nullptr;
};
struct Host { F5AmdHost at {}; std::string library, root; } g_host; // the strings outlive the host's
std::atomic<bool> g_on; Api g_api; std::string g_broken; std::mutex g_say, g_making; std::string g_status; std::atomic<unsigned> g_newest; // g_making: one network is built at a time
void Say(std::string s) { std::lock_guard l(g_say); g_status = std::move(s); }
bool Open()
{
    if (g_api.create) return true;
    if (!g_broken.empty()) return false;
    void* so = dlopen(g_host.library.c_str(), RTLD_NOW | RTLD_LOCAL); // kept for the process's life
    if (!so) { const char* e = dlerror(); g_broken = e ? e : "it could not be loaded"; }
    else
    {
        Api a; a.create = (decltype(a.create)) dlsym(so, "pengvin_dlssnr_create_v2"); a.record = (decltype(a.record)) dlsym(so, "pengvin_dlssnr_record_v3"); a.destroy = (decltype(a.destroy)) dlsym(so, "pengvin_dlssnr_destroy_v1");
        if (a.create && a.record && a.destroy) { g_api = a; return true; }
        g_broken = "it is an older build: install Neural rendering again in PengVIn's launcher";
    }
    LOG_ERROR("neural provider: DLSSNR-AMD ({}): {}", g_host.library, g_broken); Say("DLSSNR-AMD: " + g_broken); return false;
}
}

struct F5Amd::Net
{
    enum State { Building, Ready, Failed };
    uint32_t w = 0, h = 0; int network = -1, layers = 0; void* runtime = nullptr; std::atomic<int> state { Building }; std::thread worker; bool fresh = true, estimated = false; Controls last {}; unsigned age = 0;
    ~Net() { if (worker.joinable()) worker.join(); if (runtime) g_api.destroy(runtime); }
};
namespace { auto& g_dropped = *new std::vector<std::unique_ptr<F5Amd::Net>>; } // never destroyed at exit: the device is gone by then

bool F5Amd::On() { return g_on; }
std::string F5Amd::Status() { std::lock_guard l(g_say); return g_status; }

F5Amd::Net* F5Amd::Make(uint32_t w, uint32_t h, bool large)
{
    if (!g_host.at.device || !Open()) return nullptr;
    auto n = std::make_unique<Net>(); n->w = w; n->h = h; const int want = large ? 0 : 1, other = 1 - want;
    n->network = g_host.at.network[want]; n->layers = g_host.at.layers[want];
    if (n->network < 0 && g_host.at.network[other] >= 0) { n->network = g_host.at.network[other]; n->layers = g_host.at.layers[other]; LOG_WARN("neural provider: Preset {} is not installed with DLSSNR-AMD; the other one runs", large ? "A" : "B"); }
    if (n->network < 0) { Say("DLSSNR-AMD has no model installed."); LOG_ERROR("neural provider: DLSSNR-AMD has no model"); return nullptr; }
    Say("Building the network for this card. The first time takes a while; the picture stays as it is until then.");
    LOG_INFO("neural provider: DLSSNR-AMD network {} (layers {}) for {}x{} is being built", n->network, n->layers, w, h);
    n->worker = std::thread([n = n.get(), host = g_host.at, root = g_host.root, mine = ++g_newest]
    {
        std::lock_guard one(g_making); auto Say = [mine](std::string s) { if (mine == g_newest) ::Say(std::move(s)); };
        char why[512] = "";
        n->runtime = g_api.create(host.instance, host.gpu, host.device, host.queue, host.family, host.queueContext, host.lock, host.unlock, root.c_str(), n->w, n->h, VK_FORMAT_R16G16B16A16_SFLOAT, n->network, n->layers, why, sizeof why);
        if (n->runtime) { LOG_INFO("neural provider: DLSSNR-AMD is ready, {}x{}", n->w, n->h); Say({}); }
        else { LOG_ERROR("neural provider: DLSSNR-AMD could not be built for {}x{}: {}", n->w, n->h, why); Say(std::string("DLSSNR-AMD: ") + why); }
        n->state.store(n->runtime ? Net::Ready : Net::Failed, std::memory_order_release);
    });
    return n.release();
}

int F5Amd::Record(Net* n, VkCommandBuffer cmd, Picture in, Picture out, const Vectors& v, bool reset, const Tuning& t)
{
    const int state = n->state.load(std::memory_order_acquire); if (state == Net::Failed) return -1;
    auto turn = [&](VkImage image, VkImageLayout from, VkImageLayout to)
    {
        if (from == to) return;
        VkImageMemoryBarrier b { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, nullptr, VK_ACCESS_MEMORY_WRITE_BIT, VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT, from, to, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, image, { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr, 0, nullptr, 1, &b);
    };
    const auto src = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, dst = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, home = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR; // the adapter takes and leaves its picture as a swapchain's
    turn(in.image, in.layout, src); turn(out.image, VK_IMAGE_LAYOUT_UNDEFINED, dst);
    const VkImageSubresourceLayers one { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }; const VkImageCopy whole { one, {}, one, {}, { n->w, n->h, 1 } };
    vkCmdCopyImage(cmd, in.image, src, out.image, dst, 1, &whole); turn(in.image, src, in.layout);
    if (state != Net::Ready) { turn(out.image, dst, out.layout); return 0; }
    auto within = [](float x, float hi) { return std::isfinite(x) ? std::clamp(x, 0.f, hi) : 1.f; }; // outside of these the adapter refuses the frame
    Controls c {}; c.style = (uint32_t) std::clamp(t.style, 0, 2); c.intensity = within(t.intensity, 2); c.tone = within(t.tone, 2); c.structure = within(t.structure, 2); c.skinLinked = t.skin < 0; c.skin = c.skinLinked ? 1.f : within(t.skin, 2);
    c.history = 1; c.mask = t.mask; c.preHistory = c.grade = c.gradeFast = c.historyF16 = true;
    const Motion m { v.image, v.format, v.width, v.height, { v.scale[0], v.scale[1] } };
    const bool given = v.image != VK_NULL_HANDLE, again = reset || n->fresh || memcmp(&c, &n->last, sizeof c) || (!given && !n->estimated); // as PengVIn's own caller (Runtime::record)
    turn(out.image, dst, home); if (given) turn(v.image, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_GENERAL);
    char why[512] = ""; const int rc = g_api.record(n->runtime, cmd, out.image, VK_FORMAT_R16G16B16A16_SFLOAT, n->w, n->h, again, &c, given ? &m : nullptr, why, sizeof why);
    if (given) turn(v.image, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    turn(out.image, home, out.layout);
    if (rc < 0) { LOG_ERROR("neural provider: DLSSNR-AMD: {}", why); Say(std::string("DLSSNR-AMD: ") + why); return -1; }
    if (rc) { n->fresh = false; n->last = c; n->estimated = !given; }
    return rc ? 1 : 0;
}

void F5Amd::Drop(Net* n) { if (n) g_dropped.emplace_back(n); }
void F5Amd::Tick(bool now)
{
    std::erase_if(g_dropped, [&](auto& n) { return now || (++n->age > 32 && n->state.load(std::memory_order_acquire) != Net::Building); });
    if (now) g_host.at.device = VK_NULL_HANDLE;
}

extern "C" __attribute__((visibility("default"))) void pengvin_f5_amd_v1(const F5AmdHost* h)
{
    static_assert(sizeof(F5AmdHost) == 96 && offsetof(F5AmdHost, network) == 80);
    if (!h || h->size != sizeof(F5AmdHost)) return;
    g_host.library = h->library ? h->library : ""; g_host.root = h->root ? h->root : ""; g_host.at = *h; g_host.at.library = g_host.at.root = nullptr; g_on = true;
}
