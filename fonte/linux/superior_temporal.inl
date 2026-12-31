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
    bool jittered = false; // the title's vectors carry its camera's jitter, which is this in parts of the picture
    float jitterX = 0.f, jitterY = 0.f;
    const NVSDK_NGX_Resource_VK* gameMotion = nullptr;
    float gameMvX = 1.f, gameMvY = 1.f;
    DlssNr::GuideExtent reference {};
    unsigned outputWidth = 0, outputHeight = 0;
    bool before = false;         // the game's upscaler is still to come: it gathers the frames itself, and needs each as it is
    OwnedImage* spare = nullptr; // one of the frame's size that nothing else needs before the resolve is done
};

struct Params // superior_temporal.comp
{
    uint32_t w = 0, h = 0;
    float scaleX = 1.f, scaleY = 1.f, shiftX = 0.f, shiftY = 0.f; // of the vectors, to pixels of that raster
    uint32_t inverted = 0, fresh = 0;
    float most = 0.f, width = 0.f, least = 0.f, exact = 0.f; // frames held; how far the last edit may be from this one's surroundings; depth's step
    uint32_t again = 0; // the last picture, presented once more
    float soft = 0.f;   // how much shorter the memory is where it is read between pixels
};
static_assert(sizeof(Params) == 56);

constexpr auto kStale = std::chrono::milliseconds(300); // an older picture is not this one's last
constexpr auto kAgain = std::chrono::milliseconds(250); // the host's guides are the last ones' for so long
constexpr unsigned kFailuresAllowed = 3;                // dispatches in a row

enum class Off { No, Passes, Memory, Dispatch }; // why it does not run until the size, the preset or the selection changes
Off off = Off::No;
std::atomic<bool> srUnavailable { false }; // never here: nothing it needs belongs to NVIDIA
bool privateBroken = false;                // its passes would not build: Off, until Superior is selected again
OwnedImage edit;                           // this frame's signed edit
OwnedImage guide[2], history[2], age[2];   // motion, nearness and brightness; the steadied edit with its brightness; how many frames it holds
OwnedImage full, none;                     // that edit at the frame's size; one pixel that looks like nothing
OwnedImage gathered[2];                    // Detail: the input's brightness over frames, and how many
unsigned turn = 0, failures = 0, preset = 0;
bool fresh = false; // the last step took nothing from the frame before
uint32_t builtW = 0, builtH = 0;
bool resetNext = true, builtInverted = false, liftFailed = false;
bool detailFailed = false, detailRan = false, gatherNext = false; // gatherNext: `gathered` holds the last frame
VkDevice ownerDevice = VK_NULL_HANDLE;
std::chrono::steady_clock::time_point steppedAt {}, movedAt {}; // the last step; the last with vectors
float jitterX = 0.f, jitterY = 0.f;                             // of that one

void Say(const char* text)
{
    std::lock_guard<std::mutex> lock(statusLock);
    if (privateStatus != text)
        privateStatus = text;
}

template <class F> void Each(F&& f)
{
    for (OwnedImage* img : { &edit, &guide[0], &guide[1], &history[0], &history[1], &age[0], &age[1], &full, &none, &gathered[0], &gathered[1] })
        f(*img);
}

bool Holds() { return edit.Valid(); }

void Forget()
{
    off = Off::No;
    failures = 0;
    liftFailed = detailFailed = gatherNext = detailRan = false;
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

// Below the frame's size the edit is taken there by a pass of ours; Compare's zoom and the debug views read the network's raster themselves.
bool Lifts(const DlssNrConstants& resolve, uint32_t w, uint32_t h, uint32_t width, uint32_t height)
{
    return w < width && h < height && resolve.DebugView == 0 && resolve.CompareMode != 1;
}

bool Create(VkCommandBuffer cmd, uint32_t w, uint32_t h)
{
    builtW = w;
    builtH = h;
    resetNext = true;
    const Blob blobs[] = { Blob::SteadyEncode, Blob::Steady, Blob::Lift, Blob::LowSigned, Blob::ResolveHdr, Blob::ResolveSdr };
    if (!pass->Build(cmd, blobs, std::size(blobs)))
    {
        off = Off::Passes;
        privateBroken = true;
        LOG_WARN("DLSS-NR Vulkan Superior Scaling: the temporal stabilizer could not be built; it is off until Superior Scaling is selected again");
        return false;
    }

    bool ok = true;
    for (OwnedImage* img : { &edit, &guide[0], &guide[1], &history[0], &history[1] })
        ok = ok && CreateImage(*img, w, h, VK_FORMAT_R16G16B16A16_SFLOAT, true);
    for (OwnedImage& img : age)
        ok = ok && CreateImage(img, w, h, VK_FORMAT_R32_SFLOAT, true);
    if (!ok)
    {
        Each([](OwnedImage& img) { DestroyImage(img); });
        off = Off::Memory;
        LOG_WARN("DLSS-NR Vulkan Superior Scaling: no memory for the temporal stabilizer at {}x{}; it is off at this size", w, h);
        return false;
    }
    LOG_INFO("DLSS-NR Vulkan Superior Scaling: temporal stabilizer {} at {}x{}", preset == Sup::Detail ? "Detail" : preset == Sup::TransformerK ? "Strong" : "Light", w, h);
    return true;
}

// Steadies this frame's pair. Returns the signed residual (at the model's raster, readable), or null when this frame composes the raw answer: the
// stabilizer is off, or cannot run and has said why.
OwnedImage* Step(VkCommandBuffer cmd, const Config& cfg, const Frame& in, OwnedImage& proxy, OwnedImage& answer, bool lifts)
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
    // Detail gives this frame's own texture back where nothing can be carried over from the last one
    bool alone = false;
    if (off == Off::No && !privateBroken && !in.haveDepth && preset == Sup::Detail)
        alone = true;
    else if (off == Off::No && !privateBroken && !in.haveDepth)
        return without("The game gives no readable depth here, so the temporal stabilizer waits.");
    const auto now = std::chrono::steady_clock::now();
    const bool again = in.mvX == 0.f && in.mvY == 0.f; // the host's word for a picture without vectors: the last one once more, or one it knows nothing of
    if (off == Off::No && !privateBroken && again && (resetNext || now - movedAt > kAgain) && preset == Sup::Detail)
        alone = true;
    else if (off == Off::No && !privateBroken && again && (resetNext || now - movedAt > kAgain))
        return without("There are no motion vectors for this picture, so the temporal stabilizer waits.");
    if (off == Off::No && !privateBroken && builtW == 0)
        Create(cmd, w, h);
    if (privateBroken)
        return without("The temporal stabilizer could not be built on this GPU; Superior Scaling runs without it.");
    if (off == Off::Memory)
        return without("Not enough video memory for the temporal stabilizer; Superior Scaling runs without it.");
    if (off == Off::Dispatch)
        return without("The temporal stabilizer failed and is off until Superior Scaling is selected again.");

    const bool strong = preset != Sup::CnnPreference;
    Params c;
    c.w = w;
    c.h = h;
    c.scaleX = in.mvX;
    c.scaleY = in.mvY;
    if (in.jittered && !again && !resetNext) // as FSR takes it out: the vectors hold the last jitter minus this one
    {
        const float x = (in.jitterX - jitterX) * w, y = (in.jitterY - jitterY) * h;
        if (std::abs(x) < 2.f && std::abs(y) < 2.f)
            c.shiftX = x, c.shiftY = y;
    }
    c.again = again;
    c.soft = lifts ? 0.f : 1.f;
    if (!again)
    {
        movedAt = now;
        jitterX = in.jitterX;
        jitterY = in.jitterY;
    }
    c.inverted = in.depthInverted;
    c.fresh = alone || resetNext || in.reset || builtInverted != in.depthInverted || now - steppedAt > kStale;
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
        !run(Blob::Steady, { &edit, &here, &last, &there, &age[turn ^ 1u] }, next, &age[turn]))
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
    resetNext = alone;
    fresh = c.fresh != 0;
    Say(!alone          ? ""
        : !in.haveDepth ? "The game gives no readable depth here, so Detail works on each picture by itself."
                        : "There are no motion vectors for this picture, so Detail works on it by itself.");
    return &next;
}

// The steadied edit at the frame's size, in `spare` where there is one. Null: the resolve enlarges it itself.
OwnedImage* Lift(VkCommandBuffer cmd, OwnedImage& steady, OwnedImage& frame, OwnedImage* spare)
{
    const bool lent = spare && spare->Valid() && spare->width == frame.width && spare->height == frame.height && spare->format == VK_FORMAT_R16G16B16A16_SFLOAT;
    OwnedImage& to = lent ? *spare : full;
    if (!none.Valid())
        liftFailed = liftFailed || !CreateImage(none, 1, 1, VK_FORMAT_R16G16B16A16_SFLOAT, true);
    if (!lent && (full.width != frame.width || full.height != frame.height))
    {
        if (full.Valid())
            Drain(g_vk.device);
        DestroyImage(full);
        liftFailed = liftFailed || !CreateImage(full, frame.width, frame.height, VK_FORMAT_R16G16B16A16_SFLOAT, true);
    }
    if (liftFailed)
        return nullptr;
    Params c;
    c.w = steady.width;
    c.h = steady.height;
    Transition(cmd, steady, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    Transition(cmd, frame, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    Transition(cmd, to, VK_IMAGE_LAYOUT_GENERAL);
    Transition(cmd, none, VK_IMAGE_LAYOUT_GENERAL);
    Reads reads {};
    reads[0] = { steady.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
    reads[1] = { frame.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
    if (!pass->Dispatch(cmd, Blob::Lift, &c, sizeof(c), (frame.width + 7) / 8, (frame.height + 7) / 8, reads, to.view, none.view))
        return nullptr;
    return &to;
}

// Detail, in the place of Lift and also at the frame's own size: the steadied edit there, with the texture it took given back and the input's shimmer
// taken out. Null: the edit goes on as in Strong.
OwnedImage* GiveBack(VkCommandBuffer cmd, const Config& cfg, const Frame& in, OwnedImage& steady, OwnedImage& frame, float high)
{
    if (detailFailed)
        return nullptr;
    const uint32_t w = frame.width, h = frame.height;
    const auto fits = [&](const OwnedImage& img) { return img.Valid() && img.width == w && img.height == h; };
    const bool lent = in.spare && fits(*in.spare) && in.spare->format == VK_FORMAT_R16G16B16A16_SFLOAT;
    const bool two = !in.before; // before the game's upscaler nothing is carried over: one holds this frame's
    if (!fits(gathered[0]) || (two && !fits(gathered[1])) || !none.Valid() || (!lent && !fits(full)))
    {
        if (gathered[0].Valid() || full.Valid())
            Drain(g_vk.device);
        bool ok = none.Valid() || CreateImage(none, 1, 1, VK_FORMAT_R16G16B16A16_SFLOAT, true);
        for (size_t i = 0; i < (two ? 2u : 1u); ++i)
            ok = ok && (fits(gathered[i]) || CreateImage(gathered[i], w, h, VK_FORMAT_R16G16_SFLOAT, true));
        ok = ok && (lent || fits(full) || CreateImage(full, w, h, VK_FORMAT_R16G16B16A16_SFLOAT, true));
        const Blob blobs[] = { Blob::DetailGather, Blob::DetailGive };
        if (!ok || !pass->Build(cmd, blobs, std::size(blobs)))
        {
            for (OwnedImage* img : { &gathered[0], &gathered[1], &full })
                DestroyImage(*img);
            detailFailed = true;
            LOG_WARN("DLSS-NR Vulkan Superior Scaling: no memory or pipelines for Detail at {}x{}; it only steadies at this size", w, h);
            return nullptr;
        }
        gatherNext = false;
    }
    OwnedImage &to = lent ? *in.spare : full, &next = gathered[two ? turn : 0], &last = gathered[two ? turn ^ 1u : 0];
    const float strength = std::clamp(cfg.DlssNrSuperiorDetailStrength.value_or_default(), 0.f, 2.f);
    struct // superior_detail.comp
    {
        uint32_t w, h, rasterW, rasterH, fresh;
        float most, aim, share, high, calm;
    } c { w, h, steady.width, steady.height, fresh || !gatherNext || in.before, 20.f, 1.1f + .5f * std::max(strength - 1.f, 0.f), std::min(strength, 1.f), std::max(high, .25f), (in.before || resetNext) ? 0.f : 1.f };

    constexpr auto read = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, write = VK_IMAGE_LAYOUT_GENERAL;
    for (OwnedImage* img : { &frame, &steady, &guide[turn], &age[turn] })
        Transition(cmd, *img, read);
    if (two)
        Transition(cmd, last, read);
    Transition(cmd, next, write);
    Reads reads {};
    reads[0] = { frame.view, read };
    reads[2] = { guide[turn].view, read };
    reads[3] = { two ? last.view : VK_NULL_HANDLE, read };
    reads[4] = { age[turn].view, read };
    gatherNext = false;
    if (!pass->Dispatch(cmd, Blob::DetailGather, &c, sizeof(c), (w + 7) / 8, (h + 7) / 8, reads, next.view))
        return nullptr;
    Transition(cmd, next, read);
    Transition(cmd, to, write);
    Transition(cmd, none, write);
    reads[1] = { steady.view, read };
    reads[2] = { next.view, read };
    reads[3] = reads[4] = {};
    if (!pass->Dispatch(cmd, Blob::DetailGive, &c, sizeof(c), (w + 7) / 8, (h + 7) / 8, reads, to.view, none.view))
        return nullptr;
    gatherNext = two;
    detailRan = two && !resetNext;
    return &to;
}
} // namespace Private

// The steadied edit where there is one, else the raw answer through the composition Off uses.
bool Compose(VkCommandBuffer cmd, const Config& cfg, const DlssNrConstants& resolve, float workScale, unsigned int width, unsigned int height,
             OwnedImage& proxy, OwnedImage& answer, OwnedImage& keep, VkImageView exposureView, VkImageView target, const Private::Frame& frame)
{
    Private::detailRan = false;
    const bool lifts = Private::Lifts(resolve, proxy.width, proxy.height, width, height);
    OwnedImage* residual = Private::Step(cmd, cfg, frame, proxy, answer, lifts);
    OwnedImage* lifted = nullptr;
    if (residual && Private::preset == Private::Sup::Detail &&
        (lifts || (proxy.width == width && proxy.height == height && resolve.DebugView == 0 && resolve.CompareMode != 1)))
    {
        const auto scales = DlssNr::SuperiorScaling::MakeFrequencyScales(width, height, proxy.width, proxy.height, proxy.width, proxy.height);
        const float high = passesShaped > 1 ? 1.f : DlssNr::SuperiorScaling::BlockGains(cfg, 0u, 1u, scales, MainOnlyGains()).high;
        lifted = Private::GiveBack(cmd, cfg, frame, *residual, lifts ? g_vk.proxy : proxy, high);
    }
    else
        Private::gatherNext = false;
    if (!lifted && residual && lifts)
        lifted = Private::Lift(cmd, *residual, g_vk.proxy, frame.spare);
    const bool finished = Finish(cmd, cfg, resolve, workScale, width, height, proxy, residual ? *residual : answer, residual != nullptr, keep, exposureView, target, lifted, &Private::none);
    if (!finished)
        Private::detailRan = Private::gatherNext = false;
    return finished;
}
} // namespace SuperiorVk
