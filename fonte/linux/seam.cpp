// The host's upscaler call turned into the parameter block the original executor reads, then its own two entry points.
#include "pch.h"
#include <Config.h>
#include <Logger.h>
#include <State.h>
#include <NVNGX_Parameter.h>
#include <upscalers/IFeature.h>
#include <shaders/rcas/RCAS_Vk.h>
#include <shaders/fakehdr/FakeHdr_Vk.h>
#include <shaders/f5lut/F5Lut_Vk.h>
#include <shaders/magnifier/Magnifier_Vk.h>
#include <dlssnr/DlssNr_LutChain.h>
#include <algorithm>
#include <atomic>
#include <misc/DeferredRelease.h>
#include <dlssnr/DlssNrFeature_Vk.h>
#include <dlssnr/DlssNr_VkExtensions.h>
#include "f5_amd.h"
#include "f5_host.h"
#include "f5_model.h"
#include "f5_report.h"
#include "f5_seam.h"
#include "meter.h"
#include "probe.h"
#include "steady.h"

namespace
{
NVSDK_NGX_Resource_VK Wrap(const F5Image& i, bool rw)
{
    NVSDK_NGX_Resource_VK r {}; r.Type = NVSDK_NGX_RESOURCE_VK_TYPE_VK_IMAGEVIEW; r.ReadWrite = rw; auto& v = r.Resource.ImageViewInfo;
    v.ImageView = i.view; v.Image = i.image; v.SubresourceRange = { i.aspect, 0, 1, 0, 1 }; v.Format = i.format; v.Width = i.width; v.Height = i.height; return r;
}
std::timed_mutex g_lock; VkDevice g_seen;
// The host's own DLSS as the menu's running upscaler: read only, F5 neither makes nor replaces it.
struct HostFeature final : IFeature
{
    uint32_t kind; HostFeature(NVSDK_NGX_Parameter* p, uint32_t k) : IFeature(GetNextHandleId(), p), kind(k) { SetCustomName(k == 2 ? "PengVIn upscaler" : k ? "PengVIn DLSS RR" : "PengVIn DLSS"); } // F5Seam::reconstruction
    bool IsWithDx12() override { return false; }
    feature_version Version() override { return {}; } // the host does not say
    Upscaler GetUpscalerType() const override { return kind == 2 ? Upscaler::FFX : kind ? Upscaler::DLSSD : Upscaler::DLSS; }
    API Api() const override { return API::Vulkan; }
    bool AutoExposure() override { return true; } // the host always makes its DLSS so (pengvin-gpu, external/dlss/ngx.rs, flags)
    void Sharpened(float v) { _sharpness = v; } // what the menu shows as the current one
    void Follow(NVSDK_NGX_Parameter* p, const F5Seam& s)
    {
        if (!IsInited() || _targetWidth != s.output[0] || _targetHeight != s.output[1]) { SetInitParameters(p); SetInit(true); _moduleLoaded = true; }
        _renderWidth = s.render[0]; _renderHeight = s.render[1]; _targetWidth = _displayWidth = s.output[0]; _targetHeight = _displayHeight = s.output[1];
        _hasColor = _hasDepth = _hasMV = _hasOutput = true; CountFrame();
    }
};
// Image > Sharpness. On Windows OptiScaler's own upscaler runs it; here the upscaler is the host's, so it runs on the picture after it, and after
// the network. The host does not take a sharpness either, so "Override" alone turns it on too, with the value of the slider.
std::unique_ptr<RCAS_Vk> g_sharpen;
bool Sharpen(const F5Seam& s, HostFeature* feature)
{
    auto& c = *Config::Instance(); const float strength = c.RcasEnabled.value_or_default() || c.OverrideSharpness.value_or_default() ? c.Sharpness.value_or_default() : 0.f;
    if (feature) feature->Sharpened(strength);
    if (!feature || (strength <= 0 && !c.MotionSharpnessEnabled.value_or_default())) return false;
    if (strength <= 0 && !c.RcasEnabled.value_or_default()) return false;
    if (!g_sharpen) g_sharpen = std::make_unique<RCAS_Vk>("RCAS", s.device, s.gpu);
    if (!g_sharpen->CanRender() || !g_sharpen->CreateImageResource(s.device, s.gpu, s.colour.width, s.colour.height, s.colour.format, VK_IMAGE_USAGE_TRANSFER_DST_BIT)) return false;
    const VkImageSubresourceRange all { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
    auto turn = [&](VkImage i, VkImageLayout from, VkImageLayout to)
    {
        VkImageMemoryBarrier b { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, nullptr, VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT, VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT, from, to, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, i, all };
        vkCmdPipelineBarrier(s.cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr, 0, nullptr, 1, &b);
    };
    const VkImage copy = g_sharpen->GetImage(); VkImageCopy whole { { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, {}, { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, {}, { s.colour.width, s.colour.height, 1 } };
    turn(s.colour.image, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL); turn(copy, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    vkCmdCopyImage(s.cmd, s.colour.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, copy, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &whole);
    turn(s.colour.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_GENERAL); turn(copy, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    RcasConstants k {}; k.Sharpness = strength; k.MvScaleX = s.motionScale[0]; k.MvScaleY = s.motionScale[1]; k.DepthIsReversed = s.createFlags & 8; k.IsHdr = s.createFlags & 1;
    k.CameraNear = c.FsrCameraNear.value_or_default(); k.CameraFar = c.FsrCameraFar.value_or_default();
    auto info = [&](const F5Image& i) { return VkImageInfo { i.view, i.image, { i.aspect, 0, 1, 0, 1 }, i.format, i.width, i.height }; };
    VkImageInfo out = info(s.colour), in = out, motion = info(s.motion), depth = info(s.depth); in.Image = copy; in.ImageView = g_sharpen->GetImageView();
    const bool did = g_sharpen->Dispatch(s.device, s.cmd, k, in, motion, out, &depth);
    turn(s.colour.image, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL); static bool said = false; if (did && !said) { said = true; LOG_INFO("sharpness {:.2f} runs on the host's picture, {}x{}", strength, s.colour.width, s.colour.height); }
    return did;
}
// Fake HDR, the LUT stack while the network is off (it grades with it otherwise), the magnifier: what OptiScaler's own Vulkan upscaler runs after
// the sharpening, in its order (IFeature_Vk::Evaluate). Each reads a copy and writes the host's picture.
std::unique_ptr<FakeHdr_Vk> g_hdr; std::unique_ptr<F5Lut_Vk> g_lut; std::unique_ptr<Magnifier_Vk> g_magnifier; std::atomic<bool> g_lutWanted;
void DropEffects() { g_sharpen.reset(); g_hdr.reset(); g_lut.reset(); g_magnifier.reset(); }
bool Effects(const F5Seam& s)
{
    auto& c = *Config::Instance(); const bool linear = s.createFlags & 1, hdr = c.FakeHdrEnabled.value_or_default(); bool did = false;
    constexpr auto general = VK_IMAGE_LAYOUT_GENERAL, read = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL; constexpr VkImageUsageFlags usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    const VkImageSubresourceRange all { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 }; const VkImageInfo out { s.colour.view, s.colour.image, all, s.colour.format, s.colour.width, s.colour.height };
    auto turn = [&](VkImage i, VkImageLayout from, VkImageLayout to)
    {
        const VkImageMemoryBarrier b { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, nullptr, VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT, VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT, from, to, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, i, all };
        vkCmdPipelineBarrier(s.cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr, 0, nullptr, 1, &b);
    };
    auto copied = [&](VkImage to) { const VkImageCopy whole { { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, {}, { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, {}, { out.Width, out.Height, 1 } }; turn(out.Image, general, general); turn(to, VK_IMAGE_LAYOUT_UNDEFINED, general); vkCmdCopyImage(s.cmd, out.Image, general, to, general, 1, &whole); };
    auto run = [&](auto& pass, auto&& dispatch)
    {
        if (!pass->CanRender() || !pass->CreateImageResource(s.device, s.gpu, out.Width, out.Height, out.Format, usage)) return;
        copied(pass->GetImage()); turn(pass->GetImage(), general, read); VkImageInfo in = out; in.Image = pass->GetImage(); in.ImageView = pass->GetImageView();
        if (dispatch(in)) { did = true; turn(out.Image, general, general); }
    };
    if (hdr)
    {
        if (!g_hdr) g_hdr = std::make_unique<FakeHdr_Vk>("FakeHDR", s.device, s.gpu);
        auto look = ClampFakeHdrSettings(c.FakeHdrPower.value_or_default(), c.FakeHdrRadius1.value_or_default(), c.FakeHdrRadius2.value_or_default()); look.LinearInput = linear;
        if (g_hdr->OutputSupported(out.Format)) run(g_hdr, [&](const VkImageInfo& in) { return g_hdr->Dispatch(s.cmd, in, out, look); });
    }
    if (g_lutWanted && !g_lut) g_lut = std::make_unique<F5Lut_Vk>("F5LUT", s.device, s.gpu);
    if (g_lut && g_lut->ShouldRun(linear))
        if (const VkImageInfo in = g_lut->Setup(s.cmd, out, usage); in.Image) { copied(in.Image); turn(in.Image, general, general); g_lut->Dispatch(s.cmd, in, out, linear, VK_NULL_HANDLE, 1.f); turn(out.Image, general, general); did = true; }
    if (c.MagnifierEnabled.value_or_default())
    {
        if (!g_magnifier) g_magnifier = std::make_unique<Magnifier_Vk>("Magnifier", s.device, s.gpu);
        if (g_magnifier->ShouldRun()) run(g_magnifier, [&](const VkImageInfo& in) { return g_magnifier->Dispatch(s.cmd, in, out); });
    }
    return did;
}
// The same numbers as in the host's vk/f5.rs
static_assert(sizeof(F5Image) == 32 && sizeof(F5Seam) == 464 && offsetof(F5Seam, colour) == 40 && offsetof(F5Seam, render) == 136 && offsetof(F5Seam, createFlags) == 176 && offsetof(F5Seam, vendorId) == 448);
}

std::timed_mutex& F5Host::Lock() { return g_lock; }
// Compare, a debug view and a held frame show the picture as the network left it.
static float Steadiness(Config& c) { return c.DlssNrCompare.value_or_default() || c.DlssNrDebugView.value_or_default() || c.DlssNrHoldFrame.value_or_default() ? 0.f : c.DlssNrStability.value_or_default(); }
extern "C" __attribute__((visibility("default"))) int pengvin_f5_upscale_v1(const F5Seam* s, F5Image* replaced)
{
    if (!s || s->size != sizeof(F5Seam)) return 0;
    try
    {
        const long long came = F5Meter::Clock(); std::lock_guard guard(g_lock); F5Meter::Call meter(s->before, came); auto& state = State::Instance(); auto* cfg = Config::Instance();
        static NVNGX_Parameters* params = new NVNGX_Parameters(API::Vulkan, false);
        if (g_seen != s->device)
        {
            g_seen = s->device; DlssNr::VkExt::NoteDevice(s->device, s->writesWithoutFormat != 0); state.VulkanInstance = s->instance;
            { VkPhysicalDeviceDriverProperties d { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES }; VkPhysicalDeviceProperties2 p { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &d }; vkGetPhysicalDeviceProperties2(s->gpu, &p); F5Report::Driver(std::format("{} {}", d.driverName, d.driverInfo)); }
            F5Host::SetGpu({ s->vendorId, s->deviceId, (size_t) s->vram, s->gpuName });
            DropEffects(); F5Steady::Drop(); F5Probe::Drop(); F5Meter::Drop(); LOG_INFO("host upscaler: {}x{} -> {}x{}, colour format {}, motion format {}, create flags {:#x}", s->render[0], s->render[1], s->output[0], s->output[1], (int) s->colour.format, (int) s->motion.format, s->createFlags);
        }
        F5Host::RestMemory(s->device, false); DeferredRelease::Collect();
        const bool on = cfg->DlssNrEnabled.value_or_default();
        // A picture of the title's own, once: at the first of its upscaler's two calls. One that is presented again or generated has none. A title without
        // an upscaler is seen at the present alone.
        if (on)
        {
            static bool counted = false; static long long upscaled = -4000000000; bool own = false;
            if (s->before == 2) own = came - upscaled > 1000000000 && (s->motionScale[0] || s->motionScale[1]);
            else { own = s->before == 1 || !counted; counted = s->before == 1; upscaled = came; }
            if (own) DlssNr::PaceFrameVk();
        }
        // A title that upscales pictures of different sizes in turn would have everything built anew for each of them.
        static uint32_t size[2] {}, moves = 0, calls = 0, wait = 0; if (size[0] != s->output[0] || size[1] != s->output[1]) { size[0] = s->output[0]; size[1] = s->output[1]; ++moves; }
        if (++calls >= 60) { if (moves > 8) { static bool told = false; if (!told) { told = true; LOG_WARN("the title upscales pictures of different sizes in turn; F5 stands aside while it does"); } wait = 120; } calls = moves = 0; }
        if (wait) { --wait; return 0; }
        const bool ahead = s->before == 1; auto colour = Wrap(s->colour, !ahead), depth = Wrap(s->depth, false), motion = Wrap(s->motion, false);
        params->Set(NVSDK_NGX_Parameter_Color, (void*) (ahead ? &colour : nullptr)); params->Set(NVSDK_NGX_Parameter_Output, (void*) (ahead ? nullptr : &colour));
        params->Set(NVSDK_NGX_Parameter_Depth, (void*) &depth); params->Set(NVSDK_NGX_Parameter_MotionVectors, (void*) &motion);
        params->Set(NVSDK_NGX_Parameter_DLSS_Render_Subrect_Dimensions_Width, s->render[0]); params->Set(NVSDK_NGX_Parameter_DLSS_Render_Subrect_Dimensions_Height, s->render[1]);
        params->Set(NVSDK_NGX_Parameter_Width, s->render[0]); params->Set(NVSDK_NGX_Parameter_Height, s->render[1]); params->Set(NVSDK_NGX_Parameter_OutWidth, s->output[0]); params->Set(NVSDK_NGX_Parameter_OutHeight, s->output[1]);
        params->Set(NVSDK_NGX_Parameter_MV_Scale_X, s->motionScale[0]); params->Set(NVSDK_NGX_Parameter_MV_Scale_Y, s->motionScale[1]); params->Set(NVSDK_NGX_Parameter_Jitter_Offset_X, s->jitter[0]); params->Set(NVSDK_NGX_Parameter_Jitter_Offset_Y, s->jitter[1]);
        params->Set(NVSDK_NGX_Parameter_DLSS_Pre_Exposure, s->preExposure); params->Set(NVSDK_NGX_Parameter_FrameTimeDeltaInMsec, s->frameMs);
        params->Set(NVSDK_NGX_Parameter_DLSS_Feature_Create_Flags, s->createFlags); params->Set(NVSDK_NGX_Parameter_Reset, s->reset);
        F5Host::SetTitleMotion({ s->motion.image, { s->motionScale[0] / s->render[0], s->motionScale[1] / s->render[1] } });
        static uint32_t kind = F5Amd::On() ? 2 : 0; if (s->before != 2) kind = std::min(s->reconstruction, 2u); // the present does not know which upscaler made its picture
        const bool rr = kind == 1;
        // One of each for the process: the menu's thread keeps the pointer.
        static HostFeature* features[3] {}; auto*& feature = features[kind]; if (!feature) feature = new HostFeature(params, kind);
        if (!s->before || (kind == 2 && (s->before == 2 || !on))) { feature->Follow(params, *s); state.currentFeature = feature; state.nvngxExists = true; }
        { const auto entries = DlssNr::PostLutEntries(*cfg); g_lutWanted = std::ranges::any_of(entries, [](auto& e) { return !e.path.empty(); }); }
        static bool ranBefore = false; F5Probe::Next(*s);
        if (s->before == 2) { ranBefore = false; ++F5Meter::finished; F5Meter::blind += !s->motionScale[0] && !s->motionScale[1]; F5Meter::Open(s->gpu, s->device, s->cmd); const int changed = DlssNr::EvaluateFinishedVk(s->cmd, params, s->instance, s->gpu, s->device, rr); F5Meter::Stamp(s->cmd, F5Meter::Resolved); const bool calm = F5Steady::Run(*s, changed ? Steadiness(*cfg) : 0.f, 1, DlssNr::SuperiorDetailRanVk(), DlssNr::CutRanVk()); const bool sharp = Sharpen(*s, feature), look = Effects(*s); F5Meter::Stamp(s->cmd, F5Meter::End); return sharp || look || changed || calm; }
        if (cfg->DlssNrEnabled.value_or_default() && cfg->DlssNrFinishedPicture.value_or_default()) return 0; // its turn is at the present
        if (s->before)
        {
            if (!on) { ranBefore = false; DlssNr::EvaluateAfterUpscaleVk(s->cmd, params, s->instance, s->gpu, s->device, rr, false); return 0; } // off: touches no picture, lets the network's memory go after a while
            const bool runs = cfg->DlssNrEnabled.value_or_default() && cfg->DlssNrRunBeforeSr.value_or_default(); if (runs) F5Probe::Take(*s, s->colour, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, 0);
            if (runs) F5Meter::Open(s->gpu, s->device, s->cmd); bool handled = false; auto* r = DlssNr::EvaluateBeforeUpscaleVk(s->cmd, params, s->instance, s->gpu, s->device, handled, rr); if (runs) { F5Meter::Stamp(s->cmd, F5Meter::Resolved); F5Meter::Stamp(s->cmd, F5Meter::End); }
            ranBefore = handled; if (!r || !replaced) return 0;
            const auto& v = r->Resource.ImageViewInfo; *replaced = { v.Image, v.ImageView, v.Format, v.SubresourceRange.aspectMask, v.Width, v.Height }; F5Probe::Take(*s, *replaced, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, 1); return 1;
        }
        const bool after = cfg->DlssNrEnabled.value_or_default() && !ranBefore; if (after) F5Probe::Take(*s, s->colour, VK_IMAGE_LAYOUT_GENERAL, 0);
        if (after) F5Meter::Open(s->gpu, s->device, s->cmd);
        DlssNr::EvaluateAfterUpscaleVk(s->cmd, params, s->instance, s->gpu, s->device, rr, ranBefore); ranBefore = false; if (after) F5Meter::Stamp(s->cmd, F5Meter::Resolved); F5Steady::Run(*s, on ? Steadiness(*cfg) : 0.f, DlssNr::HostWhitePointVk(), DlssNr::SuperiorDetailRanVk(), DlssNr::CutRanVk()); Sharpen(*s, feature); Effects(*s); if (after) F5Meter::Stamp(s->cmd, F5Meter::End);
        if (after) F5Probe::Take(*s, s->colour, VK_IMAGE_LAYOUT_GENERAL, 1);
    }
    catch (const std::exception& e) { static bool said = false; if (!said) { said = true; LOG_ERROR("host upscaler: {}", e.what()); } }
    return 0;
}
extern "C" __attribute__((visibility("default"))) void pengvin_f5_device_gone_v1(VkDevice device)
{
    std::lock_guard guard(g_lock); if (device != g_seen) return; DropEffects(); F5Steady::Drop(); F5Probe::Drop(); F5Meter::Drop(); DlssNr::ShutdownVkForDevice(device, "the host is destroying the device"); DeferredRelease::ReleaseOwner((uint64_t) device); F5Host::RestMemory(device, true); DlssNr::VkExt::ForgetDevice(device); g_seen = VK_NULL_HANDLE;
}
extern "C" __attribute__((visibility("default"))) int pengvin_f5_enabled_v1(void)
{
    // Whether F5 has work on the upscaler's own output: the network, or the sharpening without it
    auto& c = *Config::Instance(); const bool on = c.DlssNrEnabled.value_or_default(), rcas = c.RcasEnabled.value_or_default();
    const bool sharp = (rcas || c.OverrideSharpness.value_or_default()) && (c.Sharpness.value_or_default() > 0 || (rcas && c.MotionSharpnessEnabled.value_or_default()));
    return on ? !c.DlssNrFinishedPicture.value_or_default() : sharp || c.FakeHdrEnabled.value_or_default() || c.MagnifierEnabled.value_or_default() || g_lutWanted;
}
extern "C" __attribute__((visibility("default"))) int pengvin_f5_finished_v1(void)
{
    auto& c = *Config::Instance(); return c.DlssNrEnabled.value_or_default() && c.DlssNrFinishedPicture.value_or_default();
}
namespace DlssNr
{
std::string FinishedPictureStatus()
{
    if (FailureReasonVk()[0]) return std::string("Off for this session: ") + FailureReasonVk() + ".";
    if (const std::string amd = F5Amd::On() ? F5Amd::Status() : std::string(); !amd.empty()) return amd;
    if (FinishedRanVk()) return "Running on the finished picture, before frame generation. The game's own interface is left as it is.";
    if (!F5Host::Called()) return F5Host::NotCalled;
    return "Waiting for a picture with the game's depth and motion (needs an upscaler on and an SDR or HDR10 screen).";
}
}
extern "C" __attribute__((visibility("default"))) void pengvin_f5_model_root_v1(const char* folder) { F5Host::SetModelRoot(folder); }
