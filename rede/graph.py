import os
import struct, sys, numpy as np
from pathlib import Path
import encode as e, deep as d, nets

# graph.py <network .bin> <folder>: the network is told by its checksum (deep.py). LAST: the last block.
root = Path(sys.argv[2])
TABLE = nets.NETS[d.network]
LAST = len(TABLE) - 1
base = 72000000
constants = (root / "data").open("wb")
ops = []
compact = os.getenv("COMPACT") == "1"


def put(x, packed=False):
    off = base + constants.tell() // 4
    x = np.asarray(x, "f")
    if packed:
        v = np.searchsorted(d.lut[:127], abs(x)).astype("u1") | (
            np.signbit(x).astype("u1") << 7
        )
        assert np.array_equal(d.decode(v), x)
        x = v
    x.tofile(constants)
    return off


def alloc(size):
    global cur
    p = cur
    cur += size
    assert cur <= base
    return p


def op(
    count,
    code,
    x,
    w=0,
    k=0,
    l=1,
    g=1,
    m=0,
    s=-1,
    r=0,
    batch=1,
    pw=0,
    dst=None,
    size=None,
):
    if dst is None:
        dst = alloc(size or count)
    ops.append([count, code, x, dst, w, k, l, g, m, s, r, b, batch, pw, 0])
    return dst


def mm(x, mat, g=1, m=0, s=-1, r=0, rows=None):
    N, K = mat.shape
    M = rows or T
    assert M % 16 == 0 and N % (8 * g) == 0 and K % 16 == 0
    return op(
        M * N,
        0,
        x,
        0 if compact and K % 32 == 0 else put(mat),
        K,
        N,
        g,
        m,
        s,
        r,
        pw=put(mat, True) if K % 32 == 0 else 0,
    )


def attention(z, scale, bias, U=64):
    batch = T // U
    v = op(U * H, 1, z, put(scale), U, L, batch=batch, size=T * 3 * L)
    p = op(U * H * U, 14, v, put(bias), U, L, batch=batch, size=T * H * (U + 1))
    op(U * H, 2, v, 0, U, L, batch=batch, dst=p)
    return op(U * L, 3, v, p, U, L, batch=batch, size=T * L)


def ids(n, dx=0, dy=0):
    a = np.pad(np.arange(n * n).reshape(n, n), ((dy, dy), (dx, dx)), constant_values=-1)
    return (
        a.reshape(a.shape[0] // 8, 2, 4, -1, 2, 4)
        .transpose(0, 3, 1, 4, 2, 5)
        .reshape(-1)
    )


rgb = 3000000
x = rgb + 256**2 * 3
saved = 5000000
skips = {}
n = 256
tile = put(ids(8))
for b, (width, role, sx, sy, skip, level) in enumerate(TABLE):
    cur = 12000000
    if width >= 512:
        vit = role == nets.VIT
        T, L = (16, 1024) if vit or role == nets.DECODER else (64, 512)
        H = L // 32

        def raw(layer, suffix="", dtype="u1"):
            return np.frombuffer(
                d.entries[f"block{b}.layer{layer}.layer{suffix}.bin"], dtype
            )

        def weight(j, k):
            return d.decode(raw(j, ".weight")).reshape(-1, k)

        def gain(j):
            return put(raw(j, ".skip_weight", "<f2"))

        if b and TABLE[b - 1][0] == 256:
            x = op(T * L, 9, x, tile, l=L)
        if role == nets.DECODER:
            y = mm(x, weight(0, L), m=3)
            x = op(64 * 512, 5, y, l=512, s=skips[skip], r=gain(0))
        else:
            if vit:
                y = mm(x, weight(0, L), m=2)
                rec = raw(2)
                scales = rec[:128].view("<f4")
                wq = d.decode(rec[d.vi])
                bias = [0]
            else:
                wa, wb, wc = d.unpack_ff(raw(0))
                y = mm(mm(mm(x, wa), wb, 8, 1), wc, 8)
                scales = raw(2, ".tail", "<f4")
                wq = d.decode(raw(2, ".qkv")).reshape(-1, L)
                i, j = np.ogrid[:64, :64]
                perm = (
                    (4 * (i // 16) + j // 16) * 256
                    + (4 * (i % 8) + j % 8 // 2) * 8
                    + j % 2
                    + 2 * (i // 8 % 2)
                    + 4 * (j // 8 % 2)
                )
                bias = raw(2, ".attn_pos_bias", "<f2").reshape(H, -1)[:, perm]
            y = mm(y, weight(1, ops[-1][6]), s=x, r=gain(1))
            ctx = attention(mm(y, wq, m=3), scales, bias, T)
            layer = 4 if vit else 3
            x = mm(ctx, weight(layer, L), m=3 if role == nets.DOWN else 0, s=y, r=gain(layer))
            if role == nets.DOWN:
                skips[b] = op(T * L, 12, x, dst=saved)
                saved += T * L
                x = mm(op(16 * L, 4, x, l=L), weight(4, L), rows=16)
            if TABLE[b + 1][0] == 256:
                x = op(T * L, 10, x, tile, l=L, m=3)
    else:
        L = width
        up = role in (nets.UP, nets.POST)
        H = L // 32
        kind, data = e.params(b, L, 0 if b == 0 else 2 if role == nets.DOWN else 1)
        a = np.frombuffer(data, "f")

        def take(rows, k=1):
            global a
            z, a = a[: rows * k], a[rows * k :]
            return z.reshape(rows, k)

        def half(key):
            return np.frombuffer(e.entries[key], "<f2")

        if up:
            n *= 2
            if b == LAST:
                x = op(
                    n * n * L,
                    7,
                    x,
                    put(half("main_gain")),
                    n,
                    L,
                    s=skips[0],
                    r=put(half("skip_gain")),
                )
            else:
                gains = half("upsample_gain")
                if len(gains) < L:
                    gains = np.r_[half("residual_scale")[L:], gains]
                z = mm(
                    x,
                    d.decode(np.frombuffer(e.entries["resample"], "u1")).reshape(
                        L, 2 * L
                    ),
                    m=3,
                    rows=n * n // 4,
                )
                x = op(n * n * L, 6, z, k=n, l=L, s=skips[skip], r=put(gains))
        order = ids(n, 4 * sx, 4 * sy)
        index = put(order)
        T = len(order)
        x = op(T * (16 if b == 0 else L), 9, x, index, l=16 if b == 0 else L)
        if b == 0:
            x = mm(x, take(32, 16), m=3)
        expand = take(4 * L, L)
        mid = take(L, 128) if H > 1 else None
        contract = take(L, L if H > 1 else 128)
        qkv, proj, bias = take(3 * L, L), take(L, L), take(H, 4096)
        rs, ars, scale = put(take(L)), put(take(L)), take(H)
        z = mm(op(T * L, 12, x), expand, m=1)
        if H > 1:
            z = mm(z, mid, H)
        y = mm(z, contract, m=4, s=x, r=rs)
        ctx = attention(mm(op(T * L, 12, y), qkv, m=3), scale, bias)
        z = mm(ctx, proj, m=5 if H > 1 else 4, s=y, r=ars)
        if kind != 1:
            skips[b] = op(T * L, 10, z, index, l=L, dst=saved)
            saved += n * n * L
            v = order.reshape(-1, 4, 4, 4)[:, :, ::2, ::2].reshape(-1)
            idx = put(np.where(v < 0, -1, v // n // 2 * (n // 2) + v % n // 2))
            x = op(T * L // 4, 11, z, l=L)
            if kind == 2:
                x = mm(x, take(2 * L, L), rows=T // 4)
                L *= 2
            n //= 2
            x = op(T * L // 4, 10, x, idx, l=L, m=3)
        else:
            x = op(T * L, 10, z, index, l=L, m=3 if b == LAST else 0)
            if b == LAST:
                x = op(n * n * 3, 8, x, put(half("out_project")[:96]), s=rgb)
        assert not len(a)
    assert saved < 10000000
    # Persistent ping-pong between blocks
    length = (
        n * n * L if width < 512 else (16 * 1024 if role in (nets.VIT, nets.DOWN) else 64 * 512)
    )
    if b == LAST:
        length = n * n * 3
    assert length <= 1000000 and ops[-1][3] == x
    x = ops[-1][3] = 10000000 + (b % 2) * 1000000
print(len(ops), sum(bool(o[13]) for o in ops), constants.tell())
(root / "plan").write_bytes(
    struct.pack("<4I", base + constants.tell() // 4, len(ops), base, x)
    + np.asarray(ops, "<i4").tobytes()
)
