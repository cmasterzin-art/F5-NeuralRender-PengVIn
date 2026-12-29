// "Stability": linux/steady.comp on the finished picture. SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "f5_seam.h"
struct F5Steady
{
    // `colour` in GENERAL, the guides in SHADER_READ_ONLY_OPTIMAL; all stay there. keep 0..1. False: the picture is as it was.
    static bool Run(const F5Seam& s, float keep);
    static void Drop(); // the device is idle
};
