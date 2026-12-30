// Superior Scaling on the real GPU, without the game: a scene with motion and depth of its own, through the host's own call.
// gpu_superior <so> <in.rgb24 1920x1080> <out.u16> <frames> [key=value ...]
//   pan=2 object=9 noise=0 seed=1  px a frame of the background and of a nearer disc over it; brightness noise of the input, 0-255
//   dump=20                        frames from this one on go to out.u16: the input, then the result, sRGB, 3 x 16 bit
//   pany=0 zoom=0 face=960,330     px a frame downwards; per mille a frame the background grows; what the disc shows
//   posts=0                        thin posts (3 px) that move with the disc, as near
//   jitter=0|1|2                   the title's guides are jittered; 1: its vectors say so too
//   repeat=1                       finished: each picture is presented so often, after the first time without vectors
//   mode=after|before|finished (the last two with RunBeforeSR / FinishedPicture = true) queue=any|compute amd=<library> root=<its folder> network=1 layers=1 pause=0 (seconds the host waits after frame 2, for an AMD network to be built) rounds=1 (devices, one after another)
//   dry=1                          the driver runs nothing (RADV over Mesa's amdgpu_noop drm-shim): objects, pipelines and recording only
//   at=<frame>:<what>              reset, size=1600x900 (up to 2560x1440), nodepth=0|1, novectors=0|1, or a setting of superior_cfg.cpp
#include <algorithm>
#include <chrono>
#include <thread>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <fstream>
#include <map>
#include <string>
#include <unistd.h>
#include <vector>
#include "f5_seam.h"
extern "C" void bench_set(void* so, const char* key, float v); extern "C" void bench_status(void* so, char* out, size_t n);
#define OK(x) do { VkResult e = (x); if (e) { fprintf(stderr, "%s = %d\n", #x, e); _exit(1); } } while (0)
static uint16_t half(float x) { return std::bit_cast<uint16_t>((_Float16) x); }
static float srgb(float z) { z = std::clamp(z, 0.f, 1.f); return z <= .0031308f ? z * 12.92f : 1.055f * std::pow(z, 1 / 2.4f) - .055f; }
int main(int n, char** a)
{
    if (n < 5) return 2; const unsigned W = 1920, H = 1080, frames = atoi(a[4]); std::map<std::string, std::string> o { { "pan", "2" }, { "object", "9" }, { "noise", "0" }, { "seed", "1" }, { "dump", "99999" }, { "mode", "after" }, { "queue", "any" }, { "rounds", "1" }, { "pany", "0" }, { "zoom", "0" }, { "face", "960,330" }, { "posts", "0" }, { "jitter", "0" }, { "repeat", "1" } }; std::multimap<unsigned, std::string> events;
    for (int i = 5; i < n; ++i) { std::string s = a[i]; const auto e = s.find('='); const std::string k = s.substr(0, e), v = s.substr(e + 1); if (k == "at") events.emplace(atoi(v.c_str()), v.substr(v.find(':') + 1)); else o[k] = v; }
    const int pan = atoi(o["pan"].c_str()), speed = atoi(o["object"].c_str()), noise = atoi(o["noise"].c_str()); const unsigned dump = atoi(o["dump"].c_str()); const bool finished = o["mode"] == "finished", before = o["mode"] == "before";
    const int pany = atoi(o["pany"].c_str()), posts = atoi(o["posts"].c_str()), jitter = atoi(o["jitter"].c_str()), repeat = std::max(1, atoi(o["repeat"].c_str())), faceX = atoi(o["face"].c_str()), faceY = atoi(o["face"].c_str() + o["face"].find(',') + 1); const float zoom = atof(o["zoom"].c_str()) / 1000.f;
    const auto radical = [](unsigned i, unsigned b) { float f = 1, r = 0; for (; i; i /= b) { f /= b; r += f * (i % b); } return r; };
    std::vector<uint8_t> raw(size_t(W) * H * 3); if (!std::ifstream(a[2], std::ios::binary).read((char*) raw.data(), raw.size())) return 4;
    uint16_t light[256]; for (int i = 0; i < 256; ++i) { const float v = i / 255.f; light[i] = half(finished ? v : v <= .04045f ? v / 12.92f : std::pow((v + .055f) / 1.055f, 2.4f)); }
    std::vector<uint16_t> code(65536); for (unsigned i = 0; i < 65536; ++i) { const float v = std::bit_cast<_Float16>((uint16_t) i); const float e = v != v ? 0 : finished ? std::clamp(v, 0.f, 1.f) : srgb(v); code[i] = uint16_t(e * 65535.f + .5f); }
    void* so = dlopen(a[1], RTLD_NOW); if (!so) { puts(dlerror()); return 5; } auto run = (decltype(&pengvin_f5_upscale_v1)) dlsym(so, "pengvin_f5_upscale_v1"); auto gone = (decltype(&pengvin_f5_device_gone_v1)) dlsym(so, "pengvin_f5_device_gone_v1"); auto amd = (decltype(&pengvin_f5_amd_v1)) dlsym(so, "pengvin_f5_amd_v1");
    std::ofstream out(a[3], std::ios::binary); std::string said = "-";
    for (int round = 0; round < atoi(o["rounds"].c_str()); ++round)
    {
        VkApplicationInfo app { VK_STRUCTURE_TYPE_APPLICATION_INFO }; app.apiVersion = VK_API_VERSION_1_3; VkInstanceCreateInfo ic { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO }; ic.pApplicationInfo = &app; VkInstance inst; OK(vkCreateInstance(&ic, nullptr, &inst));
        uint32_t c = 1; VkPhysicalDevice gpu {}; vkEnumeratePhysicalDevices(inst, &c, &gpu); if (!gpu) return 3; VkPhysicalDeviceProperties pr; vkGetPhysicalDeviceProperties(gpu, &pr);
        uint32_t fc = 16; VkQueueFamilyProperties fp[16]; vkGetPhysicalDeviceQueueFamilyProperties(gpu, &fc, fp); uint32_t family = 0; if (o["queue"] == "compute") { for (family = 0; family < fc; ++family) if ((fp[family].queueFlags & 3) == VK_QUEUE_COMPUTE_BIT) break; if (family == fc) { puts("no compute-only queue"); return 7; } } printf("device %s, queue family %u flags %#x\n", pr.deviceName, family, fp[family].queueFlags);
        float one = 1; VkDeviceQueueCreateInfo qc { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO }; qc.queueFamilyIndex = family; qc.queueCount = 1; qc.pQueuePriorities = &one;
        VkPhysicalDeviceLimits& lm = pr.limits; printf("shared memory %u, invocations %u, push constants %u\n", lm.maxComputeSharedMemorySize, lm.maxComputeWorkGroupInvocations, lm.maxPushConstantsSize);
        VkPhysicalDeviceVulkan12Features f12 { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES }; f12.bufferDeviceAddress = VK_TRUE; VkPhysicalDeviceFeatures2 f { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &f12 }; f.features.shaderStorageImageWriteWithoutFormat = f.features.shaderStorageImageReadWithoutFormat = VK_TRUE;
        const char* ext[] = { "VK_NVX_binary_import", "VK_NVX_image_view_handle" }; VkDeviceCreateInfo dc { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, &f }; dc.queueCreateInfoCount = 1; dc.pQueueCreateInfos = &qc; dc.enabledExtensionCount = o.count("amd") ? 0 : 2; dc.ppEnabledExtensionNames = ext; VkDevice d; OK(vkCreateDevice(gpu, &dc, nullptr, &d));
        VkQueue q; vkGetDeviceQueue(d, family, 0, &q); VkPhysicalDeviceMemoryProperties mem; vkGetPhysicalDeviceMemoryProperties(gpu, &mem);
        if (o.count("amd")) { F5AmdHost h {}; h.size = sizeof h; h.family = family; h.instance = inst; h.gpu = gpu; h.device = d; h.queue = q; h.library = o["amd"].c_str(); static std::string root = o.count("root") ? o["root"] : "/nowhere"; h.root = root.c_str(); h.network[0] = 0; h.network[1] = 1; h.layers[0] = h.layers[1] = 1; if (o.count("network")) h.network[0] = h.network[1] = atoi(o["network"].c_str()); if (o.count("layers")) h.layers[0] = h.layers[1] = atoi(o["layers"].c_str()); amd(&h); }
        auto alloc = [&](VkMemoryRequirements r, unsigned want) { VkMemoryAllocateInfo i { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO }; i.allocationSize = r.size; for (uint32_t k = 0; k < mem.memoryTypeCount; ++k) if ((r.memoryTypeBits >> k & 1) && (mem.memoryTypes[k].propertyFlags & want) == want) { i.memoryTypeIndex = k; break; } VkDeviceMemory m {}; OK(vkAllocateMemory(d, &i, nullptr, &m)); return m; };
        std::vector<VkDeviceMemory> held; auto image = [&](VkFormat fmt, unsigned iw, unsigned ih) { const bool z = fmt == VK_FORMAT_D32_SFLOAT; const VkImageAspectFlags aspect = z ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT; VkImageCreateInfo i { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO }; i.imageType = VK_IMAGE_TYPE_2D; i.format = fmt; i.extent = { iw, ih, 1 }; i.mipLevels = i.arrayLayers = 1; i.samples = VK_SAMPLE_COUNT_1_BIT; i.usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | (z ? VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT : VK_IMAGE_USAGE_STORAGE_BIT); F5Image o { {}, {}, fmt, aspect, iw, ih }; OK(vkCreateImage(d, &i, nullptr, &o.image)); VkMemoryRequirements r; vkGetImageMemoryRequirements(d, o.image, &r); held.push_back(alloc(r, 1)); OK(vkBindImageMemory(d, o.image, held.back(), 0)); VkImageViewCreateInfo v { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO }; v.image = o.image; v.viewType = VK_IMAGE_VIEW_TYPE_2D; v.format = fmt; v.subresourceRange = { aspect, 0, 1, 0, 1 }; OK(vkCreateImageView(d, &v, nullptr, &o.view)); return o; };
        F5Image colour {}, motion {}, depth {}; unsigned w = 0, h = 0, rw = 0, rh = 0, cw = 0, ch = 0;
        auto size = [&](unsigned nw, unsigned nh) { vkDeviceWaitIdle(d); for (auto* i : { &colour, &motion, &depth }) { vkDestroyImageView(d, i->view, nullptr); vkDestroyImage(d, i->image, nullptr); } for (auto m : held) vkFreeMemory(d, m, nullptr); held.clear(); w = nw; h = nh; rw = nw * 2 / 3; rh = nh * 2 / 3; cw = before ? rw : w; ch = before ? rh : h; colour = image(VK_FORMAT_R16G16B16A16_SFLOAT, cw, ch); motion = image(VK_FORMAT_R16G16_SFLOAT, rw, rh); depth = image(VK_FORMAT_D32_SFLOAT, rw, rh); }; size(W, H);
        auto buffer = [&](size_t bytes, unsigned want, char*& map, VkDeviceMemory& m) { VkBufferCreateInfo bc { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO }; bc.size = bytes; bc.usage = 3; VkBuffer b; OK(vkCreateBuffer(d, &bc, nullptr, &b)); VkMemoryRequirements r; vkGetBufferMemoryRequirements(d, b, &r); m = alloc(r, want); OK(vkBindBufferMemory(d, b, m, 0)); OK(vkMapMemory(d, m, 0, VK_WHOLE_SIZE, 0, (void**) &map)); return b; };
        const size_t most = size_t(std::max(W, 2560u)) * std::max(H, 1440u), inC = most * 8, inM = most * 4; char *up, *back; VkDeviceMemory um, km; const VkBuffer ub = buffer(inC + 2 * inM, 6, up, um), kb = buffer(inC, 2 | 4 | 8, back, km); std::vector<uint16_t> frame(most * 4);
        VkCommandPoolCreateInfo pc { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO }; pc.flags = 2; pc.queueFamilyIndex = family; VkCommandPool pool; OK(vkCreateCommandPool(d, &pc, nullptr, &pool)); VkCommandBufferAllocateInfo ca { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO }; ca.commandPool = pool; ca.commandBufferCount = 1; VkCommandBuffer cmd; OK(vkAllocateCommandBuffers(d, &ca, &cmd));
        VkQueryPoolCreateInfo qi { VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO }; qi.queryType = VK_QUERY_TYPE_TIMESTAMP; qi.queryCount = 2; VkQueryPool times; OK(vkCreateQueryPool(d, &qi, nullptr, &times));
        auto to = [&](VkImage i, VkImageLayout x, VkImageLayout y, VkImageAspectFlags aspect = 1) { VkImageMemoryBarrier m { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER }; m.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT; m.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT; m.oldLayout = x; m.newLayout = y; m.image = i; m.subresourceRange = { aspect, 0, 1, 0, 1 }; vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr, 0, nullptr, 1, &m); };
        std::vector<double> ms; double slowest = 0; auto last = std::chrono::steady_clock::now(); size_t bad = 0; bool nodepth = false, novectors = false; uint32_t rng = atoi(o["seed"].c_str());
        for (unsigned i = 0; i < frames; ++i)
        {
            { const auto now = std::chrono::steady_clock::now(); if (i > 5) slowest = std::max(slowest, std::chrono::duration<double, std::milli>(now - last).count()); last = now; }
            if (i == 3 && o.count("pause")) std::this_thread::sleep_for(std::chrono::milliseconds(int(atof(o["pause"].c_str()) * 1000)));
            bool reset = i == 0; for (auto [at, end] = events.equal_range(i); at != end; ++at) { const std::string& s = at->second; const auto e = s.find('='); const std::string k = s.substr(0, e); const float v = e == s.npos ? 0 : atof(s.c_str() + e + 1); printf("%u: %s\n", i, s.c_str()); if (k == "reset") reset = true; else if (k == "size") size(unsigned(v), atoi(s.c_str() + s.find('x') + 1)); else if (k == "nodepth") nodepth = v != 0; else if (k == "novectors") novectors = v != 0; else bench_set(so, k.c_str(), v); }
            // the scene at this frame
            const unsigned at = i / repeat; const bool again = i % repeat != 0; const float grown = std::pow(1 + zoom, float(at)), jx = jitter ? radical(at % 8 + 1, 2) - .5f : 0, jy = jitter ? radical(at % 8 + 1, 3) - .5f : 0, wasX = jitter && at ? radical((at - 1) % 8 + 1, 2) - .5f : jx, wasY = jitter && at ? radical((at - 1) % 8 + 1, 3) - .5f : jy;
            const float cx = W * .3f + speed * float(at), cy = H * .55f, radius = 170; const auto nearer = [&](float x, float y) { const float dx = x - cx, dy = y - cy; if (dx * dx + dy * dy < radius * radius) return 1; for (int k = 0; k < posts; ++k) if (std::abs(x - cx + 260 + 40 * k) < 1.5f && y > 100 && y < 980) return 2; return 0; }; auto* px = frame.data(); uint32_t r = rng = rng * 1664525u + 1013904223u; const int bg = pan * int(at), bgy = pany * int(at);
            for (unsigned y = 0; y < ch; ++y) for (unsigned x = 0; x < cw; ++x, px += 4)
            {
                const unsigned sx = x * W / cw, sy = y * H / ch; const float dx = sx + .5f - cx, dy = sy + .5f - cy; int tx = int(sx) + bg, ty = int(sy) + bgy; const int in = nearer(sx + .5f, sy + .5f); if (in == 1) { tx = int(faceX + dx); ty = int(faceY + dy); } // the face, on a disc
                tx %= int(2 * W); if (tx >= int(W)) tx = 2 * W - 1 - tx; ty %= int(2 * H); if (ty >= int(H)) ty = 2 * H - 1 - ty; uint8_t made[3] = { 30, 26, 22 }; const uint8_t* s = in == 2 ? made : &raw[(size_t(ty) * W + tx) * 3];
                if (zoom && !in) // Catmull-Rom of the picture around its middle
                {
                    const float u = W * .5f + (sx + .5f - W * .5f) / grown - .5f, v = H * .5f + (sy + .5f - H * .5f) / grown - .5f; const int iu = std::floor(u), iv = std::floor(v); const float fu = u - iu, fv = v - iv; float c[3] {};
                    const auto w = [](float t, float* o) { o[0] = -.5f * t * (1 - t) * (1 - t); o[1] = 1 + t * t * (1.5f * t - 2.5f); o[2] = t * (.5f + t * (2 - 1.5f * t)); o[3] = -.5f * t * t * (1 - t); }; float a[4], b[4]; w(fu, a); w(fv, b);
                    for (int q = 0; q < 4; ++q) for (int p = 0; p < 4; ++p) { const uint8_t* t = &raw[(size_t(std::clamp(iv - 1 + q, 0, int(H) - 1)) * W + std::clamp(iu - 1 + p, 0, int(W) - 1)) * 3]; for (int k = 0; k < 3; ++k) c[k] += a[p] * b[q] * t[k]; }
                    for (int k = 0; k < 3; ++k) made[k] = uint8_t(std::clamp(c[k] + .5f, 0.f, 255.f)); s = made;
                } int add = 0; if (noise) { r = r * 1664525u + 1013904223u; add = int((r >> 16) % unsigned(2 * noise + 1)) - noise; }
                for (int k = 0; k < 3; ++k) px[k] = light[std::clamp(int(s[k]) + add, 0, 255)]; px[3] = half(1.f);
            }
            memcpy(up, frame.data(), size_t(cw) * ch * 8); auto* mv = (uint16_t*) (up + inC); auto* z = (float*) (up + inC + inM); const float kx = float(rw) / w, ky = float(rh) / h, ox = jitter == 1 ? wasX - jx : 0, oy = jitter == 1 ? wasY - jy : 0; const uint16_t moved[2] = { half(-float(speed) * kx + ox), half(oy) };
            for (unsigned y = 0; y < rh; ++y) for (unsigned x = 0; x < rw; ++x, mv += 2, ++z) { const float sx = (x + .5f - jx) * W / rw, sy = (y + .5f - jy) * H / rh, back = 1 / (1 + zoom) - 1; const bool in = nearer(sx, sy); const uint16_t still[2] = { half((pan + (sx - W * .5f) * back) * kx + ox), half((pany + (sy - H * .5f) * back) * ky + oy) }; memcpy(mv, in ? moved : still, 4); *z = in ? .2f : .01f + .05f * (y - jy) / rh; }
            OK(vkResetCommandBuffer(cmd, 0)); VkCommandBufferBeginInfo bi { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO }; OK(vkBeginCommandBuffer(cmd, &bi)); vkCmdResetQueryPool(cmd, times, 0, 2);
            const auto home = before ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_GENERAL, dst = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, read = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            auto fill = [&](const F5Image& to_, size_t offset, VkImageLayout last) { VkBufferImageCopy cp {}; cp.bufferOffset = offset; cp.imageSubresource = { to_.aspect, 0, 0, 1 }; cp.imageExtent = { to_.width, to_.height, 1 }; to(to_.image, VK_IMAGE_LAYOUT_UNDEFINED, dst, to_.aspect); vkCmdCopyBufferToImage(cmd, ub, to_.image, dst, 1, &cp); to(to_.image, dst, last, to_.aspect); };
            fill(colour, 0, home); fill(motion, inC, read); fill(depth, inC + inM, read);
            F5Seam s {}; s.size = sizeof s; s.before = finished ? 2 : before; s.instance = inst; s.gpu = gpu; s.device = d; s.cmd = cmd; s.colour = colour; s.depth = depth; if (nodepth) s.depth = {}; s.motion = motion; s.render[0] = rw; s.render[1] = rh; s.output[0] = w; s.output[1] = h; s.motionScale[0] = s.motionScale[1] = novectors || again ? 0 : 1; s.jitter[0] = jx; s.jitter[1] = jy; s.preExposure = 1; s.frameMs = 16.6f; s.createFlags = (finished ? 0 : 1) | 2 | (jitter == 1 ? 4 : 0) | 8; s.reset = reset; s.writesWithoutFormat = 1; snprintf(s.gpuName, 256, "%s", pr.deviceName); s.vendorId = pr.vendorID; s.deviceId = pr.deviceID; s.reconstruction = o.count("amd") ? 2 : 0;
            vkCmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, times, 0); F5Image rep {}; if (finished && !again) { s.before = 0; F5Image none {}; run(&s, &none); s.before = 2; } const int did = run(&s, &rep); vkCmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, times, 1);
            const VkImage src = did && before ? rep.image : colour.image; VkBufferImageCopy cp {}; cp.imageSubresource = { 1, 0, 0, 1 }; cp.imageExtent = { cw, ch, 1 }; to(src, home, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL); vkCmdCopyImageToBuffer(cmd, src, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, kb, 1, &cp); to(src, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, home);
            OK(vkEndCommandBuffer(cmd)); VkSubmitInfo si { VK_STRUCTURE_TYPE_SUBMIT_INFO }; si.commandBufferCount = 1; si.pCommandBuffers = &cmd; OK(vkQueueSubmit(q, 1, &si, VK_NULL_HANDLE)); OK(vkQueueWaitIdle(q));
            uint64_t t[2] {}; OK(vkGetQueryPoolResults(d, times, 0, 2, sizeof t, t, 8, VK_QUERY_RESULT_64_BIT | (o.count("dry") ? VK_QUERY_RESULT_PARTIAL_BIT : VK_QUERY_RESULT_WAIT_BIT))); if (i > 20) ms.push_back((t[1] - t[0]) * pr.limits.timestampPeriod * 1e-6);
            const auto* v = (const uint16_t*) back; for (size_t k = 0; k < size_t(cw) * ch * 4; ++k) bad += (v[k] & 0x7c00) == 0x7c00;
            if (i >= dump) for (const uint16_t* from : { (const uint16_t*) frame.data(), v }) { std::vector<uint16_t> flat(size_t(cw) * ch * 3); for (size_t k = 0; k < size_t(cw) * ch; ++k) for (int j = 0; j < 3; ++j) flat[3 * k + j] = code[from[4 * k + j]]; out.write((char*) flat.data(), flat.size() * 2); }
            char now[512] = ""; bench_status(so, now, sizeof now); if (said != now) { said = now; printf("%u: status \"%s\"\n", i, now); }
        }
        std::sort(ms.begin(), ms.end()); printf("frames %u gpu ms median %.3f p90 %.3f; nan/inf %zu; longest frame %.0f ms of wall time\n", frames, ms.empty() ? 0 : ms[ms.size() / 2], ms.empty() ? 0 : ms[ms.size() * 9 / 10], bad, slowest);
        vkDeviceWaitIdle(d); gone(d); size(64, 64); for (auto* i : { &colour, &motion, &depth }) { vkDestroyImageView(d, i->view, nullptr); vkDestroyImage(d, i->image, nullptr); } for (auto m : held) vkFreeMemory(d, m, nullptr);
        vkDestroyBuffer(d, ub, nullptr); vkDestroyBuffer(d, kb, nullptr); vkFreeMemory(d, um, nullptr); vkFreeMemory(d, km, nullptr); vkDestroyQueryPool(d, times, nullptr); vkDestroyCommandPool(d, pool, nullptr); vkDestroyDevice(d, nullptr); vkDestroyInstance(inst, nullptr);
    }
    puts("clean end"); fflush(stdout);
}
