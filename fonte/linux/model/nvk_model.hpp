// SPDX-License-Identifier: GPL-3.0-only
// The local neural provider: PTX kernels and one Vulkan shader over the tensors of the DLL's two networks, CC_SMALL_FP8 (Preset B, `data`) and
// WEIGHTS_HT (Preset A, `data-a`). Picture in, the model's picture out.
// The network runs on the whole picture at the size the executor asks for, sees its own last answer moved along the motion vectors, and says for every
// pixel how much of it to keep: that is what holds the picture still. gen.py writes the kernels, planner.hpp lays them out, frame.comp does the rest.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <string>
#include <vector>
#include <vulkan/vulkan.h>
#include "planner.hpp"
#include "../f5_memory.h"
#define OK(x)                                                                  \
  do {                                                                         \
    VkResult result = (x);                                                     \
    if (result != VK_SUCCESS) {                                                \
      fprintf(stderr, "%s: %d\n", #x, result);                                 \
      return 1;                                                                \
    }                                                                          \
  } while (0)
#define PROC(name)                                                             \
  name = (PFN_##name)vkGetDeviceProcAddr(d, #name);                            \
  if (!name)                                                                   \
  return 2
struct F5Motion { VkImage image{}; VkFormat format{}; unsigned width{}, height{}, baseX{}, baseY{}; float scale[2]{}; };

// A buffer in video memory, addressed in words; `seen`: the CPU can write it.
struct Memory {
  VkDevice d{}; VkBuffer buf{}; VkDeviceMemory m{}; uint32_t *host{}; VkDeviceAddress p{};
  int make(VkDevice device, VkPhysicalDevice gpu, uint64_t words, bool seen = true) {
    d = device;
    VkBufferCreateInfo bc{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bc.size = words * 4;
    bc.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    OK(vkCreateBuffer(d, &bc, nullptr, &buf));
    VkMemoryRequirements req; vkGetBufferMemoryRequirements(d, buf, &req);
    VkPhysicalDeviceMemoryProperties mem; vkGetPhysicalDeviceMemoryProperties(gpu, &mem);
    const unsigned flags = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT | (seen ? VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT : 0);
    uint32_t k = 0;
    while (k < mem.memoryTypeCount && !((req.memoryTypeBits >> k & 1) && (mem.memoryTypes[k].propertyFlags & flags) == flags)) ++k;
    if (k == mem.memoryTypeCount) return 3;
    OK(F5Memory::Take(d, req.size, k, &m)); // no alignment beyond the memory's own: every block starts one
    OK(vkBindBufferMemory(d, buf, m, 0));
    if (seen) OK(vkMapMemory(d, m, 0, VK_WHOLE_SIZE, 0, (void **)&host));
    VkBufferDeviceAddressInfo bi{VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO, nullptr, buf};
    p = vkGetBufferDeviceAddress(d, &bi);
    return p ? 0 : 4;
  }
  Memory() = default;
  Memory(const Memory &) = delete;
  ~Memory() { if (host) vkUnmapMemory(d, m); if (buf) vkDestroyBuffer(d, buf, nullptr); if (m) F5Memory::Give(d, m); }
};
// The network's constants and working memory, one for up to three passes. A run needs the working memory to itself. Cut in
// slices it takes that many frames, so the passes take turns: with N of them each gets a new answer about every
// N * slices frames and follows the motion vectors in between. Uncut, every pass runs in every frame.
// The weights, one copy per device for every size and pass.
struct WeightsOf : Memory {};
// One size of the network: its layout, index tables and working memory, shared by the passes of that size, which run one after the other.
struct Sized {
  Planner plan; Memory tables, work, skin; bool noise = false; int turn = 0; bool skinHeld = false; float structure = 1; // skin: the tokens of the first pass's mask, which every pass follows
  std::unique_ptr<Memory> guides; uint64_t guideWords = 0; // this frame's motion, then its depth: as large as they come, made when they do
  std::vector<std::pair<std::unique_ptr<Memory>, int>> old; // outgrown ones, for as many more runs as the card may still be reading them
  bool room(VkDevice d, VkPhysicalDevice gpu, uint64_t words) {
    std::erase_if(old, [](auto &o) { return --o.second < 0; });
    if (words <= guideWords) return true;
    if (guides) old.emplace_back(std::move(guides), 32);
    guides = std::make_unique<Memory>(); guideWords = guides->make(d, gpu, words, false) ? 0 : words;
    if (!guideWords) guides.reset();
    return guideWords != 0;
  }
  Sized(const Net::Model &model, int w, int h) : plan(model, w, h) {}
};
struct Relay {
  static uint32_t half2(float a, float b) { // two values that binary16 holds exactly
    const _Float16 v[2] = {_Float16(a), _Float16(b)}; uint32_t u; memcpy(&u, v, 4); return u;
  }
  static bool run(const std::vector<Planner::Blob> &blobs, const std::vector<uint32_t> &data, uint32_t *out) {
    for (auto &b : blobs) {
      const unsigned K = b.K, N = b.N; const uint64_t need = b.kind == Planner::Weights ? uint64_t(K) * N / 4 : b.kind == Planner::Floats16 || b.kind == Planner::Halves16 ? uint64_t(K) * N : K;
      if (b.from + need > data.size()) return false;
      uint32_t *to = out + b.to; const uint32_t *from = &data[b.from];
      switch (b.kind) {
        case Planner::Weights: // [pair of 8 columns][32 k][lane][column][4 of the first 16 k in the order the tiles hold them, 4 of the last 16]
          for (unsigned j = 0; j < N / 8; ++j) for (unsigned c = 0; c < K / 32; ++c) for (unsigned l = 0; l < 32; ++l) for (unsigned s = 0; s < 8; ++s)
            ((uint8_t *)to)[(size_t(j / 2) * (K / 32) + c) * 512 + l * 16 + (j & 1) * 8 + s] = ((const uint8_t *)from)[size_t(8 * j + (l >> 2)) * K + c * 32 + (s >> 2) * 16 + 8 * ((s & 3) >> 1) + 2 * (l & 3) + (s & 1)];
          break;
        case Planner::Gains: // binary16, [32 channels][q][j]
          for (unsigned c = 0; c < K / 32; ++c) for (unsigned q = 0; q < 4; ++q) for (unsigned j = 0; j < 4; ++j) { float v[2]; memcpy(v, from + c * 32 + j * 8 + q * 2, 8); to[c * 16 + q * 4 + j] = half2(v[0], v[1]); }
          break;
        case Planner::Floats16: // [q][j][2 columns][K]
          for (unsigned q = 0; q < 4; ++q) for (unsigned j = 0; j < 4; ++j) for (unsigned o = 0; o < 2; ++o) memcpy(to + ((q * 4 + j) * 2 + o) * K, from + (j * 8 + q * 2 + o) * K, K * 4);
          break;
        case Planner::Halves16: // binary16, [8 columns][lane][k 2q 2q+1, 8+2q 9+2q], as mma.m16n8k16 wants them
          for (unsigned j = 0; j < N / 8; ++j) for (unsigned l = 0; l < 32; ++l) for (unsigned s = 0; s < 2; ++s) { float v[2]; memcpy(v, from + (8 * j + l / 4) * K + 8 * s + 2 * (l & 3), 8); if (float(_Float16(v[0])) != v[0] || float(_Float16(v[1])) != v[1]) return false; to[j * 64 + l * 2 + s] = half2(v[0], v[1]); }
          break;
        case Planner::Bias:
          for (unsigned i = 0; i < K / 2; ++i) { float v[2]; memcpy(v, from + 2 * i, 8); if (float(_Float16(v[0])) != v[0] || float(_Float16(v[1])) != v[1]) return false; to[i] = half2(v[0], v[1]); }
          break;
        case Planner::Copy: memcpy(to, from, K * 4ull); break;
      }
    }
    return true;
  }
};
struct Backend {
  // Set by the owner before init
  VkDevice d{}; VkPhysicalDevice gpu{}; unsigned sceneW{}, sceneH{}, scale{}; bool large = false; // large: Preset A's network
  // Before each record: the guides, whose pictures have at most guideMost words (motion) and depthMost (depth)
  F5Motion mv{};
  struct Depth { VkImage image{}; VkFormat format{}; unsigned width{}, height{}, baseX{}, baseY{}; bool inverted{}; } depth;
  uint64_t guideMost{}, depthMost{};
  unsigned long long serial = 0, completed = 0;
  struct Tuning { float intensity = 1, structure = 1, tone = 1, skin = -1; int style = 0; bool mask = true; };
  // The skin mask of the network's own numbers. first: this pass reads it; last: the picture that goes back, where strengths above 1, the texture and the preview belong.
  struct Skin { bool on = false, show = false, first = true, last = true; float memory = 0, detail = 1, colour = 1, restDetail = 1, restColour = 1, texture = 0, calm = 0, soft = 0, softRadius = 11, softDetail = .6f, softRed = 1; bool region = false; float toneSkin = 1, structureSkin = 1; } skin; // region: the tuning is for all but skin, which has its own two values; softRadius: at 1152 lines
  bool rests = false; // the blocks at the bottom run every other frame (upstream's "Reuse bottleneck")
  float told = 1; // how much of its last answer the network is told
  struct Picture { VkImage image; VkImageLayout layout; };

  ~Backend() {
    if (!d) return;
    for (auto f : kernels) if (f) vkDestroyCuFunctionNVX(d, f, nullptr);
    if (cuModule) vkDestroyCuModuleNVX(d, cuModule, nullptr);
    if (shader) vkDestroyPipeline(d, shader, nullptr);
    if (code) vkDestroyShaderModule(d, code, nullptr);
    if (layout) vkDestroyPipelineLayout(d, layout, nullptr);
    if (prof.pool) vkDestroyQueryPool(d, prof.pool, nullptr);
    fprintf(stderr, "F5-NVK end frames=%llu complete=%llu resets=%llu\n", serial, completed, resets);
  }
  // The weights stay through a change of size or passes; the owner drops them when F5 is off.
  static inline auto &store = *new std::array<std::shared_ptr<WeightsOf>, 2>; // Preset B's, Preset A's; never destroyed: at exit the device is already gone
  static void forget() { store[0].reset(); store[1].reset(); }
  int init(const std::filesystem::path &root) try {
    VkPhysicalDeviceProperties props; vkGetPhysicalDeviceProperties(gpu, &props);
    // GeForce RTX 50 (Blackwell, sm_120) and RTX 40 (Ada, sm_89): the same kernels, compiled for each
    const bool blackwell = strstr(props.deviceName, "NVK GB20"), ada = strstr(props.deviceName, "NVK AD10");
    if (!blackwell && !ada) return 2;
    // One build only: `plan` carries this host's number, the checksum of every other file and the output's fourth row.
    struct { uint32_t magic, build; uint64_t sums[4]; float fourth[32]; } set;
    if (!std::ifstream(root / "plan", std::ios::binary).read((char *)&set, sizeof set) || set.magic != 0x4e463546 || set.build != Net::build) { fprintf(stderr, "F5-NVK: the model folder's plan is not of this build (%08x)\n", Net::build); return 2; }
    uint64_t sum = set.sums[0];
    if (large) { // Preset A's own: the checksum of `data-a` and its output's fourth row
      struct { uint32_t magic, build; uint64_t sum; float fourth[32]; } a;
      if (!std::ifstream(root / "plan-a", std::ios::binary).read((char *)&a, sizeof a) || a.magic != set.magic || a.build != Net::build) { fprintf(stderr, "F5-NVK: Preset A's plan is not of this build (%08x)\n", Net::build); return 8; }
      sum = a.sum; memcpy(set.fourth, a.fourth, sizeof a.fourth);
    }
    set.sums[0] = sum;
    auto whole = [&](int k, const char *name, std::vector<uint32_t> &to, size_t &bytes) {
      std::error_code e; bytes = std::filesystem::file_size(root / name, e); if (e || !bytes) return false;
      to.resize((bytes + 3) / 4); std::ifstream file(root / name, std::ios::binary);
      if (file.read((char *)to.data(), bytes) && digest(to.data(), bytes) == set.sums[k]) return true;
      fprintf(stderr, "F5-NVK: %s is not of this build (%08x)\n", name, Net::build); return false;
    };
    std::vector<uint32_t> cubin, spv; size_t cubinBytes, spvBytes;
    if (!whole(blackwell ? 1 : 3, blackwell ? "g.cubin" : "g89.cubin", cubin, cubinBytes) || !whole(2, "frame.spv", spv, spvBytes)) return 2;
    prof.on = getenv("F5_PROF");
    PROC(vkCreateCuModuleNVX); PROC(vkCreateCuFunctionNVX); PROC(vkCmdCuLaunchKernelNVX); PROC(vkDestroyCuFunctionNVX); PROC(vkDestroyCuModuleNVX);
    VkCuModuleCreateInfoNVX mi{VK_STRUCTURE_TYPE_CU_MODULE_CREATE_INFO_NVX, nullptr, cubinBytes, cubin.data()};
    OK(vkCreateCuModuleNVX(d, &mi, nullptr, &cuModule));
    for (auto &k : Net::kernels) { VkCuFunctionCreateInfoNVX fi{VK_STRUCTURE_TYPE_CU_FUNCTION_CREATE_INFO_NVX, nullptr, cuModule, k.name}; kernels.push_back(nullptr); OK(vkCreateCuFunctionNVX(d, &fi, nullptr, &kernels.back())); }
    VkPushConstantRange range{VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(Push)}; VkPipelineLayoutCreateInfo lc{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO}; lc.pushConstantRangeCount = 1; lc.pPushConstantRanges = &range;
    OK(vkCreatePipelineLayout(d, &lc, nullptr, &layout));
    VkShaderModuleCreateInfo sm{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO}; sm.codeSize = spvBytes; sm.pCode = spv.data(); OK(vkCreateShaderModule(d, &sm, nullptr, &code));
    VkComputePipelineCreateInfo ci{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO}; ci.layout = layout; ci.stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_COMPUTE_BIT, code, "main", nullptr};
    OK(vkCreateComputePipelines(d, VK_NULL_HANDLE, 1, &ci, nullptr, &shader));

    static std::vector<std::weak_ptr<Sized>> sizes; 
    std::erase_if(sizes, [](auto &a) { return a.expired(); });
    for (auto &weak : sizes) if (auto s = weak.lock(); s && s->tables.d == d && &s->plan.net == &model() && s->plan.valid.w == int(sceneW) && s->plan.valid.h == int(sceneH)) net = s;
    if (!net) {
      auto fresh = std::make_shared<Sized>(model(), sceneW, sceneH); const auto &p = fresh->plan;
      if (int e = fresh->tables.make(d, gpu, p.noise + 2ull * p.field.w * p.field.h)) return e;
      if (int e = fresh->work.make(d, gpu, p.work, false)) return e;
      if (int e = fresh->skin.make(d, gpu, 4ull * p.cols * p.rows, false)) return e;
      memcpy(fresh->tables.host, p.tables.data(), p.tables.size() * 4); net = fresh; sizes.push_back(net);
    }
    weights = store[large]; if (weights && weights->d != d) weights.reset();
    if (!weights) {
      std::vector<uint32_t> data; size_t bytes; if (!whole(0, large ? "data-a" : "data", data, bytes) || data.size() != model().dataWords) return large ? 8 : 2;
      data.insert(data.end(), (const uint32_t *)set.fourth, (const uint32_t *)set.fourth + 32);
      auto fresh = std::make_shared<WeightsOf>(); if (int e = fresh->make(d, gpu, net->plan.weights)) return e;
      if (!Relay::run(net->plan.blobs, data, fresh->host)) return 6;
      weights = fresh; store[large] = weights;
    }
    guideMost = guideWords(); depthMost = depthWords();
    uint64_t top = 0; auto take = [&](uint64_t words) { const uint64_t at = top; top += (words + 63) & ~63ull; return at; };
    params = take(64); controls = take(64); const uint64_t n = 2ull * sceneW * sceneH; answers[0] = take(n); answers[1] = take(n); kept = take(net->plan.vitWords);
    if (int e = own.make(d, gpu, top, false)) return e;
    fprintf(stderr, "F5-NVK build %08x, Preset %c, %ux%u in a field of %dx%d: weights %.1f MB, tables %.1f, working memory %.1f, this pass %.1f\n", Net::build, large ? 'A' : 'B', sceneW, sceneH, net->plan.field.w, net->plan.field.h, net->plan.weights * 4e-6, (net->plan.noise + 2. * net->plan.field.w * net->plan.field.h) * 4e-6, net->plan.work * 4e-6, top * 4e-6);
    return 0;
  } catch (const std::exception &e) { fprintf(stderr, "F5-NVK: %s\n", e.what()); return 7; }

  // One evaluation: `src` is the display-referred picture the executor made, `dst` gets the model's picture.
  static int wide(VkFormat f) { return f == VK_FORMAT_R32G32B32A32_SFLOAT ? 4 : f == VK_FORMAT_R32G32_SFLOAT ? 2 : 0; } // words a vector; 0: two binary16 in one
  int record(VkCommandBuffer cmd, Picture src, Picture dst, VkImageLayout guideLayout, bool reset, const Tuning &t) {
    const auto &plan = net->plan; const VkDeviceAddress work = net->work.p, tables = net->tables.p;
    if (!serial) reset = true;
    if (reset) { history = false; ++resets; }
    const bool moves = mv.image && uint64_t(mv.width) * mv.height * std::max(1, wide(mv.format)) <= guideMost;
    const bool deep = moves && depth.image && uint64_t(depth.width) * depth.height <= depthMost;
    const uint64_t mvWords = moves ? (uint64_t(mv.width) * mv.height * std::max(1, wide(mv.format)) + 63) & ~63ull : 0;
    const bool keeps = history && moves && net->room(d, gpu, mvWords + (deep ? uint64_t(depth.width) * depth.height : 0)); // as the original: no vectors, no history
    prof.begin(d, cmd);
    auto sync = [&](const auto &label) {
      VkMemoryBarrier mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER, nullptr, VK_ACCESS_MEMORY_WRITE_BIT, VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT};
      vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 1, &mb, 0, nullptr, 0, nullptr);
      if (prof.on) prof.mark(cmd, label());
    };
    auto turn = [&](VkImage image, VkImageLayout from, VkImageLayout to, VkImageAspectFlags aspect = VK_IMAGE_ASPECT_COLOR_BIT) {
      if (from == to) return;
      VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, nullptr, VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT, VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT, from, to, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, image, {aspect, 0, 1, 0, 1}};
      vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr, 0, nullptr, 1, &b);
    };
    auto fetch = [&](VkImage image, VkImageLayout from, VkBuffer to, uint64_t at, int x, int y, unsigned w, unsigned h, VkImageAspectFlags aspect = VK_IMAGE_ASPECT_COLOR_BIT, VkImageAspectFlags all = VK_IMAGE_ASPECT_COLOR_BIT) {
      const VkBufferImageCopy c{4 * at, 0, 0, {aspect, 0, 0, 1}, {x, y, 0}, {w, h, 1}};
      turn(image, from, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, all); vkCmdCopyImageToBuffer(cmd, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, to, 1, &c); turn(image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, from, all);
    };
    auto shade = [&](unsigned op, unsigned count, VkDeviceAddress numbers = 0, VkDeviceAddress tiles = 0) {
      const Push push{own.p + 4 * params, numbers, tiles, count, op};
      vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, shader); vkCmdPushConstants(cmd, layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof push, &push); vkCmdDispatch(cmd, (count + 63) / 64, 1, 1);
    };
    sync([] { return "start"; });
    // What the DLL gives the first block (DLSSNR-AMD nr_runtime.cpp patch_push)
    const bool region = skin.on && skin.region, mode = t.mask && !region; // two regions: the model's other mode, as with a control mask on Windows
    const float look[8] = {t.intensity, float(t.style), t.tone, mode ? 1.f : t.structure, mode ? (t.skin < 0 ? t.structure : t.skin) : -1.f, mode ? t.structure : -1.f, region ? (skin.toneSkin - t.tone) / 255 : 0, region ? (skin.structureSkin - t.structure) / 255 : 0};
    const VkDeviceAddress o = own.p;
    const bool reads = skin.on && (skin.first || skinOwner != net.get()); // a pass on the other network makes its own mask: the first pass's lies elsewhere
    if (skin.on && skin.first) skinOwner = net.get();
    if (reads) { net->turn ^= 1; net->structure = t.structure; }
    if (!skin.on) net->skinHeld = false;
    const auto part = [&](float v) { return skin.last ? v : std::min(v, 1.f); };
    const float memory = keeps && net->skinHeld ? skin.memory : 0.f; const bool worked = skin.on && (reads || net->skinHeld);
    const bool skins = worked && ((skin.last && (skin.show || skin.texture > 0 || skin.calm > 0 || skin.soft > 0)) || part(skin.detail) != 1 || part(skin.colour) != 1 || part(skin.restDetail) != 1 || part(skin.restColour) != 1);
    const bool soft = skins && skin.last && !skin.show && skin.soft > 0;
    const Params now{work + 4 * plan.scene, work + 4 * plan.record, tables + 4 * plan.noise, o + 4 * answers[serial & 1], o + 4 * answers[~serial & 1], keeps ? net->guides->p : 0, keeps ? net->guides->p + 4 * mvWords : 0, net->skin.p,
      int(sceneW), int(sceneH), plan.field.w, plan.field.h, int(mv.width), int(mv.height), wide(mv.format), deep ? int(depth.width) : 0, int(depth.height), depth.inverted, keeps, large, mv.scale[0], mv.scale[1], model().blend, t.intensity, t.style, std::clamp(told, 0.f, 1.f),
      plan.cols, plan.rows, skins ? skin.last && skin.show ? 2 : 1 : 0, net->turn, memory, part(skin.detail), part(skin.colour), part(skin.restDetail), part(skin.restColour), skin.last ? skin.texture : 0,
      .35f + std::clamp(.36f * (net->structure - 1), 0.f, .28f), skin.last ? skin.calm : 0, soft ? skin.soft : 0, skin.softRadius * float(sceneH) / 1152.f, skin.softDetail, skin.softRed, region && net->skinHeld && !reset ? 1 + (reads ? net->turn ^ 1 : net->turn) : 0, 0}; // more structure than the readout was fitted at lifts the score of everything else (measured on two scenes, 1 to 2)
    vkCmdUpdateBuffer(cmd, own.buf, 4 * controls, sizeof look, look); vkCmdUpdateBuffer(cmd, own.buf, 4 * params, sizeof now, &now);
    fetch(src.image, src.layout, net->work.buf, plan.scene, 0, 0, sceneW, sceneH);
    if (keeps) fetch(mv.image, guideLayout, net->guides->buf, 0, mv.baseX, mv.baseY, mv.width, mv.height);
    if (keeps && deep) { const auto a = depth.format == VK_FORMAT_R32_SFLOAT ? VK_IMAGE_ASPECT_COLOR_BIT : VK_IMAGE_ASPECT_DEPTH_BIT; fetch(depth.image, guideLayout, net->guides->buf, mvWords, depth.baseX, depth.baseY, depth.width, depth.height, a, depth.format == VK_FORMAT_D32_SFLOAT_S8_UINT ? a | VK_IMAGE_ASPECT_STENCIL_BIT : a); }
    if (keeps) vkCmdFillBuffer(cmd, net->work.buf, 4 * (plan.scene + 2ull * sceneW * sceneH), 4 * plan.marks(), 0);
    sync([] { return "copies in"; });
    const unsigned field = unsigned(plan.field.w) * plan.field.h;
    if (!net->noise) { shade(0, field); net->noise = true; }
    shade(1, field); sync([] { return "record"; });
    if (keeps) { shade(4, sceneW * sceneH); sync([] { return "trust"; }); shade(7, field); sync([] { return "input"; }); }
    const bool resting = rests && keeps && vitAge == 1; bool brought = false; // never two frames in a row, and never without a history
    auto carry = [&](VkBuffer from, uint64_t a, VkBuffer to, uint64_t b) { const VkBufferCopy c{4 * a, 4 * b, 4 * plan.vitWords}; vkCmdCopyBuffer(cmd, from, to, 1, &c); sync([] { return "bottom"; }); };
    for (size_t i = 0; i < plan.steps.size(); ++i) {
      const auto &s = plan.steps[i]; const bool bottom = model().blocks[s.block].kind == Net::Vit;
      if (bottom && resting) { if (!brought) carry(own.buf, kept, net->work.buf, plan.vit); brought = true; continue; }
      if (!bottom && rests && !resting && i && model().blocks[plan.steps[i - 1].block].kind == Net::Vit) carry(net->work.buf, plan.vit, own.buf, kept);
      if (s.kernel == -1) { vkCmdFillBuffer(cmd, net->work.buf, 4 * s.a[0].at, 4ull * s.gx, 0); sync([] { return "zero"; }); continue; }
      if (s.kernel == -3) { if (reads) { shade(5, unsigned(plan.cols) * plan.rows, work + 4 * plan.skin, tables + 4 * plan.skinOrder); sync([] { return "skin"; }); shade(6, unsigned(plan.cols) * plan.rows); sync([] { return "breadth"; }); net->skinHeld = true; } continue; }
      if (s.kernel == -2) { shade(2, 16 * s.gx, work + 4 * s.a[0].at, tables + 4 * s.a[1].at); sync([] { return "answer"; }); continue; }
      VkDeviceAddress at[16]; const void *args[16]; size_t n = 0;
      for (auto &a : s.a) { // a number may be a 32-bit parameter: the low half
        const VkDeviceAddress base[] = {work, tables, weights->p, o + 4 * controls};
        const bool noise = a.space == Planner::Table && n == 2 && !strcmp(Net::kernels[s.kernel].name, "swin32_features_8_pool");
        at[n] = a.space == Planner::Number ? a.at : noise ? tables + 4 * plan.noise : base[a.space] + 4 * a.at; args[n] = &at[n]; ++n;
      }
      VkCuLaunchInfoNVX li{VK_STRUCTURE_TYPE_CU_LAUNCH_INFO_NVX, nullptr, kernels[s.kernel], s.gx, s.gy, 1, 32u * s.warps, 1, 1, 0, n, args};
      vkCmdCuLaunchKernelNVX(cmd, &li); sync([&] { return std::string(Net::kernels[s.kernel].name) + " b" + std::to_string(s.block); });
    }
    shade(3, sceneW * sceneH); sync([] { return "look"; });
    if (soft) { shade(8, sceneW * sceneH); sync([] { return "soft"; }); shade(9, sceneW * sceneH); sync([] { return "soft back"; }); }
    const VkBufferImageCopy back{4 * plan.scene, 0, 0, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {0, 0, 0}, {sceneW, sceneH, 1}};
    turn(dst.image, dst.layout, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL); vkCmdCopyBufferToImage(cmd, net->work.buf, dst.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &back); turn(dst.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, dst.layout);
    sync([] { return "copy out"; });
    vitAge = !rests || resting ? 0 : 1; history = true; ++completed; ++serial;
    return 0;
  }

private:
  const Net::Model &model() const { return large ? Net::large : Net::small; }
  static inline const Sized *skinOwner = nullptr;
  struct Push { VkDeviceAddress params, numbers, tiles; unsigned count, op; };
  struct Params { VkDeviceAddress scene, record, noise, last, next, motion, depth, skin; int w, h, fieldW, fieldH, motionW, motionH, motionWide, depthW, depthH, depthInverted, history, large; float scaleX, scaleY, keep, intensity; int style; float gain; int cols, rows, skinMode, turn; float memory, skinDetail, skinColour, restDetail, restColour, texture, skinFrom, calm, soft, softRadius, softDetail, softRed; int region, unused; };
  static_assert(sizeof(Params) == 208 && sizeof(Push) == 32);
  VkShaderModule code{}; VkPipeline shader{}; VkPipelineLayout layout{}; // frame.comp
  VkCuModuleNVX cuModule{}; std::vector<VkCuFunctionNVX> kernels;
  PFN_vkCreateCuModuleNVX vkCreateCuModuleNVX{}; PFN_vkCreateCuFunctionNVX vkCreateCuFunctionNVX{}; PFN_vkCmdCuLaunchKernelNVX vkCmdCuLaunchKernelNVX{}; PFN_vkDestroyCuFunctionNVX vkDestroyCuFunctionNVX{}; PFN_vkDestroyCuModuleNVX vkDestroyCuModuleNVX{};
  std::shared_ptr<Sized> net; std::shared_ptr<WeightsOf> weights;
  Memory own; uint64_t params{}, controls{}, answers[2]{}, kept{}; // this pass's, in words
  int vitAge = 0; // 1: `kept` is of the frame before
  unsigned long long resets = 0; bool history = false;

  // The title's guides may be larger than the model's picture (up to 4K); composed vectors have four words a pixel at the model's size.
  uint64_t depthWords() const { return (std::max<uint64_t>(uint64_t(sceneW) * sceneH, 3840u * 2160u) + 63) & ~63ull; }
  uint64_t guideWords() const { return (std::max<uint64_t>(4ull * sceneW * sceneH, 3840u * 2160u) + 63) & ~63ull; }
  static uint64_t digest(const uint32_t *v, size_t bytes) { // build.sh's
    uint64_t h = bytes;
    for (size_t i = 0; i < bytes; i += 8) { uint64_t w = 0; memcpy(&w, (const char *)v + i, std::min<size_t>(8, bytes - i)); h = (h ^ w) * 0x9E3779B97F4A7C15ull; h ^= h >> 32; }
    return h;
  }
  // Test only (F5_PROF): the time of every step, averaged over 8 frames. Off, nothing is recorded.
  struct Prof {
    static constexpr unsigned most = 512;
    bool on = false; VkQueryPool pool{}; unsigned runs = 0; std::vector<std::string> names; std::vector<double> ms;
    void begin(VkDevice d, VkCommandBuffer cmd) {
      if (!on) return;
      if (!pool) { VkQueryPoolCreateInfo qi{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO}; qi.queryType = VK_QUERY_TYPE_TIMESTAMP; qi.queryCount = most; if (vkCreateQueryPool(d, &qi, nullptr, &pool)) { on = false; return; } }
      if (!names.empty()) {
        std::vector<uint64_t> t(names.size()); vkGetQueryPoolResults(d, pool, 0, t.size(), t.size() * 8, t.data(), 8, VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT);
        if (ms.size() != t.size()) { ms.assign(t.size(), 0); runs = 0; }
        for (size_t i = 1; i < t.size(); ++i) ms[i] += double(t[i] - t[i - 1]) * 1e-6;
        if (++runs == 8) for (size_t i = 1; i < t.size(); ++i) fprintf(stderr, "PROF %s %.5f\n", names[i].c_str(), ms[i] / 8);
      }
      names.clear(); vkCmdResetQueryPool(cmd, pool, 0, most);
    }
    void mark(VkCommandBuffer cmd, std::string label) {
      if (names.size() == most) return;
      vkCmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, pool, names.size()); names.push_back(std::move(label));
    }
  } prof;
};
#undef PROC
#undef OK
