// The host's upscaler call turned into the parameter block the original executor reads, then its own two entry points.
#include "pch.h"
#include <Config.h>
#include <Logger.h>
#include <State.h>
#include <NVNGX_Parameter.h>
#include <upscalers/IFeature.h>
#include <dlssnr/DlssNrFeature_Vk.h>
#include <dlssnr/DlssNr_VkExtensions.h>
#include "f5_host.h"
#include "f5_model.h"
#include "f5_seam.h"
#include "meter.h"

namespace
{
NVSDK_NGX_Resource_VK Wrap(const F5Image& i, bool rw)
{
    NVSDK_NGX_Resource_VK r {}; r.Type = NVSDK_NGX_RESOURCE_VK_TYPE_VK_IMAGEVIEW; r.ReadWrite = rw; auto& v = r.Resource.ImageViewInfo;
    v.ImageView = i.view; v.Image = i.image; v.SubresourceRange = { i.aspect, 0, 1, 0, 1 }; v.Format = i.format; v.Width = i.width; v.Height = i.height; return r;
}
std::mutex g_lock; VkDevice g_seen;
// The host's own DLSS as the menu's running upscaler: read only, F5 neither makes nor replaces it.
struct HostFeature final : IFeature
{
    bool rr; HostFeature(NVSDK_NGX_Parameter* p, bool r) : IFeature(GetNextHandleId(), p), rr(r) { SetCustomName(r ? "PengVIn DLSS RR" : "PengVIn DLSS"); }
    bool IsWithDx12() override { return false; }
    feature_version Version() override { return {}; } // the host does not say
    Upscaler GetUpscalerType() const override { return rr ? Upscaler::DLSSD : Upscaler::DLSS; }
    API Api() const override { return API::Vulkan; }
    void Follow(NVSDK_NGX_Parameter* p, const F5Seam& s)
    {
        if (!IsInited() || _targetWidth != s.output[0] || _targetHeight != s.output[1]) { SetInitParameters(p); SetInit(true); _moduleLoaded = true; }
        _renderWidth = s.render[0]; _renderHeight = s.render[1]; _targetWidth = _displayWidth = s.output[0]; _targetHeight = _displayHeight = s.output[1];
        _hasColor = _hasDepth = _hasMV = _hasOutput = true; CountFrame();
    }
};
// The same numbers as in the host's vk/f5.rs
static_assert(sizeof(F5Image) == 32 && sizeof(F5Seam) == 464 && offsetof(F5Seam, colour) == 40 && offsetof(F5Seam, render) == 136 && offsetof(F5Seam, createFlags) == 176 && offsetof(F5Seam, vendorId) == 448);
}

extern "C" __attribute__((visibility("default"))) int pengvin_f5_upscale_v1(const F5Seam* s, F5Image* replaced)
{
    if (!s || s->size != sizeof(F5Seam)) return 0;
    try
    {
        std::lock_guard guard(g_lock); F5Meter::Call meter(s->before); auto& state = State::Instance(); auto* cfg = Config::Instance();
        static NVNGX_Parameters* params = new NVNGX_Parameters(API::Vulkan, false);
        if (g_seen != s->device)
        {
            g_seen = s->device; DlssNr::VkExt::NoteDevice(s->device, s->writesWithoutFormat != 0); state.VulkanInstance = s->instance;
            F5Host::SetGpu({ s->vendorId, s->deviceId, (size_t) s->vram, s->gpuName });
            LOG_INFO("host upscaler: {}x{} -> {}x{}, colour format {}, motion format {}, create flags {:#x}", s->render[0], s->render[1], s->output[0], s->output[1], (int) s->colour.format, (int) s->motion.format, s->createFlags);
        }
        F5Host::RestMemory(s->device, false);
        const bool ahead = s->before == 1; auto colour = Wrap(s->colour, !ahead), depth = Wrap(s->depth, false), motion = Wrap(s->motion, false);
        params->Set(NVSDK_NGX_Parameter_Color, (void*) (ahead ? &colour : nullptr)); params->Set(NVSDK_NGX_Parameter_Output, (void*) (ahead ? nullptr : &colour));
        params->Set(NVSDK_NGX_Parameter_Depth, (void*) &depth); params->Set(NVSDK_NGX_Parameter_MotionVectors, (void*) &motion);
        params->Set(NVSDK_NGX_Parameter_DLSS_Render_Subrect_Dimensions_Width, s->render[0]); params->Set(NVSDK_NGX_Parameter_DLSS_Render_Subrect_Dimensions_Height, s->render[1]);
        params->Set(NVSDK_NGX_Parameter_Width, s->render[0]); params->Set(NVSDK_NGX_Parameter_Height, s->render[1]); params->Set(NVSDK_NGX_Parameter_OutWidth, s->output[0]); params->Set(NVSDK_NGX_Parameter_OutHeight, s->output[1]);
        params->Set(NVSDK_NGX_Parameter_MV_Scale_X, s->motionScale[0]); params->Set(NVSDK_NGX_Parameter_MV_Scale_Y, s->motionScale[1]); params->Set(NVSDK_NGX_Parameter_Jitter_Offset_X, s->jitter[0]); params->Set(NVSDK_NGX_Parameter_Jitter_Offset_Y, s->jitter[1]);
        params->Set(NVSDK_NGX_Parameter_DLSS_Pre_Exposure, s->preExposure); params->Set(NVSDK_NGX_Parameter_FrameTimeDeltaInMsec, s->frameMs);
        params->Set(NVSDK_NGX_Parameter_DLSS_Feature_Create_Flags, s->createFlags); params->Set(NVSDK_NGX_Parameter_Reset, s->reset);
        F5Host::SetTitleMotion({ s->motion.image, { s->motionScale[0] / s->render[0], s->motionScale[1] / s->render[1] } });
        static bool lastRr = false; if (s->before != 2) lastRr = s->reconstruction != 0;
        const bool rr = lastRr; // the present does not know which DLSS made its picture
        // One of each for the process: the menu's thread keeps the pointer.
        static HostFeature* features[2] {}; auto*& feature = features[rr]; if (!feature) feature = new HostFeature(params, rr);
        if (!s->before) { feature->Follow(params, *s); state.currentFeature = feature; state.nvngxExists = true; }
        static bool ranBefore = false;
        if (s->before == 2) { ranBefore = false; return DlssNr::EvaluateFinishedVk(s->cmd, params, s->instance, s->gpu, s->device, rr); }
        if (cfg->DlssNrEnabled.value_or_default() && cfg->DlssNrFinishedPicture.value_or_default()) return 0; // its turn is at the present
        if (s->before)
        {
            bool handled = false; auto* r = DlssNr::EvaluateBeforeUpscaleVk(s->cmd, params, s->instance, s->gpu, s->device, handled, rr);
            ranBefore = handled; if (!r || !replaced) return 0;
            const auto& v = r->Resource.ImageViewInfo; *replaced = { v.Image, v.ImageView, v.Format, v.SubresourceRange.aspectMask, v.Width, v.Height }; return 1;
        }
        DlssNr::EvaluateAfterUpscaleVk(s->cmd, params, s->instance, s->gpu, s->device, rr, ranBefore); ranBefore = false;
    }
    catch (const std::exception& e) { static bool said = false; if (!said) { said = true; LOG_ERROR("host upscaler: {}", e.what()); } }
    return 0;
}
extern "C" __attribute__((visibility("default"))) void pengvin_f5_device_gone_v1(VkDevice device)
{
    std::lock_guard guard(g_lock); if (device != g_seen) return; DlssNr::ShutdownVkForDevice(device, "the host is destroying the device"); F5Host::RestMemory(device, true); DlssNr::VkExt::ForgetDevice(device); g_seen = VK_NULL_HANDLE;
}
extern "C" __attribute__((visibility("default"))) int pengvin_f5_enabled_v1(void)
{
    auto& c = *Config::Instance(); return c.DlssNrEnabled.value_or_default() && !c.DlssNrFinishedPicture.value_or_default() && !c.DlssNrDeferredDlss.value_or_default();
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
    if (FinishedRanVk()) return "Running on the finished picture, before frame generation. The game's own interface is left as it is.";
    return "Waiting for a picture with the game's depth and motion (needs DLSS on and an SDR or HDR10 screen).";
}
}
extern "C" __attribute__((visibility("default"))) void pengvin_f5_model_root_v1(const char* folder) { F5Host::SetModelRoot(folder); }
