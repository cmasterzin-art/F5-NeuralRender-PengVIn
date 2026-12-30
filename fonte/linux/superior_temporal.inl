// Superior Scaling's temporal stabilizer on Linux, in the place of DlssNr_SuperiorPrivate_Vk.inl and with its surface: PengVIn owns NVIDIA's DLSS
// and an AMD card has none, so a pass of our own (superior_temporal.comp) steadies the signed edit on either. No NGX call is made here.
// The saved presets keep their values: No DLSS (0) is Off, CNN (1) is Light, Transformer (11) is Strong. There is nothing to wait for, so it runs
// from its first frame, and a frame it cannot steady goes through the composition Off uses. Under g_vkMutex. SPDX-License-Identifier: GPL-3.0-only
namespace SuperiorVk
{
namespace Private
{
namespace Sup = DlssNr::SuperiorScaling;
using Blob = DlssNrSuperior_Vk::Blob;
using Reads = DlssNrSuperior_Vk::Reads;

// What EvaluateAtSeamVk knows about the frame and the game's side of it.
struct Frame
{
    VkInstance instance = VK_NULL_HANDLE;
    VkPhysicalDevice physicalDevice = VK_NULL_HANDLE;
    VkDevice device = VK_NULL_HANDLE;
    const DlssNr::GuideRegions* guides = nullptr;
    float mvX = 1.f, mvY = 1.f; // the matched guides' vector scale (model pixels)
    float frameMs = 0.f;
    bool reset = false; // the model's history was reset this frame
    bool depthInverted = false;
    bool haveDepth = false;
    const NVSDK_NGX_Resource_VK* gameMotion = nullptr;
    float gameMvX = 1.f, gameMvY = 1.f;
    DlssNr::GuideExtent reference {};
    unsigned outputWidth = 0, outputHeight = 0;
};

struct Params // superior_temporal.comp
{
    uint32_t w = 0, h = 0;
    float scaleX = 1.f, scaleY = 1.f;
    uint32_t inverted = 0, fresh = 0;
    float most = 0.f, width = 0.f, least = 0.f, exact = 0.f; // frames held; how far the last edit may be from this one's surroundings; depth's step
};
static_assert(sizeof(Params) == 40);

constexpr auto kStale = std::chrono::milliseconds(300); // an older picture is not this one's last
constexpr unsigned kFailuresAllowed = 3;                // dispatches in a row

enum class Off { No, Passes, Memory, Dispatch }; // why it does not run until the size, the preset or the selection changes
Off off = Off::No;
std::atomic<bool> srUnavailable { false }; // never here: nothing it needs belongs to NVIDIA
bool privateBroken = false;                // its passes would not build: Off, until Superior is selected again
OwnedImage edit;                           // this frame's signed edit
OwnedImage guide[2], history[2];           // motion, nearness and brightness; the steadied edit and how many frames it holds
unsigned turn = 0, failures = 0, preset = 0;
uint32_t builtW = 0, builtH = 0;
bool resetNext = true, builtInverted = false;
VkDevice ownerDevice = VK_NULL_HANDLE;
std::chrono::steady_clock::time_point steppedAt {};

void Say(const char* text)
{
    std::lock_guard<std::mutex> lock(statusLock);
    if (privateStatus != text)
        privateStatus = text;
}

template <class F> void Each(F&& f)
{
    for (OwnedImage* img : { &edit, &guide[0], &guide[1], &history[0], &history[1] })
        f(*img);
}

bool Holds() { return edit.Valid(); }

void Forget()
{
    off = Off::No;
    failures = 0;
    builtW = builtH = 0;
    resetNext = true;
}

// Another preset or raster, or the end of the pass: the device is drained, then the images go.
void Rebuild(VkDevice device, bool)
{
    if (Holds())
        Drain(device);
    Each([](OwnedImage& img) { DestroyImage(img); });
    Forget();
}

// Superior Scaling selected again: what failed is tried afresh.
void Reselected(VkDevice device)
{
    privateBroken = false;
    if (off != Off::No)
        Rebuild(device);
}

// Shutdown: the device is idle, or gone with everything on it.
void Release(bool deviceAlive)
{
    if (deviceAlive)
        Rebuild(g_vk.device);
    else
        Each([](OwnedImage& img) { img = OwnedImage {}; });
    Forget();
    privateBroken = false;
    ownerDevice = VK_NULL_HANDLE;
    Say("");
}

void ShutdownOwnCore(bool, VkDevice) {} // no NGX core is ever started here

bool Create(VkCommandBuffer cmd, uint32_t w, uint32_t h)
{
    builtW = w;
    builtH = h;
    resetNext = true;
    const Blob blobs[] = { Blob::SteadyEncode, Blob::Steady, Blob::LowSigned, Blob::ResolveHdr, Blob::ResolveSdr };
    if (!pass->Build(cmd, blobs, std::size(blobs)))
    {
        off = Off::Passes;
        privateBroken = true;
        LOG_WARN("DLSS-NR Vulkan Superior Scaling: the temporal stabilizer could not be built; it is off until Superior Scaling is selected again");
        return false;
    }

    bool ok = true;
    Each([&](OwnedImage& img) { ok = ok && CreateImage(img, w, h, VK_FORMAT_R16G16B16A16_SFLOAT, true); });
    if (!ok)
    {
        Each([](OwnedImage& img) { DestroyImage(img); });
        off = Off::Memory;
        LOG_WARN("DLSS-NR Vulkan Superior Scaling: no memory for the temporal stabilizer at {}x{}; it is off at this size", w, h);
        return false;
    }
    LOG_INFO("DLSS-NR Vulkan Superior Scaling: temporal stabilizer {} at {}x{}", preset == Sup::TransformerK ? "Strong" : "Light", w, h);
    return true;
}

// Steadies this frame's pair. Returns the signed residual (at the model's raster, readable), or null when this frame composes the raw answer: the
// stabilizer is off, or cannot run and has said why.
OwnedImage* Step(VkCommandBuffer cmd, const Config& cfg, const Frame& in, OwnedImage& proxy, OwnedImage& answer)
{
    const unsigned w = proxy.width, h = proxy.height, wanted = Sup::Preset(cfg.DlssNrSuperiorScalingPreset.value_or_default());

    if (ownerDevice != in.device || (builtW != 0 && (wanted != preset || builtW != w || builtH != h)))
        Rebuild(in.device, false);
    ownerDevice = in.device;
    preset = wanted;

    const auto without = [](const char* why) -> OwnedImage*
    {
        resetNext = true;
        Say(why);
        return nullptr;
    };
    if (preset == Sup::NoPrivateDlss)
        return without("");
    if (off == Off::No && !privateBroken && !in.haveDepth)
        return without("The game gives no readable depth here, so the temporal stabilizer waits.");
    if (off == Off::No && !privateBroken && in.mvX == 0.f && in.mvY == 0.f) // the host's word for a picture without vectors
        return without("There are no motion vectors for this picture, so the temporal stabilizer waits.");
    if (off == Off::No && !privateBroken && builtW == 0)
        Create(cmd, w, h);
    if (privateBroken)
        return without("The temporal stabilizer could not be built on this GPU; Superior Scaling runs without it.");
    if (off == Off::Memory)
        return without("Not enough video memory for the temporal stabilizer; Superior Scaling runs without it.");
    if (off == Off::Dispatch)
        return without("The temporal stabilizer failed and is off until Superior Scaling is selected again.");

    const auto now = std::chrono::steady_clock::now();
    const bool strong = preset == Sup::TransformerK;
    Params c;
    c.w = w;
    c.h = h;
    c.scaleX = in.mvX;
    c.scaleY = in.mvY;
    c.inverted = in.depthInverted;
    c.fresh = resetNext || in.reset || builtInverted != in.depthInverted || now - steppedAt > kStale;
    c.most = strong ? 16.f : 6.f;
    c.width = strong ? 1.5f : 1.25f;
    c.least = 1.f / 255.f;
    c.exact = depthPrecision;
    builtInverted = in.depthInverted;
    steppedAt = now;
    turn ^= 1u;

    constexpr auto read = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, write = VK_IMAGE_LAYOUT_GENERAL;
    OwnedImage &next = history[turn], &last = history[turn ^ 1u], &here = guide[turn], &there = guide[turn ^ 1u];
    const auto run = [&](Blob blob, std::initializer_list<OwnedImage*> from, OwnedImage& to, OwnedImage* also)
    {
        Reads reads {};
        size_t i = 0;
        for (OwnedImage* img : from) // the last frame's are made from nothing the first time; `fresh` does not read them
        {
            Transition(cmd, *img, read);
            reads[i++] = { img->view, read };
        }
        Transition(cmd, to, write);
        if (also)
            Transition(cmd, *also, write);
        return pass->Dispatch(cmd, blob, &c, sizeof(c), (w + 7) / 8, (h + 7) / 8, reads, to.view, also ? also->view : VK_NULL_HANDLE);
    };
    if (!run(Blob::SteadyEncode, { &proxy, &answer, &motion, &depth }, edit, &here) ||
        !run(Blob::Steady, { &edit, &here, &last, &there }, next, nullptr))
    {
        if (++failures >= kFailuresAllowed)
        {
            off = Off::Dispatch;
            LOG_WARN("DLSS-NR Vulkan Superior Scaling: the temporal stabilizer failed {} times in a row; it is off until Superior Scaling is selected again", failures);
        }
        return without("The temporal stabilizer failed; this picture goes without it.");
    }
    Transition(cmd, next, read);

    failures = 0;
    resetNext = false;
    Say("");
    return &next;
}
} // namespace Private

// The steadied edit where there is one, else the raw answer through the composition Off uses.
bool Compose(VkCommandBuffer cmd, const Config& cfg, const DlssNrConstants& resolve, float workScale, unsigned int width, unsigned int height,
             OwnedImage& proxy, OwnedImage& answer, OwnedImage& keep, VkImageView exposureView, VkImageView target, const Private::Frame& frame)
{
    OwnedImage* residual = Private::Step(cmd, cfg, frame, proxy, answer);
    return Finish(cmd, cfg, resolve, workScale, width, height, proxy, residual ? *residual : answer, residual != nullptr, keep, exposureView, target);
}
} // namespace SuperiorVk
