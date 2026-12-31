#pragma once
// The neural provider's surface: the functions the Windows forwarder (nvngx.dll_dlssnr.dll) exports for Vulkan, same signatures.
#include <cstdint>
#include <filesystem>
#include <string>
extern "C"
{
int dlssnr_vk_probe(const wchar_t* model);
int dlssnr_vk_init(const wchar_t* model, const wchar_t* dataPath, void* instance, void* physicalDevice, void* device, int sdk);
void* dlssnr_vk_create(void* cmd, void* params, unsigned int width, unsigned int height, int preset, float intensity, int style, float structure, float tone, float skin, int autoMask, int uiCorrection);
int dlssnr_vk_evaluate_v2(void* cmd, void* feature, void* params, void* colour, void* depth, void* motion, void* output, unsigned int width, unsigned int height, unsigned int depthW, unsigned int depthH, unsigned int motionW, unsigned int motionH, unsigned int depthX, unsigned int depthY, unsigned int motionX, unsigned int motionY, int depthInverted, int reset, float intensity, int style, float structure, float tone, float skin, int autoMask, float mvX, float mvY);
void dlssnr_vk_release(void* feature);
int dlssnr_vk_shutdown(void* device);
void dlssnr_vk_forget();
}
namespace F5Host
{
std::filesystem::path ModelRoot(); // what the host said, $F5_MODEL, or <F5 folder>/neural
void SetModelRoot(const std::filesystem::path&);
// The title's own vectors this frame, and what turns one into a fraction of the picture (the executor's scale cannot say)
struct TitleMotion { void* image = nullptr; float scale[2] {}; };
void SetTitleMotion(const TitleMotion&);
struct ModelCounters { unsigned long long evaluated = 0, answers = 0, resets = 0; unsigned features = 0; };
ModelCounters Counters();
std::string NetworkParts(); // on AMD: where a run's time went since the last call, step by step; or nothing
struct Ground { void* memory = nullptr; uint32_t type = 0; uint64_t from = 0, near = 0, end = 0; }; // the part of the network's working memory that holds nothing between two runs; the picture its answer goes to ends before `near`
Ground GroundOf(void* feature); // none on AMD, whose network is built beside the frames
void RestMemory(void* device, bool now); // once a call: what nothing has used for a while goes back to the driver; `now`: the device is about to go
}
