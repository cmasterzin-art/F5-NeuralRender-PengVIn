// What F5 changes in the picture at the host's upscaler: a line in PengVIn's log now and then. SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include "f5_seam.h"
struct F5Probe
{
    // Samples of `i`, which is in `layout` and stays there: ahead of F5 (which = 0) and after it (which = 1), in one call of the host.
    static void Take(const F5Seam& s, const F5Image& i, VkImageLayout layout, int which);
    static void Next(const F5Seam& s); // once a call, first: reports what has come back and says whether this call is sampled
    static void Drop();                // the device is idle
};
