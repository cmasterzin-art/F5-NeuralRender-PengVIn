import hashlib
import math
import struct
import subprocess
import sys
from pathlib import Path

data = Path(sys.argv[1]).read_bytes()
if (
    hashlib.sha256(data).hexdigest()
    != "7e966e2639dbec6596aa0bac3b8761137d2c40ca8cb4aca30df7ca10043c6e33"
):
    raise ValueError("Modelo CC_SMALL_FP8 desconhecido")
entries = {}
at = 16
for _ in range(struct.unpack_from("<I", data, 8)[0]):
    n = struct.unpack_from("<I", data, at)[0]
    name = data[at + 4 : at + 4 + n].decode()
    pos, size = struct.unpack_from("<QQ", data, at + 4 + n)
    at += 20 + n
    if ".layer0.layer." in name:
        entries.setdefault(name.split(".")[0].split("/")[-1], {})[
            name.split(".")[-2]
        ] = data[pos : pos + size]


def h(x):
    return (
        struct.unpack("<e", struct.pack("<e", x))[0]
        if abs(x) < 65520
        else math.copysign(math.inf, x)
    )


def halves(key):
    raw = entries[key]
    return struct.unpack("<%de" % (len(raw) // 2), raw)


def decode(b):
    e, m = divmod(b & 127, 8)
    assert (b & 127) != 127
    return (-1 if b >= 128 else 1) * ((8 + m) * 2 ** (e - 10) if e else m / 512)


def matrix(key, width):
    w = list(map(decode, entries[key]))
    return [w[i : i + width] for i in range(0, len(w), width)]


def flat(rows):
    return [x for row in rows for x in row]


from array import array

blocks = entries


def params(b, L):
    global entries
    entries = blocks["block" + str(b)]
    H = L // 32
    kind = 0 if b == 0 else 1 if b % 2 or b >= 22 else 2
    lift = []
    if b == 0:
        raw = halves("input_lift")
        lift = [
            [
                raw[
                    (c // 16) * 256
                    + 32 * (c % 8)
                    + 8 * ((k % 8) // 2)
                    + 4 * ((c // 8) % 2)
                    + k % 2
                    + 2 * (k // 8)
                ]
                for k in range(16)
            ]
            for c in range(32)
        ]
    expand = matrix("mlp_expand", L)
    mid = matrix("mlp_mid", 128) if H > 1 else []
    contract = matrix("mlp_contract", L if H > 1 else 128)
    qkv = matrix("qkv", L)
    proj = matrix("attn_out_proj", L)
    raw = halves("attn_pos_bias")
    bias = [
        [
            raw[
                m * 4096
                + (i // 16 * 4 + j // 16) * 256
                + (4 * (i % 8) + j % 8 // 2) * 8
                + j % 2
                + 2 * (i // 8 % 2)
                + 4 * (j // 8 % 2)
            ]
            for j in range(64)
        ]
        for m in range(H)
        for i in range(64)
    ]
    r = halves("residual_scale")
    rs = list(r[8 : 8 + L] if not any(r[:8]) else r[:L])
    ars = list(halves("attn_residual_scale")[:L])
    scale = list(map(h, struct.unpack_from("<%df" % H, entries["scalars_b"])))
    down = matrix("resample", L) if kind == 2 else []
    w = array(
        "f",
        flat(lift + expand + mid + contract + qkv + proj + bias)
        + rs
        + ars
        + scale
        + flat(down),
    )
    expected = (
        512 * (b == 0)
        + 8 * L * L
        + (128 * L + L * L if H > 1 else 128 * L)
        + 4096 * H
        + 2 * L
        + H
        + 2 * L * L * (kind == 2)
    )
    if len(w) != expected:
        raise ValueError((b, len(w), expected))

    return kind, w


def crop(image):
    rgb = subprocess.check_output(
        [
            "ffmpeg",
            "-nostdin",
            "-loglevel",
            "error",
            "-i",
            image,
            "-vf",
            "scale=256:256:force_original_aspect_ratio=increase,crop=256:256",
            "-frames:v",
            "1",
            "-pix_fmt",
            "rgb24",
            "-f",
            "rawvideo",
            "-",
        ]
    )
    return rgb


def input_noise(n, width=None):
    # Seed 0. Coordinate-based PCG streams and two Box-Muller pairs.
    import numpy as np

    y, x = np.indices((n, width or n), dtype=np.uint32)

    def pcg(v):
        return ((v >> ((v >> 28) + 4)) ^ v) * 0x108EF2D9

    z = pcg((x * 0x8DA6B343) ^ (y * 0xD8163841) ^ 0x243F6A88)
    key = (z >> 22) ^ z

    def u(m, b):
        v = pcg(key * m + b)
        return (((v >> 30) ^ (v >> 8)) + 1).astype("f") * 2**-24

    a, b, c, d = [
        u(m, j)
        for m, j in [
            (0x2C9277B5, 0xAC564B05),
            (0xFA6DC5F9, 0x4712A88E),
            (0xCAA5B80D, 0x21DD796B),
            (0x83232C31, 0x3463E0AC),
        ]
    ]
    r = np.sqrt(-2 * np.log(a))
    return (
        np.stack(
            (
                r * np.cos(2 * np.pi * b),
                r * np.sin(2 * np.pi * b),
                np.sqrt(-2 * np.log(c)) * np.cos(2 * np.pi * d),
            ),
            axis=-1,
        )
        .reshape(-1, 3)
        .astype("e")
    )
