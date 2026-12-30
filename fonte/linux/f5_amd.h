// The neural provider on AMD: DLSSNR-AMD (mochizuki0323, MIT) as PengVIn builds and installs it, through the adapter's C functions
// (PengVIn, crates/pengvin-vk/src/vk/dlssnr/bridge.cpp). F5's own kernels are NVIDIA's; every pass around the network is the same.
// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <vulkan/vulkan.h>
#include <string>
namespace F5Amd
{
bool On(); // the host said this is an AMD card
struct Picture { VkImage image; VkImageLayout layout; };
struct Vectors { VkImage image = VK_NULL_HANDLE; VkFormat format = VK_FORMAT_UNDEFINED; uint32_t width = 0, height = 0; float scale[2] {}; }; // SHADER_READ_ONLY_OPTIMAL
struct Tuning { float intensity = 1, structure = 1, tone = 1, skin = -1; int style = 0; bool mask = true; };
struct Net;
Net* Make(uint32_t w, uint32_t h, bool large); // built on a thread of its own; until it is done the picture passes unchanged
int Record(Net*, VkCommandBuffer, Picture in, Picture out, const Vectors&, bool reset, const Tuning&); // 1 the network ran, 0 not yet, -1 failed
void Drop(Net*); // let go some frames later; one that is not built yet never will be
void Tick(bool now); // once a call; `now`: the device is idle and about to go
std::string Status(); // what the menu says while there is no answer; empty: nothing to say
}
