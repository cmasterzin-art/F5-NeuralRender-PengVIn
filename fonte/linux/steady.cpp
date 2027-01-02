// "Stability": linux/steady.comp on the finished picture. SPDX-License-Identifier: GPL-3.0-only
#include "pch.h"
#include <Logger.h>
#include "steady.h"
#include "gen/steady_spv.h"
#include "gen/superior_final_spv.h"
#include <chrono>

namespace DlssNr
{
bool SuperiorDetailViewsVk(VkImageView& motion, VkImageView& confidence, uint32_t width, uint32_t height);
}

namespace
{
struct Push { float scale[2], keep; int hdr, inverted, fresh; float white, sharp; };
struct Image { VkImage image {}; VkDeviceMemory memory {}; VkImageView view {}; };
constexpr unsigned kSets = 16;
struct State
{
    VkDevice d {}; VkSampler sampler {}; VkDescriptorSetLayout sets {}; VkPipelineLayout layout {}; VkPipeline pipe {}; VkDescriptorPool pool {}; VkDescriptorSet set[kSets] {};
    VkPipeline detail {}; bool triedDetail = false;
    Image held[2]; unsigned w = 0, h = 0, turn = 0; bool filled = false, failed = false; unsigned wait = 0, idle = 0; std::chrono::steady_clock::time_point at {};
} g;
void Free(Image& i) { if (i.view) vkDestroyImageView(g.d, i.view, nullptr); if (i.image) vkDestroyImage(g.d, i.image, nullptr); if (i.memory) vkFreeMemory(g.d, i.memory, nullptr); i = {}; }
#define OK(x) do { if (const VkResult e = (x)) { LOG_ERROR("stability: {} = {}", #x, (int) e); return false; } } while (0)
bool MakePipeline(const uint32_t* words, size_t bytes, VkPipeline& pipeline)
{
    VkShaderModuleCreateInfo mc { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO }; mc.codeSize = bytes; mc.pCode = words; VkShaderModule code; OK(vkCreateShaderModule(g.d, &mc, nullptr, &code));
    VkComputePipelineCreateInfo cc { VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO }; cc.layout = g.layout; cc.stage = { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_COMPUTE_BIT, code, "main", nullptr };
    const VkResult made = vkCreateComputePipelines(g.d, VK_NULL_HANDLE, 1, &cc, nullptr, &pipeline); vkDestroyShaderModule(g.d, code, nullptr); OK(made);
    return true;
}
bool Make(const F5Seam& s)
{
    g.d = s.device; VkSamplerCreateInfo sc { VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO }; sc.magFilter = sc.minFilter = VK_FILTER_LINEAR; sc.addressModeU = sc.addressModeV = sc.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    OK(vkCreateSampler(g.d, &sc, nullptr, &g.sampler)); VkDescriptorSetLayoutBinding b[5] {};
    for (unsigned i = 0; i < 5; ++i) b[i] = { i, i < 4 ? VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER : VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr };
    VkDescriptorSetLayoutCreateInfo lc { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO }; lc.bindingCount = 5; lc.pBindings = b; OK(vkCreateDescriptorSetLayout(g.d, &lc, nullptr, &g.sets));
    const VkPushConstantRange range { VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(Push) }; VkPipelineLayoutCreateInfo pc { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO }; pc.setLayoutCount = 1; pc.pSetLayouts = &g.sets; pc.pushConstantRangeCount = 1; pc.pPushConstantRanges = &range; OK(vkCreatePipelineLayout(g.d, &pc, nullptr, &g.layout));
    if (!MakePipeline(steady_spv, sizeof steady_spv, g.pipe)) return false;
    const VkDescriptorPoolSize sizes[] { { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 4 * kSets }, { VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, kSets } }; VkDescriptorPoolCreateInfo po { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO }; po.maxSets = kSets; po.poolSizeCount = 2; po.pPoolSizes = sizes; OK(vkCreateDescriptorPool(g.d, &po, nullptr, &g.pool));
    VkDescriptorSetLayout all[kSets]; std::fill(all, all + kSets, g.sets); VkDescriptorSetAllocateInfo ai { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO }; ai.descriptorPool = g.pool; ai.descriptorSetCount = kSets; ai.pSetLayouts = all; OK(vkAllocateDescriptorSets(g.d, &ai, g.set));
    return true;
}
bool Hold(const F5Seam& s)
{
    if (g.w == s.colour.width && g.h == s.colour.height) return true;
    if (g.w) vkDeviceWaitIdle(g.d); // as the executor does for a new size
    g.w = g.h = 0; g.filled = false; VkPhysicalDeviceMemoryProperties mem; vkGetPhysicalDeviceMemoryProperties(s.gpu, &mem);
    for (auto& i : g.held)
    {
        Free(i); VkImageCreateInfo c { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO }; c.imageType = VK_IMAGE_TYPE_2D; c.format = VK_FORMAT_R16G16B16A16_SFLOAT; c.extent = { s.colour.width, s.colour.height, 1 }; c.mipLevels = c.arrayLayers = 1; c.samples = VK_SAMPLE_COUNT_1_BIT; c.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        OK(vkCreateImage(g.d, &c, nullptr, &i.image)); VkMemoryRequirements r; vkGetImageMemoryRequirements(g.d, i.image, &r); VkMemoryAllocateInfo a { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO }; a.allocationSize = r.size;
        for (uint32_t k = 0; k < mem.memoryTypeCount; ++k) if ((r.memoryTypeBits >> k & 1) && (mem.memoryTypes[k].propertyFlags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)) { a.memoryTypeIndex = k; break; }
        OK(vkAllocateMemory(g.d, &a, nullptr, &i.memory)); OK(vkBindImageMemory(g.d, i.image, i.memory, 0)); VkImageViewCreateInfo v { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO }; v.image = i.image; v.viewType = VK_IMAGE_VIEW_TYPE_2D; v.format = c.format; v.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 }; OK(vkCreateImageView(g.d, &v, nullptr, &i.view));
    }
    g.w = s.colour.width; g.h = s.colour.height; return true;
}
}

void F5Steady::Drop()
{
    if (!g.d) return;
    for (auto& i : g.held) Free(i);
    if (g.detail) vkDestroyPipeline(g.d, g.detail, nullptr);
    vkDestroyDescriptorPool(g.d, g.pool, nullptr); vkDestroyPipeline(g.d, g.pipe, nullptr); vkDestroyPipelineLayout(g.d, g.layout, nullptr); vkDestroyDescriptorSetLayout(g.d, g.sets, nullptr); vkDestroySampler(g.d, g.sampler, nullptr); g = {};
}

bool F5Steady::Run(const F5Seam& s, float keep, float white, bool sharp, bool cut)
{
    if (keep <= 0) { g.filled = false; if (g.w && ++g.idle > 600) { for (auto& i : g.held) Free(i); g.w = g.h = 0; } return false; } // long unused: no frame in flight reads them
    g.idle = 0;
    if (g.failed || !s.motion.view || !s.depth.view) return false;
    if (!g.d && !Make(s)) { LOG_ERROR("stability is off for this session"); g.failed = true; return false; }
    if (g.wait && g.wait--) return false;
    if (!Hold(s)) { LOG_WARN("stability has no memory for its pictures; it is tried again shortly"); for (auto& i : g.held) Free(i); g.w = g.h = 0; g.wait = 300; return false; }
    const auto now = std::chrono::steady_clock::now(); const bool still = !s.motionScale[0] && !s.motionScale[1], fresh = !g.filled || s.reset || cut || still || now - g.at > std::chrono::milliseconds(300); g.at = now; // still: the host had no vectors for this picture and says so with a scale of zero
    const auto &last = g.held[g.turn & 1], &next = g.held[~g.turn & 1]; const VkDescriptorSet set = g.set[g.turn++ % kSets];
    constexpr auto general = VK_IMAGE_LAYOUT_GENERAL, read = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    auto turn = [&](VkImage i, VkImageLayout from, VkImageLayout to)
    {
        const VkImageMemoryBarrier b { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, nullptr, VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT, VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT, from, to, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, i, { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } };
        vkCmdPipelineBarrier(s.cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr, 0, nullptr, 1, &b);
    };
    // Only Superior Scaling's Detail uses the second pipeline. Its guide and
    // age replace the two usual inputs without any extra image or dispatch.
    VkImageView motion = s.motion.view, depth = s.depth.view;
    if (sharp && !g.triedDetail)
    {
        g.triedDetail = true;
        if (!MakePipeline(superior_final_spv, sizeof superior_final_spv, g.detail))
            LOG_WARN("Superior Scaling: Detail will use the standard final stability pass");
    }
    const bool detail = sharp && g.detail && DlssNr::SuperiorDetailViewsVk(motion, depth, g.w, g.h);
    const VkDescriptorImageInfo images[] { { g.sampler, s.colour.view, general }, { g.sampler, last.view, general }, { g.sampler, motion, read }, { g.sampler, depth, read }, { {}, next.view, general } }; VkWriteDescriptorSet w[5] {};
    for (unsigned i = 0; i < 5; ++i) { w[i] = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET }; w[i].dstSet = set; w[i].dstBinding = i; w[i].descriptorCount = 1; w[i].descriptorType = i < 4 ? VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER : VK_DESCRIPTOR_TYPE_STORAGE_IMAGE; w[i].pImageInfo = &images[i]; }
    vkUpdateDescriptorSets(g.d, 5, w, 0, nullptr);
    // Each barrier alone drains the card, and on AMD one that names a write may empty its L2 cache: one ahead of the pass, one behind it, one behind the copy.
    // The two pictures stay in the general layout; turned from nothing every frame, their compression would be set up anew every time.
    if (!g.filled) for (const auto& i : g.held) turn(i.image, VK_IMAGE_LAYOUT_UNDEFINED, general);
    turn(s.colour.image, general, general);
    const Push push { { s.motionScale[0] / s.render[0], s.motionScale[1] / s.render[1] }, std::min(keep, 1.f) * .92f, int(s.createFlags & 1), int(s.createFlags >> 3 & 1), fresh, std::isfinite(white) && white > 0 ? white : 1.f, detail ? 1.f : 0.f };
    vkCmdBindPipeline(s.cmd, VK_PIPELINE_BIND_POINT_COMPUTE, detail ? g.detail : g.pipe); vkCmdBindDescriptorSets(s.cmd, VK_PIPELINE_BIND_POINT_COMPUTE, g.layout, 0, 1, &set, 0, nullptr); vkCmdPushConstants(s.cmd, g.layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof push, &push);
    vkCmdDispatch(s.cmd, (g.w + 7) / 8, (g.h + 7) / 8, 1);
    // Of that picture alone: on AMD a picture's write is known to be in L2 already, where the same words about all memory empty it
    const VkImageMemoryBarrier made { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, nullptr, VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_SHADER_READ_BIT, general, general, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, next.image, { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 } }; // the copy now, the next frame's pass later
    vkCmdPipelineBarrier(s.cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 0, nullptr, 0, nullptr, 1, &made);
    if (s.colour.format == VK_FORMAT_R16G16B16A16_SFLOAT) // a copy also runs on a queue without graphics
    {
        VkImageCopy same {}; same.srcSubresource = same.dstSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }; same.extent = { g.w, g.h, 1 };
        vkCmdCopyImage(s.cmd, next.image, general, s.colour.image, general, 1, &same);
    }
    else
    {
    VkImageBlit whole {}; whole.srcSubresource = whole.dstSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }; whole.srcOffsets[1] = whole.dstOffsets[1] = { int(g.w), int(g.h), 1 };
    vkCmdBlitImage(s.cmd, next.image, general, s.colour.image, general, 1, &whole, VK_FILTER_NEAREST);
    }
    turn(s.colour.image, general, general);
    if (!g.filled) LOG_INFO("stability {:.2f} runs on the host's picture, {}x{}", keep, g.w, g.h);
    g.filled = true; return true;
}
