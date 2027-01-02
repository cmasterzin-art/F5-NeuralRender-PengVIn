// Loads libf5.so as PengVIn would, plays input, and paints what it draws to a PNG. menu_shot <so> <out prefix> <script>
#include <chrono>
// script words: pad:mask | insert | move:x,y | click:x,y | down | up | wheel:n | key:vk | wait:n | shot:name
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
static int W = 1920, H = 1080; static bool gPaint = false; // F5_SIZE=WxH; triangles are painted only in the frame of a shot
struct Canvas { int w, h; std::vector<uint8_t> px; };
static std::map<uint32_t, Canvas> canvases; static uint32_t nextId = 1; static std::vector<uint8_t> fb;
#ifndef EDGE
#define EDGE float // -DEDGE=double: exact edges, to compare with
#endif
using Edge = EDGE;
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
    if (!gPaint) { tris += ni / 3; return; } const Clip k = clips.empty() ? Clip { 0, 0, (float) W, (float) H } : clips.back();
    // PengVIn's own steps (pengvin-canvas TriangleSetup, MeshTriangle, Canvas::blend). Each edge is measured from its own vertex: ImGui's antialiasing puts the inner line of a shape's right and bottom side
    // exactly on pixel centres, and an edge measured from the centre and divided by the area rounds to "outside" in both triangles there, which leaves holes no player sees.
    struct P { Edge x, y; }; const auto edge = [](P a, P b, P p) { return (b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x); }; const auto top = [](P a, P b) { return b.y < a.y || (b.y == a.y && b.x > a.x); };
    for (size_t t = 0; t + 2 < ni; t += 3)
    {
        const pengvin_mesh_vertex_t* q[3] { &v[ix[t]], &v[ix[t + 1]], &v[ix[t + 2]] }; const auto at = [&](int n) { return P { q[n]->x, q[n]->y }; }; Edge area = edge(at(0), at(1), at(2)); if (std::fabs(area) <= 1e-6f) continue; ++tris; if (area < 0) { std::swap(q[1], q[2]); area = -area; }
        const P p[3] { at(0), at(1), at(2) }; const bool tl[3] { top(p[1], p[2]), top(p[2], p[0]), top(p[0], p[1]) }; const float inv = 1 / (float) area;
        const int x0 = std::max({ 0, (int) std::floor(std::min({ p[0].x, p[1].x, p[2].x })), (int) std::round(k.x0) }), x1 = std::min({ W, (int) std::ceil(std::max({ p[0].x, p[1].x, p[2].x })), (int) std::round(k.x1) });
        const int y0 = std::max({ 0, (int) std::floor(std::min({ p[0].y, p[1].y, p[2].y })), (int) std::round(k.y0) }), y1 = std::min({ H, (int) std::ceil(std::max({ p[0].y, p[1].y, p[2].y })), (int) std::round(k.y1) });
        for (int y = y0; y < y1; ++y) for (int x = x0; x < x1; ++x)
        {
            const P m { x + (Edge) .5, y + (Edge) .5 }; const Edge e[3] { edge(p[1], p[2], m), edge(p[2], p[0], m), edge(p[0], p[1], m) }; if (!((e[0] > 0 || (e[0] == 0 && tl[0])) && (e[1] > 0 || (e[1] == 0 && tl[1])) && (e[2] > 0 || (e[2] == 0 && tl[2])))) continue;
            const auto mix = [&](auto f) { return q[0]->*f * ((float) e[0] * inv) + q[1]->*f * ((float) e[1] * inv) + q[2]->*f * ((float) e[2] * inv); }; float o[4] { mix(&pengvin_mesh_vertex_t::r), mix(&pengvin_mesh_vertex_t::g), mix(&pengvin_mesh_vertex_t::b), mix(&pengvin_mesh_vertex_t::a) };
            if (c)
            {
                const float u = std::clamp(std::clamp(mix(&pengvin_mesh_vertex_t::u), 0.f, 1.f) * c->w - .5f, 0.f, c->w - 1.f), w = std::clamp(std::clamp(mix(&pengvin_mesh_vertex_t::v), 0.f, 1.f) * c->h - .5f, 0.f, c->h - 1.f); const int iu = (int) u, iv = (int) w; const float fu = u - iu, fv = w - iv;
                const auto s = [&](int X, int Y, int n) { return c->px[(size_t(std::min(Y, c->h - 1)) * c->w + std::min(X, c->w - 1)) * 4 + n] / 255.f; }; for (int n = 0; n < 4; ++n) o[n] *= (s(iu, iv, n) * (1 - fu) + s(iu + 1, iv, n) * fu) * (1 - fv) + (s(iu, iv + 1, n) * (1 - fu) + s(iu + 1, iv + 1, n) * fu) * fv;
            }
            const auto byte = [](float f) { return (uint32_t) std::round(std::clamp(f, 0.f, 1.f) * 255.f); }; const uint32_t al = byte(o[3]); uint8_t* d = &fb[(size_t(y) * W + x) * 3]; for (int n = 0; n < 3; ++n) d[n] = (uint8_t) ((byte(o[n]) * al + d[n] * (255 - al) + 127) / 255);
        }
    }
}
int main(int n, char** v)
{
    if (const char* z = getenv("F5_SIZE")) sscanf(z, "%dx%d", &W, &H); fb.resize(size_t(W) * H * 3);
    void* so = dlopen(v[1], RTLD_NOW); if (!so) { puts(dlerror()); return 1; }
    auto entry = (pengvin_mod_entry_fn) dlsym(so, "pengvin_mod_entry"); if (!entry) return 2;
    static pengvin_host_api_t h {}; h.abi_version = PENGVIN_MOD_ABI_VERSION; h.size = sizeof h; h.log = logfn;
    h.input.focus = [](uintptr_t, bool a) { focusOn = a; return true; }; h.input.block_title = [](uintptr_t, uint32_t m) { blocked = m; }; h.input.pointer_pos = [](float* x, float* y) { *x = mx; *y = my; return true; }; h.input.set_cursor_visible = [](uintptr_t, bool a) { cursorOn = a; }; h.input.window_focused = [] { return true; };
    h.input_more.mouse_buttons = [](uintptr_t) { return held; }; h.keyboard.key_text = [](uintptr_t, uint8_t vk, uint8_t, uint8_t* o, size_t) -> size_t { if (vk >= '0' && vk <= '9') { *o = vk; return 1; } if (vk < 'A' || vk > 'Z') return 0; *o = vk + 32; return 1; };
    pengvin_mod_callbacks_t cb {}; cb.size = sizeof cb; if (!entry(&h, &cb)) { puts("entry refused"); return 3; }
    pengvin_overlay_t s {}; s.size = sizeof s; s.width = W; s.height = H; s.push_clip = pc; s.pop_clip = pp; s.canvas_create = cc; s.canvas_update = cu; s.canvas_update_rect = cur; s.canvas_destroy = cd; s.draw_mesh = mesh;
    double worst = 0, sum = 0; int frames = 0;
    const auto frame = [&] { if (gPaint) for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) { uint8_t* o = &fb[(size_t(y) * W + x) * 3]; o[0] = (uint8_t) (25.5f + 25.5f * y / H); o[1] = 41; o[2] = (uint8_t) (56 + 25.5f * x / W); } tris = meshes = 0; blocked = 0; const auto t = std::chrono::steady_clock::now(); cb.overlay(cb.user, &s); const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count(); if (frames++ > 3) { worst = std::max(worst, ms); sum += ms; } std::this_thread::sleep_for(std::chrono::milliseconds(2)); };
    const auto key = [&](uint8_t vk) { cb.on_key(cb.user, vk, true, 0, 0); frame(); frame(); cb.on_key(cb.user, vk, false, 0, 0); frame(); frame(); };
    for (int i = 0; i < 5; ++i) frame();
    for (int i = 3; i < n; ++i)
    {
        std::string a = v[i], k = a.substr(0, a.find(':')), p = a.find(':') == a.npos ? "" : a.substr(a.find(':') + 1);
        if (k == "insert") key(0x2D); else if (k == "key") key((uint8_t) std::stoi(p, nullptr, 0)); else if (k == "wait") for (int j = std::stoi(p); j--;) frame();
        else if (k == "move" || k == "click") { sscanf(p.c_str(), "%f,%f", &mx, &my); frame(); frame(); if (k == "click") { held = 1; frame(); frame(); held = 0; frame(); frame(); } }
        else if (k == "down" || k == "up") { held = k == "down"; frame(); frame(); }
        else if (k == "pad") { static pengvin_pad_t none {}; cb.on_gamepad(cb.user, 0, true, &none); frame(); pengvin_pad_t b {}; b.buttons = (uint32_t) std::stoul(p, nullptr, 0); cb.on_gamepad(cb.user, 0, true, &b); frame(); frame(); cb.on_gamepad(cb.user, 0, true, &none); frame(); frame(); }
        else if (k == "hold") { pengvin_pad_t b {}; b.buttons = (uint32_t) std::stoul(p, nullptr, 0); const uint32_t kept = cb.on_gamepad(cb.user, 0, true, &b); frame(); frame(); printf("hold %#x: kept from the title %#x, focus %d\n", b.buttons, kept, focusOn); }
        else if (k == "wheel") { cb.on_mouse(cb.user, 0, 0, 0, std::stoi(p)); frame(); frame(); }
        else if (k == "shot") { gPaint = true; frame(); gPaint = false; const std::string f = std::string(v[2]) + p + ".png"; write_png(f.c_str(), W, H, fb.data()); printf("%s: meshes %zu tris %zu canvases %zu badTex %zu focus %d cursor %d block %x\n", f.c_str(), meshes, tris, canvases.size(), badTex, focusOn, cursorOn, blocked); }
    }
    printf("frames %d, overlay incl. software paint avg %.1f ms worst %.1f ms\n", frames, sum / std::max(1, frames - 4), worst);
    cb.shutdown(cb.user); puts("shutdown ok");
}
