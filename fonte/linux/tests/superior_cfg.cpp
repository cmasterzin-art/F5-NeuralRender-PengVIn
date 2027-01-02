// Changes a setting of the running library, as the menu does (for gpu_superior.cpp).
#include "pch.h"
#include <Config.h>
#include <dlfcn.h>
extern "C" void bench_set(void* so, const char* key, float v)
{
    auto at = (Config* (*) ()) dlsym(so, "_ZN6Config8InstanceEv"); if (!at) return; auto& c = *at(); const std::string k = key;
    if (k == "Preset") c.DlssNrSuperiorScalingPreset = (uint32_t) v; else if (k == "Transfer") c.DlssNrTransfer = (uint32_t) v; else if (k == "Scale") c.DlssNrWorkingScale = v; else if (k == "Enabled") c.DlssNrEnabled = v != 0;
    else if (k == "Vit") c.DlssNrVitEvery = (uint32_t) v; else if (k == "Native") c.DlssNrSuperiorAtNative = v != 0; else if (k == "Passes") c.DlssNrPasses = (uint32_t) v; else if (k == "Model") c.DlssNrPreset = (uint32_t) v; else if (k == "Edges") c.DlssNrSpatialCompression = v != 0; else if (k == "Target") c.DlssNrTargetFps = v; else if (k == "Cut") c.DlssNrSceneCut = (uint32_t) v; else if (k == "WeightsB") c.DlssNrWeightsSetB = std::string(v == 1 ? "RealPhoto-R7-EMA500" : v == 2 ? "Controle" : v == 3 ? "Quebrado" : ""); else if (k == "Reuse") c.DlssNrDetailReuse = v != 0;
}
extern "C" void bench_status(void* so, char* out, size_t n)
{
    std::string s; if (auto at = (std::string (*)()) dlsym(so, "_ZN6DlssNr16SuperiorStatusVkB5cxx11Ev")) s = at(); if (auto why = (const char* (*) ()) dlsym(so, "_ZN6DlssNr15FailureReasonVkEv")) if (const char* w = why(); w && *w) s += std::string(" [NR off: ") + w + "]"; snprintf(out, n, "%s", s.c_str());
}
