// "Stability": linux/steady.comp on the finished picture. SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "f5_seam.h"
struct F5Steady
{
    // `colour` in GENERAL, the guides in SHADER_READ_ONLY_OPTIMAL; all stay there. keep 0..1. False: the picture is as it was.
    static bool Run(const F5Seam& s, float keep, float white = 1, bool sharp = false, bool cut = false); // white: what counts as white in a picture in the title's own light; sharp: Superior Scaling's Detail made this picture; cut: a scene cut the title did not tell of
    static void Drop(); // the device is idle
};
