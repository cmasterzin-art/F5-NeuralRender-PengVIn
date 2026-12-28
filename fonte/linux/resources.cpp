// RCDATA entries of OptiScaler.rc and compact_view.rc, embedded at build time.
#include "pch.h"
#define F5_EMBED(sym, file) extern "C" const unsigned char sym[], sym##_end[]; __asm__(".section .rodata\n.global " #sym "\n.balign 16\n" #sym ":\n.incbin \"" file "\"\n.global " #sym "_end\n" #sym "_end:\n.byte 0\n.previous\n");
F5_EMBED(f5r_zh, "menu/font/Zh-Regular.ttf")
F5_EMBED(f5r_COMPACT_PANEL, "menu/rml/panel.rml")
F5_EMBED(f5r_COMPACT_SIDE, "menu/rml/side.rml")
F5_EMBED(f5r_COMPACT_FULL, "menu/rml/full.rml")
F5_EMBED(f5r_COMPACT_PARTS, "menu/rml/parts.rml")
F5_EMBED(f5r_COMPACT_BASE, "menu/rml/base.rcss")
F5_EMBED(f5r_COMPACT_RESET, "menu/rml/reset.svg")
F5_EMBED(f5r_COMPACT_ARROW, "menu/rml/arrow.svg")
F5_EMBED(f5r_COMPACT_CLOSE, "menu/rml/close.svg")
F5_EMBED(f5r_COMPACT_FORWARD, "menu/rml/forward.svg")
F5_EMBED(f5r_COMPACT_TECH, "menu/rml/../../../themes/tech/theme.rcss")
const F5Resource* F5FindResource(const char* name)
{
    static const F5Resource all[] = { { nullptr, 200, f5r_zh, size_t(f5r_zh_end - f5r_zh) },
        { "COMPACT_PANEL", 0, f5r_COMPACT_PANEL, size_t(f5r_COMPACT_PANEL_end - f5r_COMPACT_PANEL) },
        { "COMPACT_SIDE", 0, f5r_COMPACT_SIDE, size_t(f5r_COMPACT_SIDE_end - f5r_COMPACT_SIDE) },
        { "COMPACT_FULL", 0, f5r_COMPACT_FULL, size_t(f5r_COMPACT_FULL_end - f5r_COMPACT_FULL) },
        { "COMPACT_PARTS", 0, f5r_COMPACT_PARTS, size_t(f5r_COMPACT_PARTS_end - f5r_COMPACT_PARTS) },
        { "COMPACT_BASE", 0, f5r_COMPACT_BASE, size_t(f5r_COMPACT_BASE_end - f5r_COMPACT_BASE) },
        { "COMPACT_RESET", 0, f5r_COMPACT_RESET, size_t(f5r_COMPACT_RESET_end - f5r_COMPACT_RESET) },
        { "COMPACT_ARROW", 0, f5r_COMPACT_ARROW, size_t(f5r_COMPACT_ARROW_end - f5r_COMPACT_ARROW) },
        { "COMPACT_CLOSE", 0, f5r_COMPACT_CLOSE, size_t(f5r_COMPACT_CLOSE_end - f5r_COMPACT_CLOSE) },
        { "COMPACT_FORWARD", 0, f5r_COMPACT_FORWARD, size_t(f5r_COMPACT_FORWARD_end - f5r_COMPACT_FORWARD) },
        { "COMPACT_TECH", 0, f5r_COMPACT_TECH, size_t(f5r_COMPACT_TECH_end - f5r_COMPACT_TECH) },
    };
    for (const auto& r : all) if ((uintptr_t) name < 65536 ? r.id == (int) (uintptr_t) name : r.name && !strcmp(r.name, name)) return &r;
    return nullptr;
}
