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
// Model weights sets, as the forwarder's: the folder of Preset A's and Preset B's set for the next create (empty: the stock weights), what became of it
// (DlssNr::WeightsOutcome::Kind) and the lines for the log. A set's file here is WEIGHTS_CC_SMALL_FP8.B363EDC9.f5, made by rede/pesos.sh from its .diff.
void dlssnr_weights_select2(const wchar_t* a, const wchar_t* b);
int dlssnr_weights_outcome(int modelB);
int dlssnr_weights_take_log(char* to, int size);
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
// Networks let go of while the target FPS runs stay whole, so that the way back to a size is no new build. All of them have been idle since.
void KeepNetworks(unsigned most); // how many, every pass its own; 0, the default: none, as without it. F5_KEEP=<n> in its place (test only)
void DropKept();                  // what was kept is of no more use: another size, Preset or place
bool TookKept();                  // the last one asked for was such a one, and can run at once
void RestMemory(void* device, bool now); // once a call: what nothing has used for a while goes back to the driver; `now`: the device is about to go
}
