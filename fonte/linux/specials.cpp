// The few symbols linux/absent.py cannot type: overloads, constructors of D3D-only classes, UWP backend, type infos.
#include "pch.h"
#include <State.h>
#include <framegen/f5low/F5Low.h>
#include <hooks/Reflex_Hooks.h>
#include <imgui/imgui.h>
void ImGui_BindUwpKeyUp(void (*)(unsigned int)) {}
bool ImGui_ImplUwp_Init(void*) { return false; }
void ImGui_ImplUwp_NewFrame(ImVec2) {}
void ImGui_ImplUwp_Shutdown() {}
// dynamic_cast targets that no object ever has here
struct F5NeverA { virtual ~F5NeverA(); }; F5NeverA::~F5NeverA() {}
__asm__(".weak _ZTI16FlipMeterFG_Dx12\n.set _ZTI16FlipMeterFG_Dx12, _ZTI8F5NeverA\n.weak _ZTI12DLSSDFeature\n.set _ZTI12DLSSDFeature, _ZTI8F5NeverA\n");
extern "C" void f5_no_hudcopy() __asm__("_ZN12HudCopy_Dx12D1Ev"); void f5_no_hudcopy() {}
std::string F5Low::DlssgFilesMissing() { return "f5low.dll (a Windows D3D12 library)"; }
std::string F5Low::IntelFilesMissing() { return "f5low.dll (a Windows D3D12 library)"; }
std::optional<TimingEntry> ReflexHooks::timingData[TimingType::TimingTypeCOUNT];
#include <dlssnr/DlssNrVitReuse.h>
namespace DlssNrNative { DlssNrVitReuse::Filter& VitFilter() { static DlssNrVitReuse::Filter off; return off; } }
// The parameter table the executor hands the neural provider: F5's own one, never NVIDIA's (inputs/NVNGX_DLSS_Vk.cpp's own fallback)
#include <NVNGX_Parameter.h>
extern "C" NVSDK_NGX_Result NVSDK_NGX_VULKAN_AllocateParameters(NVSDK_NGX_Parameter** out) { if (!out) return NVSDK_NGX_Result_FAIL_InvalidParameter; *out = new NVNGX_Parameters(API::Vulkan, false); return NVSDK_NGX_Result_Success; }
extern "C" NVSDK_NGX_Result NVSDK_NGX_VULKAN_DestroyParameters(NVSDK_NGX_Parameter* p) { if (!p) return NVSDK_NGX_Result_Fail; delete static_cast<NVNGX_Parameters*>(p); return NVSDK_NGX_Result_Success; }
// Asked for a queue F5's own frame generation would present from; the host presents here
extern "C" VkBool32 vkGetPhysicalDeviceWin32PresentationSupportKHR(VkPhysicalDevice, uint32_t) { return VK_FALSE; }
