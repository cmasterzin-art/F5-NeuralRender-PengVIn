// What the Linux host (PengVIn, through its mod interface) tells F5, and nothing else.
#pragma once
#include <cstdint>
#include <string>
namespace F5Host
{
struct GpuInfo { uint32_t vendor = 0, device = 0; uint64_t vram = 0; std::string name; };
GpuInfo Gpu();
void SetGpu(const GpuInfo&);
}
