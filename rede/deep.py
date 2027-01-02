"""Run weight decoding for B9-B21."""

from pathlib import Path
import hashlib, os, struct, sys
import numpy as np

model = sys.argv[1]
data = Path(model).read_bytes()
network = {
    "7e966e2639dbec6596aa0bac3b8761137d2c40ca8cb4aca30df7ca10043c6e33": "CC_SMALL_FP8",
    "2b41c888cf4155b8958c665ba64018ab0bd25c85fc71a2b6db86d0d04d1f7fbd": "CC_SILVER_AARDWOLD",
}.get(hashlib.sha256(data).hexdigest()) or os.getenv("NETWORK")  # NETWORK: a weights set over that network (pesos.sh)
if not network:
    raise ValueError("unknown network file: " + model)
entries = {}
at = 16
for _ in range(struct.unpack_from("<I", data, 8)[0]):
    n = struct.unpack_from("<I", data, at)[0]
    name = data[at + 4 : at + 4 + n].decode()
    start, size = struct.unpack_from("<QQ", data, at + 4 + n)
    at += 20 + n
    entries[name.split("/")[-1]] = memoryview(data)[start : start + size]


def h(x):
    with np.errstate(over="ignore"):
        return np.asarray(x, dtype=np.float16).astype(np.float32)


def q(v):
    x = h(v)
    d = np.exp2(np.floor(np.log2(np.maximum(abs(x), 0.015625))) - 3)
    return np.clip(np.rint(x / d) * d, -448, 448)


def lookup():
    a = np.arange(256)
    e, m = (a & 127) // 8, a % 8
    return (
        np.where(a >= 128, -1.0, 1.0)
        * np.where(e, (8 + m) * np.exp2(e.astype(float) - 10), m / 512)
    ).astype("f")


lut = lookup()


def decode(a):
    if np.any((a & 127) == 127):
        raise ValueError("FP8 NaN")
    return lut[a]


def bits(x, positions):
    return sum(((x >> i) & 1) << p for i, p in enumerate(positions))


# The raw FFWD and ViT QKV tables use a different byte layout from packed GEMMs.
def unpack_ff(raw):
    g, r, k = np.ogrid[:8, :64, :512]
    a = (
        bits(k, [0, 4, 5, 1, 2, 14, 15, 16, 17])
        + bits(r, [3, 6, 7, 8, 9, 10])
        + g * 2048
    )
    g, j, r = np.ogrid[:8, :256, :64]
    b = (
        262144
        + g * 16384
        + bits(r, [1, 0, 4, 5, 2, 13])
        + bits(j, [6, 3, 9, 7, 8, 10, 11, 12])
    )
    g, n, j = np.ogrid[:8, :64, :256]
    c = (
        393216
        + g * 16384
        + bits(j, [0, 1, 2, 4, 5, 11, 12, 13])
        + bits(n, [6, 7, 8, 3, 9, 10])
    )
    assert np.unique(np.concatenate([v.ravel() for v in [a, b, c]])).size == raw.size
    return [decode(raw[x]).reshape(-1, x.shape[-1]) for x in (a, b, c)]


def vit_indices():
    part, row, k = np.ogrid[:3, :1024, :1024]
    idx = (
        128
        + (3 * (row // 32 + (k // 32) * 32) + part) * 1024
        + bits(k, [0, 4, 5, 1, 2])
        + bits(row, [6, 7, 8, 3, 9])
    )
    assert np.all(np.bincount(idx.ravel() - 128, minlength=3145728) == 1)
    return idx.reshape(3072, 1024)


vi = vit_indices()
