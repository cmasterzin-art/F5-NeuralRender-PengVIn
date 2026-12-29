#pragma once
// What the host hands F5 at the upscaler: the place of the NGX hooks (inputs/NVNGX_DLSS_Vk.cpp) on Windows. C ABI v1.
#include <stdint.h>
#include <vulkan/vulkan.h>
typedef struct F5Image { VkImage image; VkImageView view; VkFormat format; uint32_t aspect, width, height; } F5Image;
typedef struct F5Seam
{
    uint32_t size, before; // before: 1 ahead of the upscaler (colour is the input), 0 after it (colour is the output, GENERAL),
                           // 2 the finished picture at the present, tone-mapped and without the title's UI (GENERAL, output-sized)
    VkInstance instance; VkPhysicalDevice gpu; VkDevice device; VkCommandBuffer cmd;
    F5Image colour, depth, motion; // depth, motion and the colour before it: SHADER_READ_ONLY_OPTIMAL
    uint32_t render[2], output[2];
    float motionScale[2], jitter[2], preExposure, frameMs;
    uint32_t createFlags; // NVSDK_NGX_DLSS_Feature_Flags
    uint32_t reset, reconstruction, writesWithoutFormat; // reconstruction: 0 DLSS, 1 DLSS Ray Reconstruction, 2 FSR or another upscaler
    char gpuName[256]; uint32_t vendorId, deviceId; uint64_t vram;
} F5Seam;
// An AMD card: the network is DLSSNR-AMD's, which the host installed. Called once the library is
// open (no device yet) and again before the first picture of each device.
typedef struct F5AmdHost
{
    uint32_t size, family;
    VkInstance instance; VkPhysicalDevice gpu; VkDevice device; VkQueue queue;
    const void* queueContext; void* (*lock)(const void*); void (*unlock)(void*); // around a submission to the queue
    const char *library, *root; // the adapter and its folder
    int32_t network[2], layers[2]; // for Preset A and for Preset B: as the adapter numbers them, -1 where it is not installed
} F5AmdHost;
#ifdef __cplusplus
extern "C" {
#endif
// With before = 2: 1 when the picture was changed in place.
// 1: before was handled and *replaced is the picture for the upscaler (SHADER_READ_ONLY_OPTIMAL). 0 otherwise. Never throws.
int pengvin_f5_upscale_v1(const F5Seam* seam, F5Image* replaced);
// F5's own switch for NR at the upscaler: whether the call will read and write the picture.
int pengvin_f5_enabled_v1(void);
// F5's "Finished Picture": the host is to call with before = 2 at the present, and the upscaler's calls only tell F5 of it.
int pengvin_f5_finished_v1(void);
// The folder of the neural provider's files, before the first call above.
void pengvin_f5_model_root_v1(const char* folder);
void pengvin_f5_amd_v1(const F5AmdHost* host);
// Device about to go away, idle.
void pengvin_f5_device_gone_v1(VkDevice device);
#ifdef __cplusplus
}
#endif
