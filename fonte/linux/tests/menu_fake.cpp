// photos only: answers for a neural pass that runs, loaded ahead of the library. F5_PACE=<state>,<scale>,<fps>: what the target FPS says
#include "f5_memory.h"
#include "f5_pace.h"
#include <cstdlib>
#include <optional>
static void Vram() { if (F5Memory::given.empty()) F5Memory::given.push_back({ 0, 0, 1503238553ull, 0 }); }
namespace F5Host { bool Called() { return true; } }
namespace DlssNr
{
bool IsRunningVk() { Vram(); return true; } std::optional<double> LastGpuTimeVk() { return 6.42; } const char* FailureReasonVk() { return ""; }
struct PaceInfo { F5Pace::State state = F5Pace::State::Off; float scale = 1, chosen = 1, target = 0; double fps = 0; unsigned changes = 0; };
PaceInfo PaceVk() { PaceInfo p; int s = 1; p.target = 60; if (const char* e = getenv("F5_PACE")) sscanf(e, "%d,%f,%lf", &s, &p.scale, &p.fps); p.state = F5Pace::State(s); return p; }
}
