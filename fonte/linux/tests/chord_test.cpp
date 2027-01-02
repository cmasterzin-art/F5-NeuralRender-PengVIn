// View + R3 on a controller, without one: f5_chord.h.
#include "f5_chord.h"
#include <cassert>
int main()
{
    constexpr uint32_t View = 1u << 1, R3 = 1u << 13, A = 1u << 14;
    { F5Chord c; assert(!c.Feed(0, View)); assert(c.Hidden(0) == 0); assert(c.Feed(0, View | R3)); assert(!c.Feed(0, View | R3)); // view_then_r3, and once
      assert(c.Hidden(0) == (View | R3)); c.Feed(0, R3 | A); assert(c.Hidden(0) == (View | R3)); c.Feed(0, A); assert(c.Hidden(0) == 0); } // hidden until both are up
    { F5Chord c; assert(!c.Feed(0, R3)); assert(!c.Feed(0, View | R3)); assert(c.Hidden(0) == 0); } // r3_then_view
    { F5Chord c; assert(!c.Feed(0, View)); assert(!c.Feed(1, R3)); assert(!c.Feed(1, View | R3)); } // two_pads
    { F5Chord c; c.Feed(0, View); assert(c.Feed(0, View | R3)); c.Feed(0, 0); assert(c.Hidden(0) == 0); c.Feed(0, View); assert(c.Feed(0, View | R3)); } // disconnect_clears
    { F5Chord c; c.Feed(0, View); c.Feed(0, View | R3); c.Feed(0, View); assert(!c.Feed(0, View | R3)); } // R3 twice under one View is one
    { F5Chord c; assert(!c.Feed(99, View | R3)); assert(c.Hidden(99) == 0); }
}
