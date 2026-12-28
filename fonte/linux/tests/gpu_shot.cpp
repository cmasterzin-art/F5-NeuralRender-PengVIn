// The original executor on the real GPU, without the game: gpu_shot <so> <w> <h> <rw> <rh> <in.rgb24> <out.rgb24> <frames> [before|finished]
// A linear HDR picture that pans 2 px a frame goes through pengvin_f5_upscale_v1 as the host would send it.
#include <cmath>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <fstream>
#include <vector>
#include "f5_seam.h"
#define OK(x) do { VkResult e = (x); if (e) { fprintf(stderr, "%s = %d\n", #x, e); return 1; } } while (0)
static uint16_t half(float x) { uint32_t b; memcpy(&b, &x, 4); if (x < 6.1e-5f) return uint16_t(x * 16777216.f + .5f); return uint16_t(((b >> 13) & 0x3ff) | (((b >> 23) - 112) << 10)); }
static float unhalf(uint16_t v) { if (v & 0x8000) return 0; if (v < 1024) return v / 16777216.f; uint32_t b = ((v & 0x3ffu) << 13) | (((v >> 10 & 31) + 112u) << 23); float x; memcpy(&x, &b, 4); return x; }
int main(int n, char** a)
{
    if (n < 9) return 2; const unsigned w = atoi(a[2]), h = atoi(a[3]), rw = atoi(a[4]), rh = atoi(a[5]), frames = atoi(a[8]); const bool finished = n > 9 && !strcmp(a[9], "finished"), before = n > 9 && !finished; const unsigned cw = before ? rw : w, ch = before ? rh : h;
    VkApplicationInfo app { VK_STRUCTURE_TYPE_APPLICATION_INFO }; app.apiVersion = VK_API_VERSION_1_3; VkInstanceCreateInfo ic { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO }; ic.pApplicationInfo = &app; VkInstance inst; OK(vkCreateInstance(&ic, nullptr, &inst));
    uint32_t c = 1; VkPhysicalDevice gpu {}; vkEnumeratePhysicalDevices(inst, &c, &gpu); if (!gpu) return 3; VkPhysicalDeviceProperties pr; vkGetPhysicalDeviceProperties(gpu, &pr); printf("device %s\n", pr.deviceName);
    float one = 1; VkDeviceQueueCreateInfo qc { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO }; qc.queueCount = 1; qc.pQueuePriorities = &one;
    VkPhysicalDeviceVulkan12Features f12 { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES }; f12.bufferDeviceAddress = VK_TRUE; VkPhysicalDeviceFeatures2 f { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &f12 }; f.features.shaderStorageImageWriteWithoutFormat = f.features.shaderStorageImageReadWithoutFormat = VK_TRUE;
    const char* ext[] = { "VK_NVX_binary_import", "VK_NVX_image_view_handle" }; VkDeviceCreateInfo dc { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, &f }; dc.queueCreateInfoCount = 1; dc.pQueueCreateInfos = &qc; dc.enabledExtensionCount = 2; dc.ppEnabledExtensionNames = ext; VkDevice d; OK(vkCreateDevice(gpu, &dc, nullptr, &d));
    VkQueue q; vkGetDeviceQueue(d, 0, 0, &q); VkPhysicalDeviceMemoryProperties mem; vkGetPhysicalDeviceMemoryProperties(gpu, &mem);
    auto alloc = [&](VkMemoryRequirements r, unsigned want) { VkMemoryAllocateInfo i { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO }; i.allocationSize = r.size; for (uint32_t k = 0; k < mem.memoryTypeCount; ++k) if ((r.memoryTypeBits >> k & 1) && (mem.memoryTypes[k].propertyFlags & want) == want) { i.memoryTypeIndex = k; break; } VkDeviceMemory m {}; vkAllocateMemory(d, &i, nullptr, &m); return m; };
    auto image = [&](VkFormat fmt, unsigned iw, unsigned ih) { const bool z = fmt == VK_FORMAT_D32_SFLOAT; const VkImageAspectFlags aspect = z ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT; VkImageCreateInfo i { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO }; i.imageType = VK_IMAGE_TYPE_2D; i.format = fmt; i.extent = { iw, ih, 1 }; i.mipLevels = i.arrayLayers = 1; i.samples = VK_SAMPLE_COUNT_1_BIT; i.usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | (z ? VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT : VK_IMAGE_USAGE_STORAGE_BIT); F5Image o { {}, {}, fmt, aspect, iw, ih }; vkCreateImage(d, &i, nullptr, &o.image); VkMemoryRequirements r; vkGetImageMemoryRequirements(d, o.image, &r); vkBindImageMemory(d, o.image, alloc(r, 1), 0); VkImageViewCreateInfo v { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO }; v.image = o.image; v.viewType = VK_IMAGE_VIEW_TYPE_2D; v.format = fmt; v.subresourceRange = { aspect, 0, 1, 0, 1 }; vkCreateImageView(d, &v, nullptr, &o.view); return o; };
    F5Image colour = image(VK_FORMAT_R16G16B16A16_SFLOAT, cw, ch), motion = image(VK_FORMAT_R16G16_SFLOAT, rw, rh), depth = image(VK_FORMAT_D32_SFLOAT, rw, rh);
    const unsigned pan = 2, wide = cw + pan * frames; const size_t inSize = size_t(wide) * ch * 8, outSize = size_t(cw) * ch * 8;
    VkBufferCreateInfo bc { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO }; bc.size = inSize + outSize; bc.usage = 3; VkBuffer buf; OK(vkCreateBuffer(d, &bc, nullptr, &buf)); VkMemoryRequirements r; vkGetBufferMemoryRequirements(d, buf, &r); auto bm = alloc(r, 6); OK(vkBindBufferMemory(d, buf, bm, 0)); char* map; OK(vkMapMemory(d, bm, 0, VK_WHOLE_SIZE, 0, (void**) &map));
    std::vector<uint8_t> raw(size_t(w) * h * 3); if (!std::ifstream(a[6], std::ios::binary).read((char*) raw.data(), raw.size())) return 4;
    for (unsigned y = 0; y < ch; ++y) for (unsigned x = 0; x < wide; ++x) { unsigned px = (x * w / cw) % (2 * w); if (px >= w) px = 2 * w - 1 - px; const uint8_t* s = &raw[(size_t(y * h / ch) * w + px) * 3]; auto* o = (uint16_t*) map + (size_t(y) * wide + x) * 4; for (int k = 0; k < 3; ++k) { float v = s[k] / 255.f; if (!finished) v = v <= .04045f ? v / 12.92f : std::pow((v + .055f) / 1.055f, 2.4f); o[k] = half(v); } o[3] = half(1.f); }
    void* so = dlopen(a[1], RTLD_NOW); if (!so) { puts(dlerror()); return 5; } auto run = (decltype(&pengvin_f5_upscale_v1)) dlsym(so, "pengvin_f5_upscale_v1"); auto gone = (decltype(&pengvin_f5_device_gone_v1)) dlsym(so, "pengvin_f5_device_gone_v1");
    VkCommandPoolCreateInfo pc { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO }; pc.flags = 2; VkCommandPool pool; OK(vkCreateCommandPool(d, &pc, nullptr, &pool)); VkCommandBufferAllocateInfo ca { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO }; ca.commandPool = pool; ca.commandBufferCount = 1; VkCommandBuffer cmd; OK(vkAllocateCommandBuffers(d, &ca, &cmd));
    VkQueryPoolCreateInfo qi { VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO }; qi.queryType = VK_QUERY_TYPE_TIMESTAMP; qi.queryCount = 2; VkQueryPool times; OK(vkCreateQueryPool(d, &qi, nullptr, &times));
    auto to = [&](VkImage i, VkImageLayout x, VkImageLayout y, VkImageAspectFlags aspect = 1) { VkImageMemoryBarrier m { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER }; m.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT; m.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT; m.oldLayout = x; m.newLayout = y; m.image = i; m.subresourceRange = { aspect, 0, 1, 0, 1 }; vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr, 0, nullptr, 1, &m); };
    double sum = 0, worst = 0; unsigned timed = 0, replacedCount = 0;
    for (unsigned i = 0; i < frames; ++i)
    {
        vkResetCommandBuffer(cmd, 0); VkCommandBufferBeginInfo bi { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO }; OK(vkBeginCommandBuffer(cmd, &bi)); vkCmdResetQueryPool(cmd, times, 0, 2);
        VkBufferImageCopy cp {}; cp.imageSubresource = { 1, 0, 0, 1 }; cp.imageExtent = { cw, ch, 1 }; cp.bufferRowLength = wide; cp.bufferOffset = size_t(pan) * i * 8;
        const auto home = before ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_GENERAL; to(colour.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL); vkCmdCopyBufferToImage(cmd, buf, colour.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &cp); to(colour.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, home);
        if (!i)
        {
            VkClearColorValue v {}; v.float32[0] = float(pan) * rw / cw; VkImageSubresourceRange all { 1, 0, 1, 0, 1 }; to(motion.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL); vkCmdClearColorImage(cmd, motion.image, VK_IMAGE_LAYOUT_GENERAL, &v, 1, &all); to(motion.image, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
            VkClearDepthStencilValue z { .02f, 0 }; all.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT; to(depth.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, 2); vkCmdClearDepthStencilImage(cmd, depth.image, VK_IMAGE_LAYOUT_GENERAL, &z, 1, &all); to(depth.image, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, 2);
        }
        F5Seam s {}; s.size = sizeof s; s.before = finished ? 2 : before; s.instance = inst; s.gpu = gpu; s.device = d; s.cmd = cmd; s.colour = colour; s.depth = depth; s.motion = motion; s.render[0] = rw; s.render[1] = rh; s.output[0] = w; s.output[1] = h; s.motionScale[0] = s.motionScale[1] = 1; s.preExposure = 1; s.frameMs = 16.6f; s.createFlags = (finished ? 0 : 1) | 2 | 8; s.reset = i == 0; s.writesWithoutFormat = 1; snprintf(s.gpuName, 256, "%s", pr.deviceName); s.vendorId = pr.vendorID; s.deviceId = pr.deviceID;
        vkCmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, times, 0); F5Image rep {}; if (finished) { s.before = 0; F5Image none {}; const VkImage keep = s.colour.image; run(&s, &none); if (keep != s.colour.image) return 6; s.before = 2; } const int did = run(&s, &rep); replacedCount += did; vkCmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, times, 1);
        if (i + 1 == frames) { VkImage src = did && !finished ? rep.image : colour.image; cp.bufferRowLength = 0; cp.bufferOffset = inSize; to(src, home, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL); vkCmdCopyImageToBuffer(cmd, src, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buf, 1, &cp); to(src, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, home); }
        OK(vkEndCommandBuffer(cmd)); VkSubmitInfo si { VK_STRUCTURE_TYPE_SUBMIT_INFO }; si.commandBufferCount = 1; si.pCommandBuffers = &cmd; OK(vkQueueSubmit(q, 1, &si, VK_NULL_HANDLE)); OK(vkQueueWaitIdle(q));
        uint64_t t[2]; OK(vkGetQueryPoolResults(d, times, 0, 2, sizeof t, t, 8, VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT)); const double ms = (t[1] - t[0]) * pr.limits.timestampPeriod * 1e-6; if (i > 20) { sum += ms; worst = std::max(worst, ms); ++timed; }
    }
    std::vector<uint8_t> out(size_t(cw) * ch * 3); double diff = 0; size_t bad = 0; const unsigned off = pan * (frames - 1);
    for (size_t i = 0; i < size_t(cw) * ch; ++i) { const auto* s = (uint16_t*) (map + inSize) + 4 * i; const auto* o = (uint16_t*) map + (i / cw * wide + i % cw + off) * 4; for (int k = 0; k < 3; ++k) { if ((s[k] & 0x7c00) == 0x7c00) ++bad; float v = unhalf(s[k]), u = unhalf(o[k]); auto e = [&](float z) { return finished ? z : z <= .0031308f ? z * 12.92f : 1.055f * std::pow(z, 1 / 2.4f) - .055f; }; diff += std::fabs(e(v) - e(u)); out[3 * i + k] = uint8_t(std::clamp(e(v), 0.f, 1.f) * 255.f + .5f); } }
    std::ofstream(a[7], std::ios::binary).write((char*) out.data(), out.size()); printf("frames %u replaced %u gpu %.2f ms mean %.2f worst; mean change vs input %.5f; nan/inf %zu\n", frames, replacedCount, timed ? sum / timed : 0, worst, diff / (3.0 * cw * ch), bad);
    vkDeviceWaitIdle(d); gone(d); vkDestroyCommandPool(d, pool, nullptr); vkDestroyDevice(d, nullptr); puts("clean end");
}
