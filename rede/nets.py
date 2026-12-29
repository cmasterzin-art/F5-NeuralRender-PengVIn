"""The two networks of the DLL, block by block: (channels, kind, shift x, shift y, skip block, level). SPDX-License-Identifier: GPL-3.0-only
Shapes, shifts and skips follow DLSSNR-AMD (MIT, nr_native_plan_data*.hpp). Shifts are in tiles of 4 tokens; level k is the picture halved k times."""
PRE, PLAIN, DOWN, VIT, DECODER, UP, POST = range(7)
def net(down, vit, up, shifts):
    """down: blocks per level 1..5 of the way down; up: the same of the way back (level 5 .. 1)."""
    out = [(32, PRE, 0, 0, -1, 0)]; skips = {0: 0}; b = 1
    for k, n in enumerate(down):
        L = 32 << k
        for i in range(n): last = i == n - 1; out.append((L, DOWN if last else PLAIN, *shifts(b, i), -1, k + 1)); b += 1
        skips[k + 1] = b - 1
    for i in range(vit): out.append((1024, VIT, 0, 0, -1, 6)); b += 1
    for k, n in zip(range(5, 0, -1), up):
        L = 16 << k
        for i in range(n):
            first = i == 0; out.append((L, (DECODER if k == 5 else UP) if first else PLAIN, *shifts(b, i), skips[k] if first else -1, k)); b += 1
    out.append((32, POST, 1, 1, 0, 0)); return out
CYCLE = [(0, 0), (1, 1), (1, 0), (0, 1)]
def small(b, i):  # even blocks of the way down half a window aside; on the way back x and y in turn
    return (0, 0) if b == 19 else CYCLE[1] if b < 11 and b % 2 == 0 else (0, 0) if b < 11 else CYCLE[2 + b % 2]
def large(b, i): return (0, 0) if b == 39 else CYCLE[(i if b < 39 else b if b < 48 else b - 48 if b < 56 else b - 54 if b < 62 else b - 62) % 4]
SMALL = net((2, 2, 2, 2, 2), 8, (3, 2, 2, 2, 2), small)
LARGE = net((4, 4, 6, 8, 8), 8, (9, 8, 6, 4, 4), large)
NETS = {'CC_SMALL_FP8': SMALL, 'CC_SILVER_AARDWOLD': LARGE}
