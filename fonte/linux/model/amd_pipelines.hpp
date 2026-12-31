// SPDX-License-Identifier: GPL-3.0-only
// Immutable, device-local frame pipelines. Descriptor pools and their rings belong to individual passes.
#pragma once
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <vector>
#include <vulkan/vulkan.h>

struct AmdPipelines {
  VkDevice device{};
  VkDescriptorSetLayout bindings{};
  VkPipelineLayout layout{};
  std::array<VkPipeline, 13> shader{};
  uint32_t tokenBytes{};
  std::filesystem::path path;
  AmdPipelines() = default;
  AmdPipelines(const AmdPipelines &) = delete;
  ~AmdPipelines() {
    for (auto p : shader) if (p) vkDestroyPipeline(device, p, nullptr);
    if (layout) vkDestroyPipelineLayout(device, layout, nullptr);
    if (bindings) vkDestroyDescriptorSetLayout(device, bindings, nullptr);
  }
  // Slot 9 is the cheap specialization of the final composition. No LDS for the skin texture.
  static constexpr unsigned simple = 9;
  static constexpr unsigned side(unsigned slot) {
    if (slot == 3 || slot == simple) return 16;
    if (slot == 1 || slot == 4 || slot == 7 || slot == 8) return 8;
    return 0; // 64x1
  }

  bool make(uint32_t pushBytes) {
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    const auto bytes = f.tellg();
    if (!f || bytes < 20 || bytes % 4 || bytes > 16 * 1024 * 1024) return false;
    std::vector<uint32_t> spv(size_t(bytes) / 4);
    if (!f.seekg(0).read(reinterpret_cast<char *>(spv.data()), bytes) || spv[0] != 0x07230203) return false;
    VkDescriptorSetLayoutBinding b[4]{};
    for (uint32_t k = 0; k < 4; ++k)
      b[k] = {k, k == 1 ? VK_DESCRIPTOR_TYPE_STORAGE_IMAGE : VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr};
    VkDescriptorSetLayoutCreateInfo si{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    si.bindingCount = 4;
    si.pBindings = b;
    if (vkCreateDescriptorSetLayout(device, &si, nullptr, &bindings) != VK_SUCCESS) return false;
    const VkPushConstantRange range{VK_SHADER_STAGE_COMPUTE_BIT, 0, pushBytes};
    VkPipelineLayoutCreateInfo lc{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    lc.pushConstantRangeCount = 1;
    lc.pPushConstantRanges = &range;
    lc.setLayoutCount = 1;
    lc.pSetLayouts = &bindings;
    if (vkCreatePipelineLayout(device, &lc, nullptr, &layout) != VK_SUCCESS) return false;
    VkShaderModuleCreateInfo sm{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    sm.codeSize = size_t(bytes);
    sm.pCode = spv.data();
    VkShaderModule code{};
    if (vkCreateShaderModule(device, &sm, nullptr, &code) != VK_SUCCESS) return false;
    // RDNA 3 reads paired half tokens, RDNA 4 reads four FP8 tokens. Op 8 includes the final store.
    const VkSpecializationMapEntry entry[]{{0, 0, 4}, {1, 4, 4}, {2, 8, 4}, {3, 12, 4}};
    VkComputePipelineCreateInfo ci{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
    ci.layout = layout;
    bool ok = true;
    for (unsigned slot : {0u, 1u, 3u, 4u, 6u, 7u, 8u, simple, 10u, tokenBytes == 1 ? 11u : 12u}) {
      const unsigned block = side(slot);
      const uint32_t chosen[]{slot == simple ? 3u : slot, block ? block : 64u, block ? block : 1u, slot == 3};
      const VkSpecializationInfo which{4, entry, sizeof chosen, chosen};
      ci.stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_COMPUTE_BIT, code, "main", &which};
      if (vkCreateComputePipelines(device, VK_NULL_HANDLE, 1, &ci, nullptr, &shader[slot]) != VK_SUCCESS) {
        ok = false;
        break;
      }
    }
    vkDestroyShaderModule(device, code, nullptr);
    return ok;
  }
  // The cache lives until the host drains this device. Never run Vulkan destructors at process exit.
  static auto &cache() { static auto &c = *new std::vector<std::shared_ptr<AmdPipelines>>; return c; }
  static auto &mutex() { static std::mutex m; return m; }
  static void drop(VkDevice d) {
    std::lock_guard lock(mutex());
    std::erase_if(cache(), [d](auto &c) { return c->device == d; });
  }
  static std::shared_ptr<AmdPipelines> get(VkDevice d, const std::filesystem::path &file, uint32_t token, uint32_t pushBytes) {
    if (token != 1 && token != 2) return {};
    std::lock_guard lock(mutex());
    for (auto &p : cache()) if (p->device == d && p->path == file && p->tokenBytes == token) return p;
    auto p = std::make_shared<AmdPipelines>();
    p->device = d;
    p->tokenBytes = token;
    p->path = file;
    if (!p->make(pushBytes)) return {};
    cache().push_back(p);
    return p;
  }
};
