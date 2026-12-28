// Loads libf5.so as PengVIn would, plays input, and paints what it draws to a PNG. menu_shot <so> <out prefix> <script>
#include <chrono>
// script words: insert | move:x,y | click:x,y | wheel:n | key:vk | wait:n | shot:name
#include <cmath>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <dlfcn.h>
#include <map>
#include <string>
#include <thread>
#include <vector>
#include "pengvin_mod.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "png_out.h"
constexpr int W = 1920, H = 1080;
struct Canvas { int w, h; std::vector<uint8_t> px; };
static std::map<uint32_t, Canvas> canvases; static uint32_t nextId = 1; static std::vector<float> fb(W * H * 3);
struct Clip { float x0, y0, x1, y1; }; static std::vector<Clip> clips; static size_t tris, meshes, badTex; static float mx = 10, my = 10; static uint32_t held; static bool focusOn, cursorOn; static uint32_t blocked;
static void logfn(uintptr_t, pengvin_log_level_t l, pengvin_utf8_t m) { printf("[host log %d] %.*s\n", (int) l, (int) m.len, (const char*) m.data); }
static uint32_t cc(uintptr_t, uint32_t w, uint32_t h) { canvases[nextId] = { (int) w, (int) h, std::vector<uint8_t>(size_t(w) * h * 4) }; return nextId++; }
static int32_t cur(uintptr_t, uint32_t id, uint32_t x, uint32_t y, uint32_t w, uint32_t h, const uint8_t* p, size_t n, uint32_t st) { auto i = canvases.find(id); if (i == canvases.end() || x + w > (uint32_t) i->second.w || y + h > (uint32_t) i->second.h || n < size_t(st) * (h - 1) + w * 4) { puts("BAD canvas_update_rect"); return 0; } for (uint32_t r = 0; r < h; ++r) memcpy(&i->second.px[(size_t(y + r) * i->second.w + x) * 4], p + size_t(r) * st, w * 4); return 1; }
static int32_t cu(uintptr_t c, uint32_t id, const uint8_t* p, size_t n, uint32_t st) { auto& k = canvases.at(id); return cur(c, id, 0, 0, k.w, k.h, p, n, st); }
static void cd(uintptr_t, uint32_t id) { canvases.erase(id); }
static void pc(uintptr_t, float x, float y, float w, float h) { clips.push_back({ x, y, x + w, y + h }); }
static void pp(uintptr_t) { clips.pop_back(); }
static void mesh(uintptr_t, uint32_t id, const pengvin_mesh_vertex_t* v, size_t nv, const uint32_t* ix, size_t ni)
{
    ++meshes; const Canvas* c = nullptr; if (id) { auto i = canvases.find(id); if (i == canvases.end()) { ++badTex; return; } c = &i->second; }
    const Clip k = clips.empty() ? Clip { 0, 0, W, H } : clips.back();
    for (size_t t = 0; t + 2 < ni; t += 3)
    {
        const auto &a = v[ix[t]], &b = v[ix[t + 1]], &d = v[ix[t + 2]]; const float ar = (b.x - a.x) * (d.y - a.y) - (b.y - a.y) * (d.x - a.x); if (std::fabs(ar) < 1e-6f) continue; ++tris;
        const int x0 = std::max({ 0, (int) std::floor(std::min({ a.x, b.x, d.x })), (int) k.x0 }), x1 = std::min({ W - 1, (int) std::ceil(std::max({ a.x, b.x, d.x })), (int) std::ceil(k.x1) - 1 });
        const int y0 = std::max({ 0, (int) std::floor(std::min({ a.y, b.y, d.y })), (int) k.y0 }), y1 = std::min({ H - 1, (int) std::ceil(std::max({ a.y, b.y, d.y })), (int) std::ceil(k.y1) - 1 });
        const auto top = [&](const auto& p, const auto& q) { return ar > 0 ? (p.y == q.y ? q.x > p.x : q.y < p.y) : (p.y == q.y ? q.x < p.x : q.y > p.y); };
        const bool ta = top(b, d), tb = top(d, a), td = top(a, b);
        for (int y = y0; y <= y1; ++y) for (int x = x0; x <= x1; ++x)
        {
            const float px = x + .5f, py = y + .5f; const float wa = ((b.x - px) * (d.y - py) - (b.y - py) * (d.x - px)) / ar, wb = ((d.x - px) * (a.y - py) - (d.y - py) * (a.x - px)) / ar, wd = 1 - wa - wb;
            if (wa < 0 || wb < 0 || wd < 0 || (wa == 0 && !ta) || (wb == 0 && !tb) || (wd == 0 && !td)) continue;
            float q[4] = { a.r * wa + b.r * wb + d.r * wd, a.g * wa + b.g * wb + d.g * wd, a.b * wa + b.b * wb + d.b * wd, a.a * wa + b.a * wb + d.a * wd };
            if (c) { const float u = (a.u * wa + b.u * wb + d.u * wd) * c->w - .5f, w = (a.v * wa + b.v * wb + d.v * wd) * c->h - .5f; const int iu = (int) std::floor(u), iv = (int) std::floor(w); const float fu = u - iu, fv = w - iv; for (int n = 0; n < 4; ++n) { auto s = [&](int X, int Y) { return c->px[(size_t(std::clamp(Y, 0, c->h - 1)) * c->w + std::clamp(X, 0, c->w - 1)) * 4 + n] / 255.f; }; q[n] *= (s(iu, iv) * (1 - fu) + s(iu + 1, iv) * fu) * (1 - fv) + (s(iu, iv + 1) * (1 - fu) + s(iu + 1, iv + 1) * fu) * fv; } }
            float* o = &fb[(size_t(y) * W + x) * 3]; for (int n = 0; n < 3; ++n) o[n] = o[n] * (1 - q[3]) + q[n] * q[3];
        }
    }
}
int main(int n, char** v)
{
    void* so = dlopen(v[1], RTLD_NOW); if (!so) { puts(dlerror()); return 1; }
    auto entry = (pengvin_mod_entry_fn) dlsym(so, "pengvin_mod_entry"); if (!entry) return 2;
    static pengvin_host_api_t h {}; h.abi_version = PENGVIN_MOD_ABI_VERSION; h.size = sizeof h; h.log = logfn;
    h.input.focus = [](uintptr_t, bool a) { focusOn = a; return true; }; h.input.block_title = [](uintptr_t, uint32_t m) { blocked = m; }; h.input.pointer_pos = [](float* x, float* y) { *x = mx; *y = my; return true; }; h.input.set_cursor_visible = [](uintptr_t, bool a) { cursorOn = a; }; h.input.window_focused = [] { return true; };
    h.input_more.mouse_buttons = [](uintptr_t) { return held; }; h.keyboard.key_text = [](uintptr_t, uint8_t vk, uint8_t, uint8_t* o, size_t) -> size_t { if (vk < 'A' || vk > 'Z') return 0; *o = vk + 32; return 1; };
    pengvin_mod_callbacks_t cb {}; cb.size = sizeof cb; if (!entry(&h, &cb)) { puts("entry refused"); return 3; }
    pengvin_overlay_t s {}; s.size = sizeof s; s.width = W; s.height = H; s.push_clip = pc; s.pop_clip = pp; s.canvas_create = cc; s.canvas_update = cu; s.canvas_update_rect = cur; s.canvas_destroy = cd; s.draw_mesh = mesh;
    double worst = 0, sum = 0; int frames = 0;
    const auto frame = [&] { for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) { float* o = &fb[(size_t(y) * W + x) * 3]; o[0] = .10f + .1f * y / H; o[1] = .16f; o[2] = .22f + .1f * x / W; } tris = meshes = 0; blocked = 0; const auto t = std::chrono::steady_clock::now(); cb.overlay(cb.user, &s); const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count(); if (frames++ > 3) { worst = std::max(worst, ms); sum += ms; } std::this_thread::sleep_for(std::chrono::milliseconds(16)); };
    const auto key = [&](uint8_t vk) { cb.on_key(cb.user, vk, true, 0, 0); frame(); frame(); cb.on_key(cb.user, vk, false, 0, 0); frame(); frame(); };
    for (int i = 0; i < 5; ++i) frame();
    for (int i = 3; i < n; ++i)
    {
        std::string a = v[i], k = a.substr(0, a.find(':')), p = a.find(':') == a.npos ? "" : a.substr(a.find(':') + 1);
        if (k == "insert") key(0x2D); else if (k == "key") key((uint8_t) std::stoi(p, nullptr, 0)); else if (k == "wait") for (int j = std::stoi(p); j--;) frame();
        else if (k == "move" || k == "click") { sscanf(p.c_str(), "%f,%f", &mx, &my); frame(); frame(); if (k == "click") { held = 1; frame(); frame(); held = 0; frame(); frame(); } }
        else if (k == "wheel") { cb.on_mouse(cb.user, 0, 0, 0, std::stoi(p)); frame(); frame(); }
        else if (k == "shot") { frame(); std::vector<uint8_t> o(fb.size()); for (size_t j = 0; j < o.size(); ++j) o[j] = (uint8_t) std::clamp(fb[j] * 255.f + .5f, 0.f, 255.f); const std::string f = std::string(v[2]) + p + ".png"; write_png(f.c_str(), W, H, o.data()); printf("%s: meshes %zu tris %zu canvases %zu badTex %zu focus %d cursor %d block %x\n", f.c_str(), meshes, tris, canvases.size(), badTex, focusOn, cursorOn, blocked); }
    }
    printf("frames %d, overlay incl. software paint avg %.1f ms worst %.1f ms\n", frames, sum / std::max(1, frames - 4), worst);
    cb.shutdown(cb.user); puts("shutdown ok");
}
