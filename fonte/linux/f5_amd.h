// The neural provider on AMD: DLSSNR-AMD (mochizuki0323, MIT) as PengVIn builds and installs it, through the adapter's C functions
// (PengVIn, crates/pengvin-vk/src/vk/dlssnr/bridge.cpp). F5 runs that network itself where it can (linux/amd, neural/amd: its graph and kernels, F5's own
// input, answer, skin mask and resting bottom); the adapter stands in when the installed model, level or device cannot use the direct path.
// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <vulkan/vulkan.h>
#include <atomic>
#include <string>
struct Backend;
namespace F5Amd
{
bool On(); // the host said this is an AMD card
bool Bare(); // ... and the adapter runs: no Memory, no resting bottom, no skin mask of the network's
struct Picture { VkImage image; VkImageLayout layout; };
struct Vectors { VkImage image = VK_NULL_HANDLE; VkFormat format = VK_FORMAT_UNDEFINED; uint32_t width = 0, height = 0; float scale[2] {}; }; // SHADER_READ_ONLY_OPTIMAL
struct Tuning { float intensity = 1, structure = 1, tone = 1, skin = -1; int style = 0; bool mask = true; };
struct Net;
// `set`: the folder of a weights set for Preset B, or nothing; `got`: what became of it (DlssNr::WeightsOutcome), written when it is known.
Net* Make(uint32_t w, uint32_t h, bool large, const std::string& set = {}, std::atomic<int>* got = nullptr); // built on a thread of its own; until it is done the picture passes unchanged
int Record(Net*, VkCommandBuffer, Picture in, Picture out, const Vectors&, bool reset, const Tuning&, unsigned long long frame, unsigned pass); // 1 the network ran, 0 not yet, -1 failed
Backend* Own(Net*&, bool rests); // F5's own network once it is built, else null; `rests`: its bottom is to rest every other frame, for which it may be built anew
void Drop(Net*, bool idle = false); // let go some frames later, or at the next call if the card is idle; one that is not built yet never will be
void Tick(bool now); // once a call; `now`: the device is idle and about to go
std::string Status(); // what the menu says while there is no answer; empty: nothing to say
}
