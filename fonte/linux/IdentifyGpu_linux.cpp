// The host's GPU, as it told the mod when its device was made (f5_host.h). No DXGI, no driver store, no NVAPI.
#include "pch.h"
#include <misc/IdentifyGpu.h>
#include "f5_host.h"
std::vector<GpuInformation> IdentifyGpu::getAllGpus()
{
    std::scoped_lock lock(mutex);
    if (cache.empty())
    {
        const auto gpu = F5Host::Gpu(); if (gpu.vendor == 0) return { GpuInformation {} };
        GpuInformation g {}; g.name = gpu.name; g.vendorId = (VendorId::Value) gpu.vendor; g.deviceId = gpu.device; g.dedicatedVramInBytes = gpu.vram;
        g.dlssCapable = gpu.vendor == 0x10DE; cache.push_back(g);
    }
    return cache;
}
GpuInformation IdentifyGpu::getPrimaryGpu() { return getAllGpus().front(); }
bool IdentifyGpu::isDetecting() { return false; }
void IdentifyGpu::getHardwareAdapter(IDXGIFactory*, IDXGIAdapter** a, D3D_FEATURE_LEVEL) { if (a) *a = nullptr; }
NTSTATUS IdentifyGpu::queryAdapterInfo(LUID, KMTQUERYADAPTERINFOTYPE, void*, UINT) { return (NTSTATUS) 0xC00000BB; }
void IdentifyGpu::updateD3d12Capabilities(D3d12Proxy::PFN_D3D12CreateDevice) {}
void IdentifyGpu::updateInt8Support(bool, bool) {}
