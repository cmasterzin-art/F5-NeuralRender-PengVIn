// What the Linux host (PengVIn, through its mod interface) tells F5, and nothing else.
#pragma once
#include <cstdint>
#include <string>
namespace F5Host
{
struct GpuInfo { uint32_t vendor = 0, device = 0; uint64_t vram = 0; std::string name; };
GpuInfo Gpu();
void SetGpu(const GpuInfo&);
bool Called(); // the host has handed F5 an upscaler's picture
// The skin mask read from the network (model/frame.comp): what the executor asks of the next pass.
struct Skin { bool on = false, show = false, first = true, last = true; float memory = 0, detail = 1, colour = 1, restDetail = 1, restColour = 1, texture = 0; };
inline Skin skin;
inline constexpr const char* NotCalled = "PengVIn has not sent F5 a picture yet. If this stays, turn on an upscaler in PengVIn (DLSS on NVIDIA) and restart the game.";
}
