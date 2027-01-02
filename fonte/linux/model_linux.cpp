// The neural provider behind the original executor (dlssnr/DlssNrFeature_Vk.cpp): what the forwarder and the model DLL
// are on Windows. SPDX-License-Identifier: GPL-3.0-only
#include "pch.h"
#include <Logger.h>
#include <Util.h>
#include <nvsdk_ngx_vk.h>
#include "f5_host.h"
#include "f5_model.h"
#include "f5_amd.h"
#include "meter.h"
#include "model/nvk_model.hpp"
#include <atomic>

namespace
{
VkPhysicalDevice g_gpu; VkDevice g_device; F5Host::TitleMotion g_title; std::filesystem::path g_root;
std::atomic<unsigned long long> g_evaluated, g_answers, g_resets; std::atomic<unsigned> g_features; unsigned long long g_frame;
struct Feature { Backend net; Backend::Tuning tuning; F5Amd::Net* amd = nullptr; unsigned w = 0, h = 0; bool large = false; /* as asked for */ std::string set; ~Feature() { F5Amd::Drop(amd, true); } };
struct Kept { std::unique_ptr<Feature> f; }; std::vector<Kept> g_kept; unsigned g_keep; bool g_took; // the oldest first
std::string g_set[2], g_log; int g_got[2]; // the weights sets of Preset A and B (UTF-8 folders), and what became of them
void Trim(size_t most) { while (g_kept.size() > most) g_kept.erase(g_kept.begin()); }
const auto& InfoOf(void* r) { return static_cast<NVSDK_NGX_Resource_VK*>(r)->Resource.ImageViewInfo; }
}

std::filesystem::path F5Host::ModelRoot() { if (const char* e = getenv("F5_MODEL"); e && *e == '/') return e; return g_root.empty() ? Util::DllPath().parent_path() / "neural" : g_root; }
void F5Host::SetModelRoot(const std::filesystem::path& p) { g_root = p; }
bool F5Host::Called() { return !g_root.empty(); }
void F5Host::SetTitleMotion(const TitleMotion& m) { g_title = m; }
F5Host::ModelCounters F5Host::Counters() { return { g_evaluated, g_answers, g_resets, g_features }; }
void F5Host::KeepNetworks(unsigned most) { static const char* test = getenv("F5_KEEP"); g_keep = test ? unsigned(atoi(test)) : most; Trim(g_keep); }
void F5Host::DropKept() { if (!getenv("F5_KEEP")) Trim(0); }
bool F5Host::TookKept() { return g_took; }
std::string F5Host::NetworkParts() { return Backend::parts.line(); }

F5Host::Ground F5Host::GroundOf(void* feature)
{
    auto* f = static_cast<Feature*>(feature); if (!f || f->amd) return {};
    Ground g; VkDeviceMemory m = f->net.loose(g.from, g.near, g.end, g.type); g.memory = m; return m ? g : Ground {};
}
void F5Host::RestMemory(void* device, bool now)
{
    Trim(now ? 0 : g_keep);
    if (F5Amd::On()) F5Amd::Tick(now);
    if (now) {
        if (F5Amd::On()) AmdPipelines::drop((VkDevice) device);
        Backend::parts.drop();
    }
    if (F5Memory::Lists() && F5Memory::quiet == 60) F5Memory::List();
    // While F5 runs, what a change of size, passes or Preset left over is of use only to a quick change back. Off, all of it waits longer for F5's return;
    // so does AMD's, whose next network is built for seconds beside the frames.
    const bool amd = F5Amd::On(), runs = !amd && g_features;
    if (!now && ++F5Memory::quiet < (runs ? 150 : 600)) return;
    if (!g_features) Trim(0);
    F5Memory::quiet = 0; if (!amd) Backend::forget(runs && !now);
    F5Memory::Purge((VkDevice) device);
    if (F5Memory::Lists() && !now) F5Memory::List();
}

extern "C"
{
// Four bits, one per entry point, as the forwarder answers; here: every file the provider reads
int dlssnr_vk_probe(const wchar_t* model)
{
    if (F5Amd::On()) return 15;
    const auto root = std::filesystem::path(model).parent_path(); std::error_code ec; int bits = 15, bit = 0; /* the executor asks for four parts */
    for (const char* f : { "data", "plan", "g.cubin", "g89.cubin", "frame.spv" }) { if (!std::filesystem::exists(root / f, ec)) { bits &= ~(1 << std::min(bit, 3)); LOG_ERROR("neural provider: {} is missing", (root / f).string()); } ++bit; }
    return bits;
}
int dlssnr_vk_init(const wchar_t*, const wchar_t*, void*, void* gpu, void* device, int)
{
    g_gpu = (VkPhysicalDevice) gpu; g_device = (VkDevice) device;
    if (F5Amd::On()) return 1;
    return vkGetDeviceProcAddr(g_device, "vkCreateCuModuleNVX") && vkGetDeviceProcAddr(g_device, "vkCmdCuLaunchKernelNVX") ? 1 : 0;
}
void* dlssnr_vk_create(void*, void*, unsigned int w, unsigned int h, int preset, float, int, float, float, float, int, int)
{
    if (!w || !h || w > 5120 || h > 2880) { LOG_ERROR("neural provider: {}x{} is out of its range", w, h); return nullptr; }
    g_took = false; const bool isB = preset != 1; const std::string set = g_set[isB];
    for (auto k = g_kept.begin(); k != g_kept.end(); ++k)
        if (k->f->w == w && k->f->h == h && k->f->large == (preset == 1) && k->f->set == set) { auto* f = k->f.release(); g_kept.erase(k); g_took = true; ++g_features; return f; }
    if (std::ranges::all_of(g_kept, [&](auto& k) { return uint64_t(k.f->w) * k.f->h < uint64_t(w) * h; })) Trim(0); // a larger one than any: their memory is worth more to it
    Trim(g_keep);
    if (F5Amd::On())
    {
        if (!set.empty()) { g_got[isB] = 2; g_log += "weights sets are not for the AMD network; the stock weights run\n"; }
        auto f = std::make_unique<Feature>(); f->w = w; f->h = h; f->large = preset == 1; f->set = set; f->amd = F5Amd::Make(w, h, preset == 1); if (!f->amd) return nullptr;
        ++g_features; return f.release();
    }
    // As the library: 1 is Preset A, the older and larger network; 2 is Preset B, the newer one, which Default means in version 310.9
    std::unique_ptr<Feature> f; int rc = 8;
    for (bool large = preset == 1; rc == 8; large = false)
    {
        f = std::make_unique<Feature>(); f->w = w; f->h = h; f->large = preset == 1; f->net.gpu = g_gpu; f->net.d = g_device; f->net.sceneW = w; f->net.sceneH = h; f->net.scale = 1; f->net.large = large; f->set = set; if (large == (preset == 1)) f->net.set_ = set;
        rc = f->net.init(F5Host::ModelRoot());
        if (rc == 8) { if (!large) break; LOG_ERROR("neural provider: Preset A's network (data-a, plan-a) is not here or not of this build; Preset B runs instead. Run install.sh with your nvngx_dlssnr.dll to make it"); }
    }
    if (rc) { LOG_ERROR("neural provider: the network could not be built ({})", rc); return nullptr; }
    if (!set.empty())
    {
        g_got[isB] = f->net.got(); const auto name = std::filesystem::path(set).filename().string(); g_log += std::string(isB ? "Model B" : "Model A") + " weights: " + (g_got[isB] == 1 ? "served from " + name : "stock, the set " + name + " could not be used (" + std::to_string(g_got[isB]) + ")") + "\n";
    }
    ++g_features; return f.release();
}
int dlssnr_vk_evaluate_v2(void* cmd, void* feature, void* params, void* colour, void* depth, void* motion, void* output, unsigned int w, unsigned int h, unsigned int dw, unsigned int dh, unsigned int mw, unsigned int mh, unsigned int dx, unsigned int dy, unsigned int mx, unsigned int my, int depthInverted, int reset, float intensity, int style, float structure, float tone, float skin, int autoMask, float mvX, float mvY)
{
    auto* f = static_cast<Feature*>(feature); if (!f || !cmd || !colour || !output) return 0;
    if (auto* p = static_cast<NVSDK_NGX_Parameter*>(params)) { p->Set("DLSSNR.MVecScaleX", mvX); p->Set("DLSSNR.MVecScaleY", mvY); }
    const auto &in = InfoOf(colour), &out = InfoOf(output); Backend* const own = f->amd ? F5Amd::Own(f->amd, F5Host::restBottom) : nullptr; auto& net = own ? *own : f->net; const bool adapter = f->amd && !own; if (adapter) { net.sceneW = f->w; net.sceneH = f->h; }
    if (w != net.sceneW || h != net.sceneH || in.Format != VK_FORMAT_R16G16B16A16_SFLOAT || out.Format != in.Format) return 0; const auto inLayout = in.Image == out.Image ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL; // a later pass works in place
    net.mv = {}; net.depth = {};
    if (f->amd)
    {
        // Title views are supplied by the sampled-image contract of the PengVIn bridge. The executor's
        // matching and composed guides are sampled images too. Keep raw copies for incompatible views.
        static unsigned pass = 0;
        if (F5Host::skin.first) { ++g_frame; pass = 0; }
        net.pass = ++pass;
        net.frame = g_frame;
        net.motionView = net.depthView = VK_NULL_HANDLE;
    }
    auto sampled = [](const auto& v, VkImageAspectFlags aspect, unsigned x, unsigned y, unsigned width, unsigned height)
    {
        const auto& r = v.SubresourceRange;
        return v.Image && v.ImageView && r.aspectMask == aspect && r.baseMipLevel == 0 && r.levelCount == 1 &&
               r.baseArrayLayer == 0 && r.layerCount == 1 && x <= v.Width && width <= v.Width - x &&
               y <= v.Height && height <= v.Height - y;
    };
    if (depth && dw && dh)
    {
        const auto& v = InfoOf(depth); const uint64_t words = uint64_t(dw) * dh;
        if ((v.Format == VK_FORMAT_D32_SFLOAT || v.Format == VK_FORMAT_D32_SFLOAT_S8_UINT || v.Format == VK_FORMAT_R32_SFLOAT) && words <= net.depthMost) net.depth = { v.Image, v.Format, dw, dh, dx, dy, depthInverted != 0 };
        if (own && net.depth.image && sampled(v, v.Format == VK_FORMAT_R32_SFLOAT ? VK_IMAGE_ASPECT_COLOR_BIT : VK_IMAGE_ASPECT_DEPTH_BIT, dx, dy, dw, dh))
            net.depthView = v.ImageView;
    }
    if (motion && mw && mh)
    {
        const auto& v = InfoOf(motion); const bool title = v.Image == g_title.image, own = Backend::wide(v.Format) != 0;
        const uint64_t words = uint64_t(mw) * mh * std::max(1, Backend::wide(v.Format));
        if ((own || v.Format == VK_FORMAT_R16G16_SFLOAT) && (adapter || words <= net.guideMost))
        {
            net.mv = { v.Image, v.Format, mw, mh, mx, my, { mvX / mw, mvY / mh } };
            if (f->amd && !adapter && sampled(v, VK_IMAGE_ASPECT_COLOR_BIT, mx, my, mw, mh))
                net.motionView = v.ImageView;
            // Composed vectors at the title's size are in the title's own units too
            if (title || (g_title.image && !own)) { net.mv.scale[0] = g_title.scale[0]; net.mv.scale[1] = g_title.scale[1]; }
        }
    }
    if (adapter)
    {
        F5Amd::Vectors v; const auto& m = net.mv; // the adapter reads the whole image
        if (m.image && !mx && !my && InfoOf(motion).Width == mw && InfoOf(motion).Height == mh) v = { m.image, m.format, mw, mh, { m.scale[0], m.scale[1] } };
        ++g_evaluated; if (reset) ++g_resets; F5Meter::Stamp((VkCommandBuffer) cmd, F5Meter::NetworkFrom);
        const int rc = F5Amd::Record(f->amd, (VkCommandBuffer) cmd, { in.Image, inLayout }, { out.Image, VK_IMAGE_LAYOUT_GENERAL }, v, reset != 0, { intensity, structure, tone, skin, style, autoMask != 0 }, net.frame, net.pass);
        if (F5Host::skin.last) F5Meter::Stamp((VkCommandBuffer) cmd, F5Meter::NetworkTo); g_answers += rc == 1; return rc >= 0;
    }
    net.rests = F5Host::restBottom; if (!f->amd && F5Host::skin.first) ++g_frame; net.frame = g_frame;
    net.told = Config::Instance()->DlssNrMemory.value_or_default();
    { const auto& k = F5Host::skin; net.skin = { k.on, k.show, k.first, k.last, k.memory, k.detail, k.colour, k.restDetail, k.restColour, k.texture, k.calm, k.soft, k.softRadius, k.softDetail, k.softRed, k.region, k.toneSkin, k.structureSkin }; }
    const auto before = net.completed; if (reset || !net.serial) ++g_resets; F5Meter::Stamp((VkCommandBuffer) cmd, F5Meter::NetworkFrom);
    const int rc = net.record((VkCommandBuffer) cmd, { in.Image, inLayout, in.ImageView }, { out.Image, VK_IMAGE_LAYOUT_GENERAL, out.ImageView }, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, reset != 0, { intensity, structure, tone, skin, style, autoMask != 0 });
    if (F5Host::skin.last) F5Meter::Stamp((VkCommandBuffer) cmd, F5Meter::NetworkTo);
    ++g_evaluated; g_answers += net.completed - before; if (rc) LOG_ERROR("neural provider: recording failed ({})", rc); return rc == 0;
}
void dlssnr_vk_release(void* feature) 
{
    if (!feature) return;
    auto f = std::unique_ptr<Feature>(static_cast<Feature*>(feature)); --g_features;
    if (g_keep) { g_kept.push_back({ std::move(f) }); } // the executor has drained the card. One too many for now: the one it asks for next may be the oldest
}
int dlssnr_vk_shutdown(void*) { Trim(0); g_device = VK_NULL_HANDLE; return 1; }
void dlssnr_weights_select2(const wchar_t* a, const wchar_t* b)
{
    for (int i = 0; i < 2; ++i) { auto s = std::filesystem::path(i ? b : a).string(); if (s != g_set[i]) { g_set[i] = std::move(s); g_got[i] = 0; } }
}
int dlssnr_weights_outcome(int modelB) { return g_got[modelB != 0]; }
int dlssnr_weights_take_log(char* to, int size) { const int n = std::min<int>(g_log.size(), size - 1); memcpy(to, g_log.data(), n); to[n] = 0; g_log.clear(); return n; }
void dlssnr_vk_forget() { for (auto& k : g_kept) k.f.release(); g_kept.clear(); /* after a shutdown there are none; else the device is dead, and what was made on it is not touched */ g_device = VK_NULL_HANDLE; }
}
