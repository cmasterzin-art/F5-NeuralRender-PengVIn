// F5 as a native PengVIn mod: the original menu (menu/menu_common.cpp) drawn through the host's overlay, opened with
// F5's own shortcut (Insert). ImGui's draw data goes out as meshes, its textures as canvases; input comes from the host.
#include "f5_version.h"
#include "pch.h"
#include <Config.h>
#include <Logger.h>
#include <State.h>
#include <Util.h>
#include <hooks/Reflex_Hooks.h>
#include <imgui/imgui.h>
#include <imgui/imgui_impl_win32.h>
#include <imgui/imgui_internal.h>
#include <menu/input/input_system.h>
#include <menu/menu_common.h>
#include <array>
#include <fstream>
#include "f5_chord.h"
#include "f5_host.h"
#define PENGVIN_NO_STATIC_ASSERT
#include "pengvin_mod.h"

namespace
{
const pengvin_host_api_t* gHost = nullptr;
std::mutex gInputLock;
struct Key { bool down = false, pressed = false, released = false; };
struct Input { std::array<Key, 256> keys; std::array<Key, 5> buttons; float wheel = 0, x = -FLT_MAX, y = -FLT_MAX; std::string text; int lastPressed = 0; bool focused = true; uint32_t pad = 0, padTaps = 0; float stickX = 0, stickY = 0; bool hasPad = false; } gIn, gFrame;
F5Chord gChord; static_assert(F5Chord::View == PENGVIN_PAD_VIEW && F5Chord::R3 == PENGVIN_PAD_RIGHT_THUMB);
std::array<pengvin_pad_t, 8> gPads {}; uint32_t gPadsOn = 0;
float gWidth = 0, gHeight = 0; bool gFailed = false;

void Say(pengvin_log_level_t level, const std::string& s) { if (gHost) gHost->log(gHost->ctx, level, { (const uint8_t*) s.data(), s.size() }); }
void Press(int vk, bool down, bool repeat) { auto& k = gIn.keys[vk]; if (down && !k.down && !repeat) { k.pressed = true; gIn.lastPressed = vk; } if (!down && k.down) k.released = true; k.down = down; }
bool Visible() { return !gFailed && MenuCommon::IsVisible(); }

ImGuiKey KeyOf(int vk)
{
    if (vk >= '0' && vk <= '9') return (ImGuiKey) (ImGuiKey_0 + vk - '0');
    if (vk >= 'A' && vk <= 'Z') return (ImGuiKey) (ImGuiKey_A + vk - 'A');
    if (vk >= 0x60 && vk <= 0x69) return (ImGuiKey) (ImGuiKey_Keypad0 + vk - 0x60);
    if (vk >= 0x70 && vk <= 0x7B) return (ImGuiKey) (ImGuiKey_F1 + vk - 0x70);
    switch (vk)
    {
    case 8: return ImGuiKey_Backspace; case 9: return ImGuiKey_Tab; case 13: return ImGuiKey_Enter; case 27: return ImGuiKey_Escape; case 32: return ImGuiKey_Space;
    case 33: return ImGuiKey_PageUp; case 34: return ImGuiKey_PageDown; case 35: return ImGuiKey_End; case 36: return ImGuiKey_Home; case 37: return ImGuiKey_LeftArrow;
    case 38: return ImGuiKey_UpArrow; case 39: return ImGuiKey_RightArrow; case 40: return ImGuiKey_DownArrow; case 45: return ImGuiKey_Insert; case 46: return ImGuiKey_Delete;
    case 0xA0: return ImGuiKey_LeftShift; case 0xA1: return ImGuiKey_RightShift; case 0xA2: return ImGuiKey_LeftCtrl; case 0xA3: return ImGuiKey_RightCtrl; case 0xA4: return ImGuiKey_LeftAlt; case 0xA5: return ImGuiKey_RightAlt;
    case 0xBA: return ImGuiKey_Semicolon; case 0xBB: return ImGuiKey_Equal; case 0xBC: return ImGuiKey_Comma; case 0xBD: return ImGuiKey_Minus; case 0xBE: return ImGuiKey_Period; case 0xBF: return ImGuiKey_Slash;
    case 0xC0: return ImGuiKey_GraveAccent; case 0xDB: return ImGuiKey_LeftBracket; case 0xDC: return ImGuiKey_Backslash; case 0xDD: return ImGuiKey_RightBracket; case 0xDE: return ImGuiKey_Apostrophe;
    case 0x6A: return ImGuiKey_KeypadMultiply; case 0x6B: return ImGuiKey_KeypadAdd; case 0x6D: return ImGuiKey_KeypadSubtract; case 0x6E: return ImGuiKey_KeypadDecimal; case 0x6F: return ImGuiKey_KeypadDivide;
    default: return ImGuiKey_None;
    }
}

// ImGui 1.92 owns its textures and says what changed; each becomes a host canvas (id 0 is "no texture" on both sides).
void Textures(const pengvin_overlay_t* s, ImDrawData* data)
{
    if (!data->Textures) return;
    for (ImTextureData* t : *data->Textures)
    {
        if (t->Status == ImTextureStatus_OK || t->Status == ImTextureStatus_Destroyed) continue;
        const uint32_t old = (uint32_t) t->GetTexID();
        if (t->Status == ImTextureStatus_WantDestroy) { if (t->UnusedFrames < 3) continue; if (old) s->canvas_destroy(s->ctx, old); t->SetTexID(ImTextureID_Invalid); t->SetStatus(ImTextureStatus_Destroyed); continue; }
        IM_ASSERT(t->Format == ImTextureFormat_RGBA32);
        const uint32_t stride = (uint32_t) t->GetPitch();
        if (t->Status == ImTextureStatus_WantCreate)
        {
            const uint32_t id = s->canvas_create(s->ctx, t->Width, t->Height);
            if (!id || !s->canvas_update(s->ctx, id, (const uint8_t*) t->GetPixels(), size_t(stride) * t->Height, stride)) { if (id) s->canvas_destroy(s->ctx, id); continue; }
            t->SetTexID(id); t->SetStatus(ImTextureStatus_OK); continue;
        }
        const auto& r = t->UpdateRect; const size_t bytes = size_t(stride) * (r.h - 1) + size_t(r.w) * 4;
        if (s->canvas_update_rect(s->ctx, old, r.x, r.y, r.w, r.h, (const uint8_t*) t->GetPixelsAt(r.x, r.y), bytes, stride)) t->SetStatus(ImTextureStatus_OK);
    }
}

void Draw(const pengvin_overlay_t* s, ImDrawData* data)
{
    static std::vector<pengvin_mesh_vertex_t> v; static std::vector<uint32_t> idx; static std::vector<uint32_t> map;
    for (const ImDrawList* list : data->CmdLists)
        for (const ImDrawCmd& c : list->CmdBuffer)
        {
            if (c.UserCallback) { if (c.UserCallback != ImDrawCallback_ResetRenderState) c.UserCallback(list, &c); continue; }
            const float x0 = std::max(c.ClipRect.x - data->DisplayPos.x, 0.0f), y0 = std::max(c.ClipRect.y - data->DisplayPos.y, 0.0f), x1 = std::min(c.ClipRect.z - data->DisplayPos.x, s->width), y1 = std::min(c.ClipRect.w - data->DisplayPos.y, s->height);
            if (x1 <= x0 || y1 <= y0 || !c.ElemCount) continue;
            // Only the vertices this command uses, renumbered: the host caps a mesh at 65536 of them.
            map.assign(list->VtxBuffer.Size, ~0u); v.clear(); idx.clear();
            const uint32_t id = (uint32_t) c.GetTexID();
            const auto flush = [&] { if (idx.size() >= 3) s->draw_mesh(s->ctx, id, v.data(), v.size(), idx.data(), idx.size()); v.clear(); idx.clear(); std::fill(map.begin(), map.end(), ~0u); };
            s->push_clip(s->ctx, x0, y0, x1 - x0, y1 - y0);
            for (unsigned i = 0; i + 2 < c.ElemCount; i += 3)
            {
                if (v.size() + 3 > 65536 || idx.size() + 3 > 262144) flush();
                for (unsigned k = 0; k < 3; ++k)
                {
                    const uint32_t n = c.VtxOffset + list->IdxBuffer[c.IdxOffset + i + k];
                    if (map[n] == ~0u) { const auto& p = list->VtxBuffer[n]; map[n] = (uint32_t) v.size(); v.push_back({ p.pos.x - data->DisplayPos.x, p.pos.y - data->DisplayPos.y, p.uv.x, p.uv.y, ((p.col >> IM_COL32_R_SHIFT) & 255) / 255.0f, ((p.col >> IM_COL32_G_SHIFT) & 255) / 255.0f, ((p.col >> IM_COL32_B_SHIFT) & 255) / 255.0f, ((p.col >> IM_COL32_A_SHIFT) & 255) / 255.0f }); }
                    idx.push_back(map[n]);
                }
            }
            flush(); s->pop_clip(s->ctx);
        }
}

// Tests only: with F5_TEST_INPUT set to a file, each new line of it is one input, 2 frames a step ("key 45", "click x y").
struct TestInput { std::ifstream file; int step = 0, vk = 0; float x = 0, y = 0; };
TestInput* Test() { static TestInput* t = [] () -> TestInput* { const char* f = getenv("F5_TEST_INPUT"); if (!f) return nullptr; auto* r = new TestInput; r->file.open(f); return r; }(); return t; }
void PlayTest(TestInput& t)
{
    std::lock_guard g(gInputLock);
    if (t.step == 0)
    {
        std::string line; if (!std::getline(t.file, line)) { t.file.clear(); return; }
        t.vk = 0; if (sscanf(line.c_str(), "key %d", &t.vk) != 1 && sscanf(line.c_str(), "click %f %f", &t.x, &t.y) != 2) return;
        t.step = 12; if (t.vk) Press(t.vk, true, false); return;
    }
    if (--t.step == 6 && t.vk) Press(t.vk, false, false);
}

void Overlay(uintptr_t, const pengvin_overlay_t* s)
{
    if (gFailed) return;
    try
    {
        gWidth = s->width; gHeight = s->height;
        auto& state = State::Instance(); state.screenWidth = s->width; state.screenHeight = s->height; state.vulkanPresentCount.fetch_add(1, std::memory_order_relaxed);
        if (!MenuCommon::IsInited()) { MenuCommon::VulkanInited(); MenuCommon::Init(Util::GetProcessWindow(), false); auto& io = ImGui::GetIO(); io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures | ImGuiBackendFlags_RendererHasVtxOffset; Say(PENGVIN_LOG_INFO, "F5: original menu ready"); }
        ImGui::GetIO().BackendFlags |= ImGuiBackendFlags_RendererHasTextures | ImGuiBackendFlags_RendererHasVtxOffset;
        ImGui::GetPlatformIO().Renderer_TextureMaxWidth = ImGui::GetPlatformIO().Renderer_TextureMaxHeight = 8192;
        if (auto* t = Test()) PlayTest(*t);
        const bool was = Visible();
        std::unique_lock calm(F5Host::Lock(), std::defer_lock); if (was) (void) calm.try_lock_for(std::chrono::milliseconds(20)); // the recording thread reads the settings the menu writes
        const bool shown = MenuCommon::RenderMenu(); if (calm) calm.unlock();
        if (shown) { ImGui::Render(); auto* d = ImGui::GetDrawData(); Textures(s, d); Draw(s, d); }
        const bool on = Visible(); const auto& in = gHost->input;
        if (auto* t = Test(); t && t->step == 1)
        {
            std::string say = std::format("test: visible {} host focus {} mouse {:.0f},{:.0f} hovered {:#x}", on, in.window_focused(), ImGui::GetIO().MousePos.x, ImGui::GetIO().MousePos.y, (unsigned) ImGui::GetCurrentContext()->HoveredIdPreviousFrame);
            for (auto* w : ImGui::GetCurrentContext()->Windows) if (w->WasActive) say += std::format(" [{} {:.0f},{:.0f} {:.0f}x{:.0f}]", w->Name, w->Pos.x, w->Pos.y, w->Size.x, w->Size.y);
            Say(PENGVIN_LOG_INFO, say);
        }
        if (on != was) { in.focus(in.ctx, on); in.set_cursor_visible(in.ctx, on); }
        if (on) in.block_title(in.ctx, PENGVIN_BLOCK_KEYBOARD | PENGVIN_BLOCK_MOUSE | PENGVIN_BLOCK_ALL_PAD);
    }
    catch (const std::exception& e) { gFailed = true; gHost->input.focus(gHost->input.ctx, false); gHost->input.set_cursor_visible(gHost->input.ctx, false); Say(PENGVIN_LOG_ERROR, std::string("F5 menu stopped: ") + e.what()); }
}

bool OnKey(uintptr_t, uint8_t vk, bool down, uint16_t repeats, uint8_t mods)
{
    std::lock_guard g(gInputLock); const bool open = Visible();
    Press(vk, down, repeats > 0);
    if (vk == 0x10 || vk == 0xA0 || vk == 0xA1) Press(0x10, down, true); if (vk == 0x11 || vk == 0xA2 || vk == 0xA3) Press(0x11, down, true); if (vk == 0x12 || vk == 0xA4 || vk == 0xA5) Press(0x12, down, true);
    if (open && down && !(mods & (PENGVIN_MOD_CTRL | PENGVIN_MOD_ALT)) && gHost->size >= offsetof(pengvin_host_api_t, net))
    { uint8_t b[16]; const size_t n = gHost->keyboard.key_text(gHost->keyboard.ctx, vk, mods, b, sizeof b); if (n && n <= sizeof b && b[0] >= 32) gIn.text.append((char*) b, n); }
    return open || vk == Config::Instance()->ShortcutKey.value_or_default();
}
bool OnMouse(uintptr_t, uint8_t, int32_t, int32_t, int32_t wheel) { std::lock_guard g(gInputLock); if (!Visible()) return false; gIn.wheel += (float) wheel; return true; }
// Pads drive the menu while it is open; every connected one counts, and the game sees none of their buttons meanwhile
uint32_t OnPad(uintptr_t, uint32_t slot, bool connected, pengvin_pad_t* pad)
{
    if (slot >= gPads.size()) return 0;
    std::lock_guard g(gInputLock); const uint32_t before = gPads[slot].buttons;
    gPads[slot] = connected && pad ? *pad : pengvin_pad_t {}; gPadsOn = connected ? gPadsOn | 1u << slot : gPadsOn & ~(1u << slot);
    gIn.padTaps |= gPads[slot].buttons & ~before; gIn.hasPad = gPadsOn != 0; gIn.pad = 0; gIn.stickX = gIn.stickY = 0;
    for (const auto& p : gPads) { gIn.pad |= p.buttons; if (std::fabs(p.left_x) > std::fabs(gIn.stickX)) gIn.stickX = p.left_x; if (std::fabs(p.left_y) > std::fabs(gIn.stickY)) gIn.stickY = p.left_y; }
    // The menu takes its key at a press and lets it go at a release, both of which may come in one frame
    auto& c = *Config::Instance(); const int key = c.ShortcutKey.value_or_default(); // without one the chord has nothing to press, and the game keeps its buttons
    if (gChord.Feed(slot, c.MenuPadChord.value_or_default() && key > 0 && key < 256 ? gPads[slot].buttons : 0)) { Press(key, true, false); Press(key, false, false); }
    return Visible() ? PENGVIN_PAD_ALL_BUTTONS : gChord.Hidden(slot);
}
void Shutdown(uintptr_t) { gFailed = true; if (MenuCommon::IsInited()) { State::Instance().isShuttingDown = true; MenuCommon::Shutdown(); } CloseLogger(); }
}

namespace OptiInput
{
bool Initialize(HWND, bool) { return true; }
void BeginFrame(HWND, bool)
{
    std::lock_guard g(gInputLock); const auto& in = gHost->input; float x, y;
    gIn.focused = in.window_focused();
    if (in.pointer_pos(&x, &y)) { gIn.x = x * F5_POINTER_X; gIn.y = y * F5_POINTER_Y; }
    uint32_t held = gHost->input_more.mouse_buttons(gHost->input_more.ctx);
    if (const auto* t = Test(); t && t->x > 0) { gIn.focused = true; gIn.x = t->x; gIn.y = t->y; held = !t->vk && t->step > 3 && t->step < 9; }
    for (int i = 0; i < 5; ++i) { auto& b = gIn.buttons[i]; const bool d = held >> i & 1; b.pressed = d && !b.down; b.released = !d && b.down; b.down = d; }
    gFrame = gIn; for (auto& k : gIn.keys) k.pressed = k.released = false; gIn.wheel = 0; gIn.text.clear(); gIn.lastPressed = 0; gIn.padTaps = 0;
}
void EndFrame(bool) {}
void ResetMenuInputTransientState() { gFrame.text.clear(); gFrame.wheel = 0; }
bool IsKeyPressed(int vk) { return vk > 0 && vk < 256 && gFrame.keys[vk].pressed; }
bool IsKeyReleased(int vk) { return vk > 0 && vk < 256 && gFrame.keys[vk].released; }
int GetLastPressedKey() { return gFrame.lastPressed; }
POINT GetMouseScreenPos() { return { (LONG) gFrame.x, (LONG) gFrame.y }; }
void FeedImGui(bool visible)
{
    ImGuiIO& io = ImGui::GetIO(); io.MouseDrawCursor = false;
    if (!visible) { io.ClearEventsQueue(); io.ClearInputKeys(); io.ClearInputMouse(); return; }
    const auto& f = gFrame; io.AddFocusEvent(f.focused); if (!f.focused) { io.AddMousePosEvent(-FLT_MAX, -FLT_MAX); return; }
    const auto down = [&](int vk) { return f.keys[vk].down; };
    io.AddKeyEvent(ImGuiMod_Ctrl, down(0x11) || down(0xA2) || down(0xA3)); io.AddKeyEvent(ImGuiMod_Shift, down(0x10) || down(0xA0) || down(0xA1)); io.AddKeyEvent(ImGuiMod_Alt, down(0x12) || down(0xA4) || down(0xA5));
    io.AddMousePosEvent(f.x, f.y); if (f.wheel) io.AddMouseWheelEvent(0, f.wheel);
    for (int i = 0; i < 5; ++i) io.AddMouseButtonEvent(i, f.buttons[i].down || f.buttons[i].pressed);
    for (int vk = 0; vk < 256; ++vk) if (const auto k = KeyOf(vk); k != ImGuiKey_None) io.AddKeyEvent(k, f.keys[vk].down || f.keys[vk].pressed);
    if (!f.text.empty()) io.AddInputCharactersUTF8(f.text.c_str());
    io.BackendFlags = f.hasPad ? io.BackendFlags | ImGuiBackendFlags_HasGamepad : io.BackendFlags & ~ImGuiBackendFlags_HasGamepad;
    static constexpr std::pair<uint32_t, ImGuiKey> kPad[] = { { PENGVIN_PAD_MENU, ImGuiKey_GamepadStart }, { PENGVIN_PAD_VIEW, ImGuiKey_GamepadBack }, { PENGVIN_PAD_A, ImGuiKey_GamepadFaceDown }, { PENGVIN_PAD_B, ImGuiKey_GamepadFaceRight }, { PENGVIN_PAD_X, ImGuiKey_GamepadFaceLeft }, { PENGVIN_PAD_Y, ImGuiKey_GamepadFaceUp }, { PENGVIN_PAD_DPAD_UP, ImGuiKey_GamepadDpadUp }, { PENGVIN_PAD_DPAD_DOWN, ImGuiKey_GamepadDpadDown }, { PENGVIN_PAD_DPAD_LEFT, ImGuiKey_GamepadDpadLeft }, { PENGVIN_PAD_DPAD_RIGHT, ImGuiKey_GamepadDpadRight }, { PENGVIN_PAD_LEFT_SHOULDER, ImGuiKey_GamepadL1 }, { PENGVIN_PAD_RIGHT_SHOULDER, ImGuiKey_GamepadR1 }, { PENGVIN_PAD_LEFT_THUMB, ImGuiKey_GamepadL3 }, { PENGVIN_PAD_RIGHT_THUMB, ImGuiKey_GamepadR3 } };
    for (const auto& [bit, key] : kPad) io.AddKeyEvent(key, ((f.pad | f.padTaps) & bit) != 0);
    const auto stick = [&](ImGuiKey key, float v) { v = std::clamp((v - 0.25f) / 0.7f, 0.0f, 1.0f); io.AddKeyAnalogEvent(key, v > 0.1f, v); };
    stick(ImGuiKey_GamepadLStickLeft, -f.stickX); stick(ImGuiKey_GamepadLStickRight, f.stickX); stick(ImGuiKey_GamepadLStickUp, f.stickY); stick(ImGuiKey_GamepadLStickDown, -f.stickY);
}
}

bool ImGui_ImplWin32_Init(void*) { auto& io = ImGui::GetIO(); io.BackendPlatformName = "f5_pengvin"; io.DisplaySize = { gWidth, gHeight }; return true; }
void ImGui_ImplWin32_Shutdown() {}
void ImGui_ImplWin32_NewFrame()
{
    static auto last = std::chrono::steady_clock::now(); const auto now = std::chrono::steady_clock::now(); auto& io = ImGui::GetIO();
    io.DisplaySize = { gWidth, gHeight }; io.DeltaTime = std::clamp(std::chrono::duration<float>(now - last).count(), 1e-4f, 0.25f); last = now;
}

namespace F5Host
{
static std::mutex gGpuLock; static GpuInfo gGpu;
GpuInfo Gpu() { std::lock_guard g(gGpuLock); return gGpu; }
void SetGpu(const GpuInfo& i) { std::lock_guard g(gGpuLock); gGpu = i; }
}

extern "C" __attribute__((visibility("default"))) bool pengvin_mod_entry(const pengvin_host_api_t* host, pengvin_mod_callbacks_t* cb)
{
    if (host->abi_version != PENGVIN_MOD_ABI_VERSION || host->size < offsetof(pengvin_host_api_t, pause_menu)) return false;
    gHost = host;
    try
    {
        auto& s = State::Instance(); s.isRunningOnLinux = true; s.api = API::Vulkan; s.swapchainApi = API::Vulkan;
        auto* c = Config::Instance(); c->MainDllPath.set_volatile_value(Util::DllPath().parent_path().wstring()); PrepareLogger();
        // dllmain.cpp's own start values; the host presents and generates frames, and nothing here goes to the network
        c->CheckForUpdate.set_volatile_value(false); s.activeFgInput = FGInput::NoFG; s.activeFgOutput = FGOutput::NoFG;
        for (int i = 0; i < 300; ++i) { s.frameTimes.push_back(0.0); s.upscaleTimes.push_back(0.0); }
    }
    catch (const std::exception& e) { Say(PENGVIN_LOG_ERROR, std::string("F5 could not start: ") + e.what()); return false; }
    cb->overlay = Overlay; cb->on_key = OnKey; cb->on_mouse = OnMouse; cb->on_gamepad = OnPad; cb->shutdown = Shutdown;
    Say(PENGVIN_LOG_INFO, "F5 " F5_PORT_VERSION " (Linux port of v0.1.43): settings in " + Util::DllPath().parent_path().string()); return true;
}
