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
#include <mutex>
#include <string>
#include <vector>
#include <vulkan/vulkan.h>
#include "planner.hpp"
#include "amd_parts.hpp"
#include "amd_pipelines.hpp"
#include "../f5_memory.h"
#include "../amd/f5_net.h"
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
  VkDevice d{}; VkBuffer buf{}; VkDeviceMemory m{}; uint32_t *host{}; VkDeviceAddress p{}; uint32_t type{};
  int make(VkDevice device, VkPhysicalDevice gpu, uint64_t words, bool seen = true, const char *what = "") {
    d = device; F5Memory::what = what;
    VkBufferCreateInfo bc{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bc.size = words * 4;
    bc.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    OK(vkCreateBuffer(d, &bc, nullptr, &buf));
    VkMemoryRequirements req; vkGetBufferMemoryRequirements(d, buf, &req);
    VkPhysicalDeviceMemoryProperties mem; vkGetPhysicalDeviceMemoryProperties(gpu, &mem);
    const unsigned flags = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT | (seen ? VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT : 0);
    uint32_t k = 0;
    while (k < mem.memoryTypeCount && !((req.memoryTypeBits >> k & 1) && (mem.memoryTypes[k].propertyFlags & flags) == flags)) ++k;
    if (k == mem.memoryTypeCount) return 3; type = k;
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
// The weights, one copy per device for every size and pass.
struct WeightsOf : Memory { std::string of; int got = 0; }; // the set asked for (its folder, or nothing), and what became of it: 1 it runs, else why the stock weights do
// What only a run needs, and the runs of a frame's passes come one after the other: one for all of them, whichever network each has. Nothing in
// `work` outlives a run, so the executor's pictures that hold nothing across one lie in it too, behind the scene (F5Host::GroundOf).
struct Ground {
  std::unique_ptr<Memory> work; uint64_t words = 0;
  bool need(VkDevice d, VkPhysicalDevice gpu, uint64_t n) { // while the card is idle
    if (n <= words) return true;
    work.reset(); words = 0; auto m = std::make_unique<Memory>(); if (m->make(d, gpu, n, false, "work")) return false;
    work = std::move(m); words = n; return true;
  }
  std::unique_ptr<Memory> guides; uint64_t guideWords = 0; // this frame's motion, then its depth: as large as they come, made when they do
  unsigned long long guided = ~0ull; bool held = false; // the frame they are of; whether there was room
  struct Region {
    VkImage image{}; VkFormat format{}; unsigned x{}, y{}, w{}, h{};
    bool operator==(const Region &) const = default;
  };
  std::array<Region, 2> copied{}; // AMD copies only the guides that could not be sampled in this pass.
  std::vector<std::pair<std::unique_ptr<Memory>, int>> old; // outgrown ones, for as many more runs as the card may still be reading them
  bool room(VkDevice d, VkPhysicalDevice gpu, uint64_t words) {
    std::erase_if(old, [](auto &o) { return --o.second < 0; });
    if (words <= guideWords) return true;
    if (guides) old.emplace_back(std::move(guides), 32);
    guides = std::make_unique<Memory>(); guideWords = guides->make(d, gpu, words, false, "guides") ? 0 : words;
    if (!guideWords) guides.reset();
    return guideWords != 0;
  }
};
// One size of a network: its layout and index tables, shared by the passes of that size.
struct Sized {
  Planner plan; Memory tables, skin; std::shared_ptr<Ground> ground; int turn = 0; bool skinHeld = false; float structure = 1; // skin: the tokens of the first pass's mask, which every pass follows
  // On AMD the network itself is F5's library over DLSSNR-AMD's kernels (linux/amd); everything around it is the same.
  struct Body { unsigned noised = 0; /* runs since the noise was last lost */ void *net = nullptr; const F5NetApi *call = nullptr; F5NetShape shape{sizeof(F5NetShape)}; Memory tokens; ~Body() { if (net) call->drop(net); } };
  std::unique_ptr<Body> body; int network = -1, layers = 0, rests = 0;
  Sized(const Net::Model &model, int w, int h) : plan(model, w, h) {}
  Sized(int w, int h, const F5NetShape &s) : plan(w, h, int(s.fieldW), int(s.fieldH), int(s.cols), int(s.rows)) {}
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
  static inline auto &parts = *new Parts; bool telling = false;
  unsigned pass = 1;
  VkImageView motionView{}, depthView{}; // AMD: sampled 2D views, null requests a copy
  std::shared_ptr<AmdPipelines> amd;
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
  uint64_t keeps = 0; // on AMD: bytes of what the bottom leaves; 0: it cannot rest
  bool rests = false; // the blocks at the bottom run every other frame (upstream's "Reuse bottleneck")
  unsigned long long frame = 0; // the passes of one picture have one number, and the same guides
  float told = 1; // how much of its last answer the network is told
  struct Picture { VkImage image; VkImageLayout layout; VkImageView view = VK_NULL_HANDLE; }; // view: AMD's runs read and write through it

  ~Backend() {
    if (!d) return;
    for (auto f : kernels) if (f) vkDestroyCuFunctionNVX(d, f, nullptr);
    if (cuModule) vkDestroyCuModuleNVX(d, cuModule, nullptr);
    if (!amd) for (auto s : shader) if (s) vkDestroyPipeline(d, s, nullptr);
    if (code) vkDestroyShaderModule(d, code, nullptr);
    if (!amd && layout) vkDestroyPipelineLayout(d, layout, nullptr);
    if (pool) vkDestroyDescriptorPool(d, pool, nullptr);
    if (!amd && setLayout) vkDestroyDescriptorSetLayout(d, setLayout, nullptr);
    if (prof.pool) vkDestroyQueryPool(d, prof.pool, nullptr);
    fprintf(stderr, "F5-NVK end frames=%llu complete=%llu resets=%llu\n", serial, completed, resets);
  }
  // The weights stay through a change of size or passes; the owner drops them when F5 is off.
  static inline auto &store = *new std::array<std::shared_ptr<WeightsOf>, 2>; // Preset B's, Preset A's; never destroyed: at exit the device is already gone
  static void forget(bool idle = false) { for (auto &s : store) if (!idle || s.use_count() == 1) s.reset(); } // idle: those of a Preset that no pass has any more
  std::string set_; // the folder of a weights set for this network, or nothing
  int got() const { return weights ? weights->got : 0; }
  // A set's weights in the layout of `data`, and its output's fourth row. The answers are DlssNr::WeightsOutcome's.
  int custom(std::vector<uint32_t> &data, float *fourth) const {
    if (large) return 2;
    struct { uint32_t magic, version; uint64_t sum; float fourth[32]; } head; std::error_code e;
    const auto path = std::filesystem::path(set_) / "WEIGHTS_CC_SMALL_FP8.B363EDC9.f5"; const auto bytes = std::filesystem::file_size(path, e); if (e) return 2;
    std::ifstream file(path, std::ios::binary); if (!file.read((char *)&head, sizeof head)) return 8;
    if (head.magic != 0x53573546) return 4;
    if (head.version != 1) return 5;
    if (bytes != sizeof head + model().dataWords * 4ull) return 4;
    data.resize(model().dataWords); if (!file.read((char *)data.data(), data.size() * 4)) return 8;
    if (digest(data.data(), data.size() * 4) != head.sum) return 4;
    memcpy(fourth, head.fourth, sizeof head.fourth); return 1;
  }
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
    if (int e = shaders(spv, spvBytes)) return e;

    std::erase_if(sizes, [](auto &a) { return a.expired(); });
    for (auto &weak : sizes) if (auto s = weak.lock(); s && s->tables.d == d && &s->plan.net == &model() && s->plan.valid.w == int(sceneW) && s->plan.valid.h == int(sceneH)) net = s;
    if (!net) {
      auto fresh = std::make_shared<Sized>(model(), sceneW, sceneH); const auto &p = fresh->plan;
      if (int e = fresh->tables.make(d, gpu, p.tables.size(), true, "tables")) return e;
      for (auto &weak : sizes) if (auto s = weak.lock(); s && s->tables.d == d) fresh->ground = s->ground;
      if (!fresh->ground) fresh->ground = std::make_shared<Ground>();
      if (!fresh->ground->need(d, gpu, p.work)) return 1;
      if (int e = fresh->skin.make(d, gpu, 4ull * p.cols * p.rows, false, "skin")) return e;
      memcpy(fresh->tables.host, p.tables.data(), p.tables.size() * 4); net = fresh; sizes.push_back(net);
    }
    weights = store[large]; if (weights && (weights->d != d || weights->of != set_)) weights.reset();
    if (!weights) {
      std::vector<uint32_t> data; size_t bytes; int got = set_.empty() ? 0 : custom(data, set.fourth);
      if (got != 1 && (!whole(0, large ? "data-a" : "data", data, bytes) || data.size() != model().dataWords)) return large ? 8 : 2;
      data.insert(data.end(), (const uint32_t *)set.fourth, (const uint32_t *)set.fourth + 32);
      auto fresh = std::make_shared<WeightsOf>(); if (int e = fresh->make(d, gpu, net->plan.weights, true, large ? "weights A" : "weights B")) return e;
      if (!Relay::run(net->plan.blobs, data, fresh->host)) return 6;
      fresh->of = set_; fresh->got = got; weights = fresh; store[large] = weights;
    }
    guideMost = guideWords(); depthMost = depthWords();
    uint64_t top = 0; auto take = [&](uint64_t words) { const uint64_t at = top; top += (words + 63) & ~63ull; return at; };
    params = take(64); controls = take(64); last = take(2ull * sceneW * sceneH); kept = take(net->plan.vitWords);
    if (int e = own.make(d, gpu, top, false, "own")) return e;
    fprintf(stderr, "F5-NVK build %08x, Preset %c, %ux%u in a field of %dx%d: weights %.1f MB, tables %.1f, working memory %.1f, this pass %.1f\n", Net::build, large ? 'A' : 'B', sceneW, sceneH, net->plan.field.w, net->plan.field.h, net->plan.weights * 4e-6, net->plan.tables.size() * 4e-6, net->plan.work * 4e-6, top * 4e-6);
    return 0;
  } catch (const std::exception &e) { fprintf(stderr, "F5-NVK: %s\n", e.what()); return 7; }

  // The same on AMD. May run on a thread of its own: nothing here records or is seen by another before it returns.
  int init(const std::filesystem::path &root, const F5NetApi &call, const F5NetMake &make, char *why, size_t room) try {
    static std::vector<std::weak_ptr<Sized>> sizes; static std::mutex one; std::lock_guard l(one); // the passes of one size share one network
    std::erase_if(sizes, [](auto &a) { return a.expired(); });
    for (auto &weak : sizes) if (auto s = weak.lock(); s && s->ground->work->d == d && s->network == make.network && s->layers == make.layers && s->rests >= make.rests && s->plan.valid.w == int(sceneW) && s->plan.valid.h == int(sceneH)) net = s;
    if (!net) {
      auto body = std::make_unique<Sized::Body>(); body->call = &call; body->net = call.make(&make, why, room); if (!body->net || !call.shape(body->net, &body->shape)) return 3;
      auto fresh = std::make_shared<Sized>(int(sceneW), int(sceneH), body->shape); const auto &p = fresh->plan; fresh->network = make.network; fresh->layers = make.layers; fresh->rests = make.rests; fresh->body = std::move(body); fresh->ground = std::make_shared<Ground>(); auto &b = *fresh->body;
      const uint64_t tokens = uint64_t(p.cols) * p.rows;
      if (!fresh->ground->need(d, gpu, p.work) || (tokens && (fresh->skin.make(d, gpu, 4 * tokens, false, "skin") || b.tokens.make(d, gpu, 64 * tokens * b.shape.tokenBytes, false, "tokens")))) { snprintf(why, room, "no video memory for the network's input and answer"); return 4; }
      const VkBuffer all = fresh->ground->work->buf; if (!call.bind(b.net, all, all, all, why, room)) return 5; // its answer takes the scene's place, at the start
      net = fresh; sizes.push_back(net);
    }
    amd = AmdPipelines::get(d, root / "frame.spv", net->body->shape.tokenBytes, sizeof(Push));
    if (!amd) { snprintf(why, room, "could not load or compile the AMD frame pipelines"); return 2; }
    layout = amd->layout; shader = amd->shader; setLayout = amd->bindings;
    const uint32_t count = uint32_t(sets.size());
    const VkDescriptorPoolSize resources[]{{VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 3 * count}, {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, count}};
    VkDescriptorPoolCreateInfo pi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    pi.maxSets = count; pi.poolSizeCount = 2; pi.pPoolSizes = resources;
    OK(vkCreateDescriptorPool(d, &pi, nullptr, &pool));
    std::array<VkDescriptorSetLayout, 96> layouts; layouts.fill(setLayout);
    VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    ai.descriptorPool = pool; ai.descriptorSetCount = count; ai.pSetLayouts = layouts.data();
    OK(vkAllocateDescriptorSets(d, &ai, sets.data()));
    guideMost = guideWords(); depthMost = depthWords(); keeps = net->body->shape.rests ? call.keeps(net->body->net) : 0;
    uint64_t top = 0; auto take = [&](uint64_t words) { const uint64_t at = top; top += (words + 63) & ~63ull; return at; };
    params = take(64); last = take(2ull * sceneW * sceneH); kept = take(keeps / 4);
    if (own.make(d, gpu, top, false, "own")) { snprintf(why, room, "no video memory for the network's answers"); return 4; }
    return 0;
  } catch (const std::exception &e) { snprintf(why, room, "%s", e.what()); return 7; }

  // One evaluation: `src` is the display-referred picture the executor made, `dst` gets the model's picture.
  static int wide(VkFormat f) { return f == VK_FORMAT_R32G32B32A32_SFLOAT ? 4 : f == VK_FORMAT_R32G32_SFLOAT ? 2 : 0; } // words a vector; 0: two binary16 in one
  int record(VkCommandBuffer cmd, Picture src, Picture dst, VkImageLayout guideLayout, bool reset, const Tuning &t) {
    if (!net->ground->work) return 1;
    if (!src.view || !dst.view || dst.layout != VK_IMAGE_LAYOUT_GENERAL) return 1;
    const auto &plan = net->plan; auto &ground = *net->ground; const Memory &run = *ground.work; const VkDeviceAddress work = run.p, tables = net->tables.p; Sized::Body *const body = net->body.get();
    if (!serial) reset = true;
    if (reset) { history = false; ++resets; }
    const bool moves = mv.image && uint64_t(mv.width) * mv.height * std::max(1, wide(mv.format)) <= guideMost;
    const bool deep = moves && depth.image && uint64_t(depth.width) * depth.height <= depthMost;
    // On AMD each guide can be sampled or copied independently. The executor owns these views for the
    // whole submission and AMD work buffers never alias its images. On a reset the guides are not read.
    const bool readGuides = moves && (!body || history);
    const bool sampleMv = body && readGuides && motionView && mv.image != dst.image;
    const bool sampleZ = body && readGuides && deep && depthView && depth.image != dst.image;
    const bool copyMv = readGuides && !sampleMv, copyZ = readGuides && deep && !sampleZ;
    const uint64_t mvWords = copyMv ? (uint64_t(mv.width) * mv.height * std::max(1, wide(mv.format)) + 63) & ~63ull : 0;
    // The depth offset depends on whether motion is sampled. Reuse copies only across matching regions and layouts.
    auto regionOf = [](const auto &v, bool copy) {
      return copy ? Ground::Region{v.image, v.format, v.baseX, v.baseY, v.width, v.height} : Ground::Region{};
    };
    const std::array copies{regionOf(mv, copyMv), regionOf(depth, copyZ)};
    const bool guiding = (copyMv || copyZ) && (ground.guided != frame || (body && ground.copied != copies));
    if (guiding) {
      ground.guided = frame;
      if (body) ground.copied = copies;
      ground.held = ground.room(d, gpu, mvWords + (copyZ ? uint64_t(depth.width) * depth.height : 0));
    }
    const bool keepsLast = history && moves && ((!copyMv && !copyZ) || ground.held);
    const bool resting = rests && keepsLast && vitAge == 1;
    prof.begin(d, cmd); telling = body && parts.begin(d, gpu, cmd, frame);
    auto stamp = [&](Parts::Stage stage) { if (telling) parts.mark(cmd, stage); };
    constexpr auto compute = VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, transfer = VK_PIPELINE_STAGE_TRANSFER_BIT;
    auto sync = [&](const auto &label, bool all = false, bool leaving = false) {
      // Only the edges cross the provider boundary. The AMD side uses compute and transfer queues.
      constexpr VkAccessFlags writes = VK_ACCESS_SHADER_WRITE_BIT | VK_ACCESS_TRANSFER_WRITE_BIT;
      constexpr VkAccessFlags uses = writes | VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_TRANSFER_READ_BIT;
      const bool externalFrom = all && (!body || !leaving), externalTo = all && (!body || leaving);
      const VkMemoryBarrier mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER, nullptr,
                               externalFrom ? VkAccessFlags(VK_ACCESS_MEMORY_WRITE_BIT) : writes,
                               externalTo ? VkAccessFlags(VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT) : uses};
      vkCmdPipelineBarrier(cmd, externalFrom ? VK_PIPELINE_STAGE_ALL_COMMANDS_BIT : compute | transfer,
                           externalTo ? VK_PIPELINE_STAGE_ALL_COMMANDS_BIT : compute | transfer,
                           0, 1, &mb, 0, nullptr, 0, nullptr);
      if (prof.on) prof.mark(cmd, label());
      stamp(Parts::Sync);
    };
    // Declare the writes actually consumed by the next dispatch, including the network's transfer of tokens.
    auto buffer = [](VkBuffer buf, VkAccessFlags from, VkAccessFlags to, VkDeviceSize at = 0, VkDeviceSize size = VK_WHOLE_SIZE) {
      return VkBufferMemoryBarrier{VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER, nullptr, from, to,
                                   VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, buf, at, size};
    };
    auto ready = [&](VkPipelineStageFlags from, const VkBufferMemoryBarrier *b, unsigned n) {
      vkCmdPipelineBarrier(cmd, from, compute, 0, 0, nullptr, n, b, 0, nullptr);
      stamp(Parts::Sync);
    };
    auto next = [&](const auto &label, bool mask = false, bool tokens = false) {
      if (!body) return sync(label);
      VkBufferMemoryBarrier b[2];
      b[0] = buffer(run.buf, VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT);
      if (mask) b[1] = buffer(tokens ? body->tokens.buf : net->skin.buf,
                               tokens ? VK_ACCESS_TRANSFER_WRITE_BIT : VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT);
      ready(tokens ? compute | transfer : compute, b, mask ? 2 : 1);
    };
    auto shade = [&](unsigned op, unsigned count, VkDeviceAddress numbers = 0, VkDeviceAddress tiles = 0) {
      const unsigned block = body ? AmdPipelines::side(op) : square(op) ? 8 : 0;
      // Keep even a 4K raster below the portable 65535-group limit in X.
      const bool rows = body && (op == 0 || op == 10);
      const unsigned across = !block && !rows ? 0 : op == 1 || (body && (op == 7 || op == 0)) ? unsigned(plan.field.w) : sceneW;
      const Push push{own.p + 4 * params, numbers, tiles, count, across};
      vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, shader[op]);
      vkCmdPushConstants(cmd, layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof push, &push);
      if (block) vkCmdDispatch(cmd, (across + block - 1) / block, (count / across + block - 1) / block, 1);
      else if (rows) vkCmdDispatch(cmd, (across + 63) / 64, count / across, 1);
      else vkCmdDispatch(cmd, (count + 63) / 64, 1, 1);
      if (telling) {
        const auto stage = op == 0 || op == 1 ? Parts::Prepare : op == 4 || op == 7 ? Parts::Temporal :
                           op == 10 || op == AmdPipelines::simple ? Parts::Compose : Parts::Skin;
        stamp(stage);
      }
    };
    sync([] { return "start"; }, true);
    // What the DLL gives the first block (DLSSNR-AMD nr_runtime.cpp patch_push)
    const bool region = skin.on && skin.region, mode = t.mask && !region; // two regions: the model's other mode, as with a control mask on Windows
    const float look[8] = {t.intensity, float(t.style), t.tone, mode ? 1.f : t.structure, mode ? (t.skin < 0 ? t.structure : t.skin) : -1.f, mode ? t.structure : -1.f, region ? (skin.toneSkin - t.tone) / 255 : 0, region ? (skin.structureSkin - t.structure) / 255 : 0};
    const VkDeviceAddress o = own.p;
    const bool reads = skin.on && (skin.first || skinOwner != net.get()); // a pass on the other network makes its own mask: the first pass's lies elsewhere
    if (skin.on && skin.first) skinOwner = net.get();
    if (reads) { net->turn ^= 1; net->structure = t.structure; }
    if (!skin.on) net->skinHeld = false;
    const auto part = [&](float v) { return skin.last ? v : std::min(v, 1.f); };
    const float memory = keepsLast && net->skinHeld ? skin.memory : 0.f; const bool worked = skin.on && (reads || net->skinHeld);
    const bool skins = worked && ((skin.last && (skin.show || skin.texture > 0 || skin.calm > 0 || skin.soft > 0)) || part(skin.detail) != 1 || part(skin.colour) != 1 || part(skin.restDetail) != 1 || part(skin.restColour) != 1);
    const bool soft = skins && skin.last && !skin.show && skin.soft > 0;
    auto origin = [](const auto &g) { return VkDeviceAddress(g.baseX) | VkDeviceAddress(g.baseY) << 32; };
    const auto motionAt = sampleMv ? origin(mv) : keepsLast ? ground.guides->p : 0;
    const auto depthAt = sampleZ ? origin(depth) : keepsLast && (!body || copyZ) ? ground.guides->p + 4 * mvWords : 0;
    const Params now{work + 4 * plan.scene, work + 4 * plan.record, work + 4 * plan.noise, o + 4 * last, work + 4 * plan.next, motionAt, depthAt, net->skin.p,
      int(sceneW), int(sceneH), plan.field.w, plan.field.h, int(mv.width), int(mv.height), wide(mv.format), deep ? int(depth.width) : 0, int(depth.height), depth.inverted, keepsLast, large, mv.scale[0], mv.scale[1], model().blend, t.intensity, t.style, std::clamp(told, 0.f, 1.f),
      plan.cols, plan.rows, skins ? skin.last && skin.show ? 2 : 1 : 0, net->turn, memory, part(skin.detail), part(skin.colour), part(skin.restDetail), part(skin.restColour), skin.last ? skin.texture : 0,
      .35f + std::clamp(.36f * (net->structure - 1), 0.f, .28f), skin.last ? skin.calm : 0, soft ? skin.soft : 0, skin.softRadius * float(sceneH) / 1152.f, skin.softDetail, skin.softRed, region && net->skinHeld && !reset ? 1 + (reads ? net->turn ^ 1 : net->turn) : 0, int(sampleMv) | 2 * int(sampleZ)}; // more structure than the readout was fitted at lifts the score of everything else (measured on two scenes, 1 to 2)
    if (!body) vkCmdUpdateBuffer(cmd, own.buf, 4 * controls, sizeof look, look);
    vkCmdUpdateBuffer(cmd, own.buf, 4 * params, sizeof now, &now);
    const bool guides = guiding && ground.held; const auto depthAspect = depth.format == VK_FORMAT_R32_SFLOAT ? VK_IMAGE_ASPECT_COLOR_BIT : VK_IMAGE_ASPECT_DEPTH_BIT; const VkImageAspectFlags depthAll = depth.format == VK_FORMAT_D32_SFLOAT_S8_UINT ? depthAspect | VK_IMAGE_ASPECT_STENCIL_BIT : depthAspect;
    { // the pictures are read and written where they are; the guides are copied at once, between one pair of barriers
      const VkDescriptorSet set = sets[serial % sets.size()]; const VkDescriptorImageInfo in{VK_NULL_HANDLE, src.view, src.layout}, out{VK_NULL_HANDLE, dst.view, dst.layout};
      const VkDescriptorImageInfo images[]{in, out, sampleMv ? VkDescriptorImageInfo{{}, motionView, guideLayout} : in,
                                                  sampleZ ? VkDescriptorImageInfo{{}, depthView, guideLayout} : in};
      VkWriteDescriptorSet w[4]{};
      const unsigned descriptors = body ? 4 : 2;
      for (unsigned k = 0; k < descriptors; ++k) {
        w[k].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET; w[k].dstSet = set; w[k].dstBinding = k; w[k].descriptorCount = 1;
        w[k].descriptorType = k == 1 ? VK_DESCRIPTOR_TYPE_STORAGE_IMAGE : VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
        w[k].pImageInfo = &images[k];
      }
      vkUpdateDescriptorSets(d, descriptors, w, 0, nullptr);
      vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, layout, 0, 1, &set, 0, nullptr);
      if (guides) {
        const auto read = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL; const unsigned n = unsigned(copyMv) + unsigned(copyZ);
        auto both = [&](bool back) {
          VkImageMemoryBarrier b[2];
          for (unsigned i = 0; i < n; ++i) {
            const bool z = !copyMv || i != 0;
            const VkAccessFlags from = !body ? 0 : back ? VK_ACCESS_TRANSFER_READ_BIT : VK_ACCESS_MEMORY_WRITE_BIT;
            b[i] = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, nullptr, from,
                    VkAccessFlags(back ? VK_ACCESS_SHADER_READ_BIT : VK_ACCESS_TRANSFER_READ_BIT),
                    back ? read : guideLayout, back ? guideLayout : read, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED,
                    z ? depth.image : mv.image, {z ? depthAll : VkImageAspectFlags(VK_IMAGE_ASPECT_COLOR_BIT), 0, 1, 0, 1}};
          }
          vkCmdPipelineBarrier(cmd, back ? transfer : VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                               back ? VK_PIPELINE_STAGE_ALL_COMMANDS_BIT : transfer, 0, 0, nullptr, 0, nullptr, n, b);
          stamp(Parts::Sync);
        };
        stamp(Parts::Copy); both(false);
        if (copyMv) { const VkBufferImageCopy m{0, 0, 0, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {int(mv.baseX), int(mv.baseY), 0}, {mv.width, mv.height, 1}}; vkCmdCopyImageToBuffer(cmd, mv.image, read, ground.guides->buf, 1, &m); }
        if (copyZ) { const VkBufferImageCopy z{4 * mvWords, 0, 0, {VkImageAspectFlags(depthAspect), 0, 0, 1}, {int(depth.baseX), int(depth.baseY), 0}, {depth.width, depth.height, 1}}; vkCmdCopyImageToBuffer(cmd, depth.image, read, ground.guides->buf, 1, &z); }
        stamp(Parts::Copy); both(true);
      }
    }
    if (!body && keepsLast) vkCmdFillBuffer(cmd, run.buf, 4 * (plan.scene + 2ull * sceneW * sceneH), 4 * plan.marks(), 0);
    if (!body) sync([] { return "copies in"; });
    else {
      if (!guides) stamp(Parts::Copy);
      VkBufferMemoryBarrier b[2];
      b[0] = buffer(own.buf, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT, 4 * params, sizeof now);
      if (guides) b[1] = buffer(ground.guides->buf, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT);
      ready(transfer, b, guides ? 2 : 1);
    }
    const unsigned field = unsigned(plan.field.w) * plan.field.h;
    // On AMD nothing else lies where the noise does, except the softened skin: it is made a few times over (a recording may never run), then left.
    if (!body || body->noised < 8 || body->noised % 512 == 0) shade(0, field);
    if (body) body->noised = soft ? 0 : body->noised + 1;
    shade(1, field); next([] { return "record"; });
    if (keepsLast) { shade(4, sceneW * sceneH); next([] { return "trust"; }); shade(7, field); next([] { return "input"; }); }
    bool brought = false; // never two frames in a row, and never without a history
    auto carry = [&](VkBuffer from, uint64_t a, VkBuffer to, uint64_t b) { const VkBufferCopy c{4 * a, 4 * b, 4 * plan.vitWords}; vkCmdCopyBuffer(cmd, from, to, 1, &c); sync([] { return "bottom"; }); };
    if (body) {
      const bool mask = reads && plan.cols, rest = rests && this->keeps; const F5NetFrame f{sizeof f, look[1] / 128, look[2], look[3], look[4], look[5], look[6], look[7], uint32_t(plan.record), uint32_t(plan.noise), rest ? resting ? 2u : 1u : 0u, uint32_t(4 * kept), own.buf, mask ? body->tokens.buf : VK_NULL_HANDLE, 0, telling ? +[](void *to, VkCommandBuffer cmd, const char *step) { auto &p = *static_cast<Parts *>(to);
        if (!strcmp(step, "sync")) p.mark(cmd, Parts::Sync);
        else if (!strcmp(step, "copies") || !strcmp(step, "bottom, kept")) p.mark(cmd, Parts::Copy);
        else p.mark(cmd, Parts::Infer, step); } : nullptr, &parts};
      char why[256] = ""; if (!body->call->record(body->net, cmd, &f, why, sizeof why)) { fprintf(stderr, "F5-AMD: %s\n", why); return 9; }
      vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, layout, 0, 1, &sets[serial % sets.size()], 0, nullptr); // the network bound its own
      stamp(Parts::Infer);
      next([] { return "network"; }, mask, mask);
      if (mask) { shade(body->shape.tokenBytes == 1 ? 11 : 12, unsigned(plan.cols) * plan.rows, body->tokens.p); shade(10, sceneW * sceneH, work + 4 * plan.scene); next([] { return "skin and answer"; }, true);
        shade(6, unsigned(plan.cols) * plan.rows);
        const auto b = buffer(net->skin.buf, VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT);
        ready(compute, &b, 1);
        net->skinHeld = true; }
      else { shade(10, sceneW * sceneH, work + 4 * plan.scene); next([] { return "answer"; }); }
    }
    for (size_t i = 0; i < plan.steps.size(); ++i) {
      const auto &s = plan.steps[i]; const bool bottom = model().blocks[s.block].kind == Net::Vit;
      if (bottom && resting) { if (!brought) carry(own.buf, kept, run.buf, plan.vit); brought = true; continue; }
      if (!bottom && rests && !resting && i && model().blocks[plan.steps[i - 1].block].kind == Net::Vit) carry(run.buf, plan.vit, own.buf, kept);
      if (s.kernel == -1) { vkCmdFillBuffer(cmd, run.buf, 4 * s.a[0].at, 4ull * s.gx, 0); sync([] { return "zero"; }); continue; }
      if (s.kernel == -3) { if (reads) { shade(5, unsigned(plan.cols) * plan.rows, work + 4 * plan.skin, tables + 4 * plan.skinOrder); sync([] { return "skin"; }); shade(6, unsigned(plan.cols) * plan.rows); sync([] { return "breadth"; }); net->skinHeld = true; } continue; }
      if (s.kernel == -2) { shade(2, 16 * s.gx, work + 4 * s.a[0].at, tables + 4 * s.a[1].at); sync([] { return "answer"; }); continue; }
      VkDeviceAddress at[16]; const void *args[16]; size_t n = 0;
      for (auto &a : s.a) { // a number may be a 32-bit parameter: the low half
        const VkDeviceAddress base[] = {work, tables, weights->p, o + 4 * controls};
        const bool noise = a.space == Planner::Table && n == 2 && !strcmp(Net::kernels[s.kernel].name, "swin32_features_8_pool");
        at[n] = a.space == Planner::Number ? a.at : noise ? work + 4 * plan.noise : base[a.space] + 4 * a.at; args[n] = &at[n]; ++n;
      }
      VkCuLaunchInfoNVX li{VK_STRUCTURE_TYPE_CU_LAUNCH_INFO_NVX, nullptr, kernels[s.kernel], s.gx, s.gy, 1, 32u * s.warps, 1, 1, 0, n, args};
      vkCmdCuLaunchKernelNVX(cmd, &li); sync([&] { return std::string(Net::kernels[s.kernel].name) + " b" + std::to_string(s.block); });
    }
    const bool pores = skins && skin.last && !skin.show && (skin.texture > 0 || skin.calm > 0);
    shade(body && !pores ? AmdPipelines::simple : 3, sceneW * sceneH); // also saves the history
    if (soft) {
      next([] { return "look"; });
      shade(8, sceneW * sceneH);
      if (!body) { next([] { return "soft"; }); shade(9, sceneW * sceneH); }
    }
    sync([] { return "look"; }, true, true);
    if (telling) parts.finish(pass, sceneW, sceneH, large, net->network, net->layers,
                              !rests || !keeps ? "off" : resting ? "used" : "saved");
    vitAge = !rests || resting ? 0 : 1; history = true; ++completed; ++serial;
    return 0;
  }

  // Where the pictures of the executor's that hold nothing across a run may lie: [from, end) of the working memory, behind the scene. The one the answer
  // is written to ends before `near`: what frame.comp still reads while it writes lies from there on, in every network of this size.
  VkDeviceMemory loose(uint64_t &from, uint64_t &near, uint64_t &end, uint32_t &type) const {
    if (!net || net->body) return VK_NULL_HANDLE;
    const auto &p = net->plan; from = 4 * (p.scene + 2ull * sceneW * sceneH + p.marks()); end = near = 4 * net->ground->words; type = net->ground->work->type;
    for (auto &weak : sizes) if (auto s = weak.lock(); s && s->ground == net->ground && s->plan.valid.w == int(sceneW) && s->plan.valid.h == int(sceneH)) near = std::min({near, 4 * s->plan.record, 4 * s->plan.noise});
    return net->ground->work->m;
  }
  void *engine() const { return net && net->body ? net->body->net : nullptr; }

private:
  const Net::Model &model() const { return large ? Net::large : Net::small; }
  static inline const Sized *skinOwner = nullptr; static inline std::vector<std::weak_ptr<Sized>> sizes; // NVIDIA's; AMD's are in its init()
  static constexpr bool square(unsigned op) { return op == 1 || op == 3 || op == 9; } // in groups of 8x8 pixels; the rest go line by line
  int shaders(const std::vector<uint32_t> &spv, size_t bytes) {
    {
      const VkDescriptorSetLayoutBinding b[]{{0, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr}, {1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr}}; VkDescriptorSetLayoutCreateInfo si{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO}; si.bindingCount = 2; si.pBindings = b; OK(vkCreateDescriptorSetLayout(d, &si, nullptr, &setLayout));
      const VkDescriptorPoolSize sizes[]{{VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, uint32_t(sets.size())}, {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, uint32_t(sets.size())}}; VkDescriptorPoolCreateInfo pi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO}; pi.maxSets = uint32_t(sets.size()); pi.poolSizeCount = 2; pi.pPoolSizes = sizes; OK(vkCreateDescriptorPool(d, &pi, nullptr, &pool));
      std::array<VkDescriptorSetLayout, 96> all; all.fill(setLayout); VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO}; ai.descriptorPool = pool; ai.descriptorSetCount = uint32_t(all.size()); ai.pSetLayouts = all.data(); OK(vkAllocateDescriptorSets(d, &ai, sets.data()));
    }
    VkPushConstantRange range{VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(Push)}; VkPipelineLayoutCreateInfo lc{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO}; lc.pushConstantRangeCount = 1; lc.pPushConstantRanges = &range; lc.setLayoutCount = 1; lc.pSetLayouts = &setLayout;
    OK(vkCreatePipelineLayout(d, &lc, nullptr, &layout));
    VkShaderModuleCreateInfo sm{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO}; sm.codeSize = bytes; sm.pCode = spv.data(); OK(vkCreateShaderModule(d, &sm, nullptr, &code));
    VkComputePipelineCreateInfo ci{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO}; ci.layout = layout; ci.stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_COMPUTE_BIT, code, "main", nullptr};
    const VkSpecializationMapEntry entry[]{{0, 0, 4}, {1, 4, 4}, {2, 8, 4}}; uint32_t chosen[3]{}, &op = chosen[0]; const VkSpecializationInfo which{3, entry, sizeof chosen, chosen}; ci.stage.pSpecializationInfo = &which;
    for (; op < shader.size(); ++op) { chosen[1] = square(op) ? 8 : 64; chosen[2] = square(op) ? 8 : 1; OK(vkCreateComputePipelines(d, VK_NULL_HANDLE, 1, &ci, nullptr, &shader[op])); }
    return 0;
  }
  struct Push { VkDeviceAddress params, numbers, tiles; unsigned count, across; };
  struct Params { VkDeviceAddress scene, record, noise, last, next, motion, depth, skin; int w, h, fieldW, fieldH, motionW, motionH, motionWide, depthW, depthH, depthInverted, history, large; float scaleX, scaleY, keep, intensity; int style; float gain; int cols, rows, skinMode, turn; float memory, skinDetail, skinColour, restDetail, restColour, texture, skinFrom, calm, soft, softRadius, softDetail, softRed; int region, direct; };
  static_assert(sizeof(Params) == 208 && sizeof(Push) == 32);
  VkShaderModule code{}; std::array<VkPipeline, 13> shader{}; VkPipelineLayout layout{}; VkDescriptorSetLayout setLayout{}; VkDescriptorPool pool{}; std::array<VkDescriptorSet, 96> sets{}; /* AMD: a run's two pictures, a set for each run in flight */ // frame.comp, a pipeline for each op
  VkCuModuleNVX cuModule{}; std::vector<VkCuFunctionNVX> kernels;
  PFN_vkCreateCuModuleNVX vkCreateCuModuleNVX{}; PFN_vkCreateCuFunctionNVX vkCreateCuFunctionNVX{}; PFN_vkCmdCuLaunchKernelNVX vkCmdCuLaunchKernelNVX{}; PFN_vkDestroyCuFunctionNVX vkDestroyCuFunctionNVX{}; PFN_vkDestroyCuModuleNVX vkDestroyCuModuleNVX{};
  std::shared_ptr<Sized> net; std::shared_ptr<WeightsOf> weights;
  Memory own; uint64_t params{}, controls{}, last{}, kept{}; // this pass's, in words; last: its answer of the frame before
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
