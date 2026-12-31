// SPDX-License-Identifier: GPL-3.0-only
// A sampled *picture* includes all its passes. An odd interval samples both sides of Reuse Bottleneck.
// Recording and reporting are serialized by F5Host::Lock. The driver is never asked to wait for a sample.
#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <map>
#include <string>
#include <vector>
#include <vulkan/vulkan.h>

struct Parts {
  static constexpr unsigned most = 512, slots = 32, gap = 31, window = 128;
  enum Stage { Prepare, Infer, Temporal, Skin, Compose, Copy, Sync, Total, Count };
  static constexpr const char *labels[] = {"prepare", "inference", "temporal", "skin", "compose", "copies", "sync", "total"};
  struct Mark { Stage stage; std::string kernel; };
  struct Sample {
    unsigned long long frame{};
    std::string key;
    std::vector<Mark> marks;
  };
  struct Series {
    std::array<double, window> values{};
    unsigned count = 0, pos = 0;
    void add(double v) {
      values[pos] = v;
      pos = (pos + 1) % window;
      count = std::min(count + 1, window);
    }
    std::string stats(const char *name) const {
      if (!count) return {};
      auto a = values;
      std::sort(a.begin(), a.begin() + count);
      double sum = 0;
      for (unsigned i = 0; i < count; ++i) sum += a[i];
      char s[144];
      std::snprintf(s, sizeof s, " %s=%.3f/%.3f/%.3f", name, sum / count,
                    a[(95 * count + 99) / 100 - 1], a[(99 * count + 99) / 100 - 1]);
      return s;
    }
  };
  struct Group {
    std::array<Series, Count> stages;
    std::map<std::string, double> kernels;
    unsigned fresh = 0;
    unsigned long long last = 0;
  };
  VkDevice d{};
  VkQueryPool pool{};
  double period{};
  std::array<Sample, slots> samples;
  std::map<std::string, Group> data;
  unsigned active = slots;
  unsigned long long polled = 0;

  void collect(Sample &sample, const uint64_t *times) {
    const size_t n = sample.marks.size();
    if (n < 2 || !std::is_sorted(times, times + n) || (times[n - 1] - times[0]) * period >= 1000.) return;
    if (data.size() >= 64 && !data.count(sample.key))
      data.erase(std::min_element(data.begin(), data.end(), [](const auto &a, const auto &b) { return a.second.last < b.second.last; }));
    auto &group = data[sample.key];
    double took[Count]{};
    bool used[Count]{};
    for (size_t i = 1; i < n; ++i) {
      const auto &m = sample.marks[i];
      const double ms = (times[i] - times[i - 1]) * period;
      took[m.stage] += ms;
      used[m.stage] = true;
      if (!m.kernel.empty()) group.kernels[m.kernel] += ms;
    }
    took[Total] = (times[n - 1] - times[0]) * period;
    used[Total] = true;
    for (unsigned i = 0; i < Count; ++i) if (used[i]) group.stages[i].add(took[i]);
    group.last = sample.frame;
    ++group.fresh;
  }

  bool begin(VkDevice device, VkPhysicalDevice gpu, VkCommandBuffer cmd, unsigned long long frame) {
    active = slots;
    if (device != d && d) return false;
    if (frame % gap != 1) return false;
    if (!d) {
      VkPhysicalDeviceProperties p;
      vkGetPhysicalDeviceProperties(gpu, &p);
      if (!p.limits.timestampComputeAndGraphics || p.limits.timestampPeriod <= 0) return false;
      VkQueryPoolCreateInfo qi{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
      qi.queryType = VK_QUERY_TYPE_TIMESTAMP;
      qi.queryCount = most * slots;
      if (vkCreateQueryPool(device, &qi, nullptr, &pool) != VK_SUCCESS) return false;
      period = p.limits.timestampPeriod * 1e-6;
      d = device;
    }
    if (polled != frame) {
      polled = frame;
      for (unsigned i = 0; i < slots; ++i) {
        auto &s = samples[i];
        if (s.marks.empty() || frame - s.frame < 16) continue;
        uint64_t t[most];
        const auto count = uint32_t(s.marks.size());
        const VkResult rc = vkGetQueryPoolResults(d, pool, i * most, count, sizeof t, t, sizeof *t, VK_QUERY_RESULT_64_BIT);
        if (rc == VK_NOT_READY) continue;
        if (rc == VK_SUCCESS && !s.key.empty()) collect(s, t);
        s.marks.clear();
      }
    }
    for (unsigned i = 0; i < slots; ++i) if (samples[i].marks.empty()) {
      active = i;
      auto &s = samples[i];
      s.frame = frame;
      s.key.clear(); // committed only when a full recording succeeds
      vkCmdResetQueryPool(cmd, pool, i * most, most);
      mark(cmd, Total);
      return true;
    }
    return false;
  }
  void mark(VkCommandBuffer cmd, Stage stage, const char *kernel = "") {
    if (active == slots) return;
    auto &m = samples[active].marks;
    if (m.size() == most) { active = slots; return; } // discard incomplete samples
    vkCmdWriteTimestamp(cmd, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, pool, active * most + unsigned(m.size()));
    m.push_back({stage, kernel});
  }
  void finish(unsigned pass, unsigned w, unsigned h, bool large, int network, int layers, const char *reuse) {
    if (active == slots) return;
    char s[155];
    std::snprintf(s, sizeof s, "pass=%u %ux%u Preset %c network=%d layers=%d reuse=%s", pass, w, h,
                  large ? 'A' : 'B', network, layers, reuse);
    samples[active].key = s;
    active = slots;
  }
  std::string line() {
    std::string out;
    for (auto &[key, group] : data) {
      if (!group.fresh) continue;
      if (!out.empty()) out += "\nF5-METER ";
      out += key + " ms(mean/p95/p99) n=" + std::to_string(group.stages[Total].count);
      for (unsigned i = 0; i < Count; ++i) out += group.stages[i].stats(labels[i]);
      if (!group.kernels.empty()) out += " kernels(ms/run)";
      for (auto &[name, sum] : group.kernels) {
        char s[140];
        std::snprintf(s, sizeof s, " %.96s=%.3f", name.c_str(), sum / group.fresh);
        out += s;
      }
      group.kernels.clear();
      group.fresh = 0;
    }
    return out;
  }
  void drop() {
    if (pool) vkDestroyQueryPool(d, pool, nullptr);
    *this = {};
  }
};
