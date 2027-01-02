#pragma once
// View held, then R3, on one controller: the menu. The other way round is the title's. tests/chord_test.cpp. SPDX-License-Identifier: GPL-3.0-only
#include <array>
#include <cstdint>
struct F5Chord
{
    static constexpr uint32_t View = 1u << 1, R3 = 1u << 13, Both = View | R3; // PENGVIN_PAD_VIEW, PENGVIN_PAD_RIGHT_THUMB
    // The buttons of a controller now, none when it is gone; true at the moment the menu is asked for
    bool Feed(uint32_t slot, uint32_t buttons)
    {
        if (slot >= pads.size()) return false;
        auto& p = pads[slot]; const bool now = !p.hidden && (p.was & Both) == View && (buttons & Both) == Both;
        p.was = buttons; if (now) p.hidden = true; else if (!(buttons & Both)) p.hidden = false;
        return now;
    }
    uint32_t Hidden(uint32_t slot) const { return slot < pads.size() && pads[slot].hidden ? Both : 0; } // what the title is not to see until both are up
    struct Pad { uint32_t was = 0; bool hidden = false; }; std::array<Pad, 8> pads {};
};
