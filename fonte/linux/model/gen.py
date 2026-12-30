#!/usr/bin/env python3
"""gen.py: the network's kernels (g.ptx) and the place of every weight (net_plan.h). planner.hpp lays the network out for a picture of any size.

Token tiles. Tokens go in 4x4 tiles (16 rows), channels in chunks of 32. One warp owns one tile: lane l has q=l%4, g=l/4, the rows g and g+8, and
the channels 8j+2q, 8j+2q+1 for j=0..3 of a chunk. Those are the lanes in which mma.m16n8k32 leaves its result, so a result feeds the next product
without moving; the k order inside 32 is permuted alike in inputs and weights, which mma does not notice.
  FP8:      512 bytes per chunk, 16 per lane: {g: j0 j1, g+8: j0 j1, g: j2 j3, g+8: j2 j3}
  binary16: 1024 bytes per chunk, two halves (j0 j1), (j2 j3), in each 16 per lane: {g: ja, g+8: ja, g: jb, g+8: jb}
Every block keeps its tensors in the order of its own windows. Going from one order to another costs an index per tile (or per token when the
resolution changes); -1 is a token outside the picture, which is zero. ctaid.x is the tile, ctaid.y the chunk of columns or the head."""
import array, os, struct, sys, zlib
import attn
D = os.path.dirname(os.path.abspath(__file__)); 
import nets
COUNT, CODE, SRC, DST, W0, K_, L_, GROUPS, MODE, SKIP, GAIN, BLOCK, BATCH, PACKED = range(14)
FUSE = 128                  # largest L whose feed-forward and qkv run in one kernel
AHEAD = 16                  # loads run this many chunks ahead of the products
kernels = {}; order = []; shapes = {}

class Ker:
    def __init__(s, name, params, half=False):
        s.name = name; s.params = params; s.b = []; s.n = 0; s.regs = {'b64': [], 'b32': [], 'f32': [], 'b16': [], 'pred': []}; s.half = half
        for p, t in params: s.o(f'ld.param.u64 {p},[P_{p}];'); s.regs['b64'].append(p)
        s.l = s.op('mov.u32', '%laneid'); s.q = s.op('and.b32', s.l, 3); s.g = s.op('shr.u32', s.l, 2); s.tx = s.op('mov.u32', '%ctaid.y'); s.t = s.op('mov.u32', '%ctaid.x')
        if half: s.p = s.op('bfe.u32', s.op('mov.u32', '%tid.x'), 5, 1)   # two warps share a tile and a chunk of columns: warp p has j = 2p, 2p+1
        s.l16 = s.op('mul.wide.u32', s.l, 16, t='b64'); s.fz = s.op('mov.f32', '0f00000000', t='f32'); s.consts = {}
    def o(s, *l): s.b += l
    def r(s, t='b32'):
        s.n += 1; x = {'b64': 'p', 'b32': 'r', 'f32': 'f', 'b16': 'h', 'pred': 'c'}[t] + '_' + str(s.n); s.regs[t].append(x); return x
    def op(s, ins, *a, t='b32'): d = s.r(t); s.o(f"{ins} {d},{','.join(map(str, a))};"); return d
    def k(s, v):   # the same binary16 twice
        if v not in s.consts: u = struct.unpack('<H', struct.pack('<e', v))[0]; s.consts[v] = s.op('mov.b32', u | u << 16)
        return s.consts[v]
    def at(s, base, *terms):   # base + sum of register * number
        for r, m in terms: base = s.op('add.u64', base, s.op('mul.wide.u32', r, m, t='b64'), t='b64')
        return base
    def lane(s, p): return s.op('add.u64', p, s.l16, t='b64')
    def load(s, n, p, off=0): d = [s.r() for _ in range(n)]; s.o(f"ld.global.v{n}.b32 {{{','.join(d)}}},[{p}+{off}];"); return d
    def store(s, p, off, d): s.o(f"st.global.v{len(d)}.b32 [{p}+{off}],{{{','.join(d)}}};")
    def split(s, z): a, b = s.r('b16'), s.r('b16'); s.o(f'mov.b32 {{{a},{b}}},{z};'); return a, b
    def f32(s, z): return [s.op('cvt.f32.f16', h, t='f32') for h in s.split(z)]
    def h2(s, a, b): return s.op('cvt.rn.f16x2.f32', b, a)   # low half first
    def h1(s, f): return s.op('cvt.f32.f16', s.op('cvt.rn.f16.f32', f, t='b16'), t='f32')   # round one float to binary16
    def pack(s, zs):   # zs[j] = (row g, row g+8), two binary16 each -> FP8 words; four j make a chunk, two j half of one
        e = [[s.op('cvt.rn.satfinite.e4m3x2.f16x2', z, t='b16') for z in p] for p in zs]
        return [s.op('mov.b32', f'{{{e[j][r]},{e[j+1][r]}}}') for j in range(0, len(zs), 2) for r in range(2)]
    def unpack(s, a):
        w = [s.split(x) for x in a]; return [tuple(s.op('cvt.rn.f16x2.e4m3x2', w[j // 2 * 2 + r][j % 2]) for r in range(2)) for j in range(len(a))]
    def mma(s, d, a, b):
        n = [s.r('f32') for _ in range(4)]
        s.o(f"mma.sync.aligned.m16n8k32.row.col.f32.e4m3.e4m3.f32 {{{','.join(n)}}},{{{','.join(a)}}},{{{','.join(b)}}},{{{','.join(d)}}};"); return n
    def gemm(s, A, W, off, o):   # chunk o of the output, all inputs in registers; weights [pair of 8 columns][k chunk][512 bytes]
        out = []
        for jp in range(2):
            d = [[s.fz] * 4, [s.fz] * 4]
            for c, a in enumerate(A): w = s.load(4, W, off + ((o * 2 + jp) * len(A) + c) * 512); d = [s.mma(d[0], a, w[:2]), s.mma(d[1], a, w[2:])]
            out += d
        return out
    # What follows a product: d[j] = sums (row g: 2, row g+8: 2) -> (row g, row g+8), rounded to binary16
    def h(s, D): return [(s.h2(d[0], d[1]), s.h2(d[2], d[3])) for d in D]
    def act(s, D):   # exact in single binary16 roundings for every input (checked over all 65536)
        def one(x):
            u = s.op('min.f16x2', s.op('max.f16x2', x, s.k(-4.)), s.k(4.)); t = s.op('fma.rn.f16x2', s.op('abs.f16x2', u), s.k(-.055908203125), s.k(.447265625))
            return s.op('mul.rn.f16x2', x, s.op('fma.rn.f16x2', u, t, s.k(.89453125)))
        return [tuple(one(x) for x in p) for p in s.h(D)]
    def vit(s, D):
        F = lambda v: '0f%08X' % struct.unpack('<I', struct.pack('<f', v))[0]; M = lambda i, *a: s.op(i, *a, t='f32')
        def one(z):
            u = M('min.f32', M('max.f32', z, F(-4.)), F(4.)); a = M('mul.rn.f32', M('mul.rn.f32', M('abs.f32', u), F(-.055908203125)), u)
            return M('mul.rn.f32', z, M('add.rn.f32', M('add.rn.f32', a, M('mul.rn.f32', u, F(.447265625))), F(.89453125)))
        return s.h([[one(z) for z in d] for d in D])
    def res16(s, D, S, G):   # round(round(skip * gain) + sum)
        r = []
        for d, p, g in zip(D, S, G):
            e = []
            for i, x in enumerate(p): a, b = s.f32(s.op('mul.rn.f16x2', x, g)); e.append(s.h2(s.op('add.rn.f32', a, d[2 * i], t='f32'), s.op('add.rn.f32', b, d[2 * i + 1], t='f32')))
            r.append(tuple(e))
        return r
    def res0(s, D, S, G):   # round(sum + skip * gain); FP8 * binary16 is exact in a float, so fma rounds as mul then add
        r = []
        for d, p, g in zip(D, S, G):
            G2 = s.f32(g); r.append(tuple(s.h2(*[s.op('fma.rn.f32', v, w, d[2 * i + k], t='f32') for k, (v, w) in enumerate(zip(s.f32(x), G2))]) for i, x in enumerate(p)))
        return r
    def index(s, I, *terms): i = s.op('ld.global.u32', f'[{s.at(I, *terms)}]'); v = s.r('pred'); s.o(f'setp.ge.s32 {v},{i},0;'); return s.op('max.s32', i, 0), v
    def mask(s, a, v): return a if v is None else [s.op('selp.b32', x, 0, v) for x in a]
    def shuffle(s, a, m): return s.op('shfl.sync.idx.b32', a, s.op('xor.b32', s.l, m), 31, '0xffffffff')
    def text(s):
        out = [f".visible .entry {s.name}({','.join(f'.param .u64 P_{p}' for p, _ in s.params)}){{"]
        for t, l in s.regs.items(): out += [f".reg .{t} {','.join(l[i:i+20])};" for i in range(0, len(l), 20)]
        return '\n'.join(out + s.b + ['ret;', '}'])

def kernel(name, params, make, half=False):
    """params: (name, 't' working memory / 'c' tables / 'w' weights / 's' the pass's controls / 'n' a number). Returns (id, params, warps per workgroup)."""
    if name not in kernels: k = Ker(name, params, half); make(k); kernels[name] = k.text(); order.append(name); shapes[name] = params, 2 if half else 1
    return name
def attention():
    n = 'attn64'
    if n not in kernels: kernels[n] = attn.kernel(n, False); order.append(n); shapes[n] = [('X', 't'), ('B', 'w'), ('Y', 't'), ('Weights', 'n'), ('Heads', 'n')], attn.W
def num(k, p): return k.op('cvt.u32.u64', p)
def attention_all(T=4):
    """The ViT's attention over all N tokens: T tiles of queries and one head per workgroup (one warp). X as store_norm leaves it, Y token tiles.
    P is quantized before the normalization, which falls on the product (the padding tokens of the original cancel out of its sum)."""
    def make(k):
        n = num(k, 'N'); np = k.op('and.b32', k.op('add.u32', n, 31), '0xffffffe0'); tiles = k.op('shr.u32', n, 4); rec = k.op('mul.lo.u32', np, 32)
        base = k.at('X', (k.op('mul.lo.u32', k.tx, 3), 1)); base = k.op('mad.wide.u32', k.op('mul.lo.u32', k.tx, 3), rec, 'X', t='b64')
        A = []; ok = []; tile = []
        for a in range(T):
            t = k.op('mad.lo.u32', k.t, T, a); v = k.r('pred'); k.o(f'setp.lt.u32 {v},{t},{tiles};'); ok.append(v); tile.append(t)
            p = k.at(base, (k.op('min.u32', t, k.op('sub.u32', tiles, 1)), 512), (k.g, 32), (k.q, 4)); A.append([k.op('ld.global.b32', f'[{p}+{o}]') for o in (0, 256, 16, 272)])
        kp = k.at(k.at(base, (rec, 1)), (k.g, 32), (k.q, 4)); vp = k.at(k.at(base, (rec, 2)), (k.l, 8))
        acc = [[[k.op('mov.f32', '0f00000000', t='f32') for _ in range(4)] for _ in range(4)] for _ in range(T)]; tot = [[k.op('mov.f32', '0f00000000', t='f32') for _ in range(2)] for _ in range(T)]
        left = k.op('shr.u32', np, 5); odd = k.r('pred'); k.o(f"setp.ne.u32 {odd},{n},{np};"); k.o('LOOP:')
        last = k.r('pred'); k.o(f'setp.eq.u32 {last},{left},1;', f'and.pred {last},{last},{odd};')
        K = [[k.op('ld.global.b32', f'[{kp}+{j * 256 + o}]') for o in (0, 16)] for j in range(4)]; V = [k.load(2, vp, m * 256) for m in range(4)]
        for m in range(4): V[m][1] = k.op('selp.b32', 0, V[m][1], last)
        c = [k.op('mov.b32', x) for x in ('0x2dbb2dbb', '0x3ed63ed6', '0x3dc23dc2', '0x3fe93fe9')]
        for a in range(T):
            e = [[None] * 4 for _ in range(2)]
            for j in range(4):
                d = k.mma([k.fz] * 4, A[a], K[j])
                for r in range(2):
                    z = k.h2(d[2 * r], d[2 * r + 1]); z = k.op('min.f16x2', k.op('max.f16x2', k.op('fma.rn.f16x2', z, c[0], c[1]), c[2]), c[3]); z = k.op('shl.b32', k.op('and.b32', z, '0x03ff03ff'), 4)
                    if j > 1: z = k.op('selp.b32', 0, z, last)
                    for f in k.f32(z): k.o(f'add.rn.f32 {tot[a][r]},{tot[a][r]},{f};')
                    e[r][j] = k.op('cvt.rn.satfinite.e4m3x2.f16x2', z, t='b16')
            P = [k.op('mov.b32', f'{{{e[r][j]},{e[r][j + 1]}}}') for j in (0, 2) for r in range(2)]
            for m in range(4):
                for x, y in zip(acc[a][m], k.mma(acc[a][m], P, V[m])): k.o(f'mov.f32 {x},{y};')
        k.o(f'add.u64 {kp},{kp},1024;', f'add.u64 {vp},{vp},1024;', f'sub.u32 {left},{left},1;'); more = k.r('pred'); k.o(f'setp.ne.u32 {more},{left},0;', f'@{more} bra.uni LOOP;')
        for a in range(T):
            inv = []
            for r in range(2):
                f = tot[a][r]
                for m in (1, 2): f = k.op('add.rn.f32', f, k.op('shfl.sync.idx.b32', f, k.op('xor.b32', k.l, m), 31, '0xffffffff', t='f32'), t='f32')
                f = k.op('div.rn.f32', '0f3F800000', f, t='f32'); inv.append(f)
            zs = [tuple(k.h2(*[k.op('mul.rn.f32', acc[a][m][2 * r + i], inv[r], t='f32') for i in range(2)]) for r in range(2)) for m in range(4)]
            p = k.lane(k.at('Y', (tile[a], 16 * 1024), (k.tx, 512))); w = k.pack(zs); k.o(f"@{ok[a]} st.global.v4.b32 [{p}],{{{','.join(w)}}};")
    return kernel('vit', [('X', 't'), ('Y', 't'), ('N', 'n')], make)

# ---- pieces of kernels
def pool(k, zs, words):   # 2x2 average; the pooled token t (bit 0: x, bit 1: y) ends in the lanes with g/2 = t. words: FP8 words per lane
    A = lambda a, b: k.op('add.rn.f16x2', a, b); r = []
    for p in zs:
        e = []
        for a in p: b = A(a, k.shuffle(a, 4)); e.append(k.op('mul.rn.f16x2', A(b, k.shuffle(b, 16)), k.k(.25)))
        r.append(tuple(e))
    w = k.pack(r); up = k.r('pred'); k.o(f'setp.lt.u32 {up},{k.g},4;'); return [k.op('selp.b32', w[2 * i], w[2 * i + 1], up) for i in range(len(w) // 2)]
def pool_place(k, Y, YI, L):   # YI[tile * 4 + t]: position of the pooled token, or -1
    b0, b1 = k.op('bfe.u32', k.g, 1, 1), k.op('bfe.u32', k.g, 2, 1)
    i, v = k.index(YI, (k.t, 16), (b1, 8), (b0, 4)); tile = k.op('shr.u32', i, 4); low = k.op('bfe.u32', i, 3, 1); ln = k.op('mad.lo.u32', k.op('and.b32', i, 7), 4, k.q)
    ok = k.r('pred'); k.o(f"setp.eq.u32 {ok},{k.op('and.b32', k.g, 1)},0;", f'and.pred {ok},{ok},{v};'); return k.at(Y, (tile, 16 * L), (ln, 16), (low, 4)), ok
def store_norm(k, Y, SC, L, D, c, vit):
    """Chunk c of qkv, as the attention wants it: q and k normalized over their 32 channels, q scaled, FP8, records [window][head][Q,K,V][token][32].
    vit: one record per head over all tokens, V as the products take it: [32 tokens][8 channels][lane][8 tokens]."""
    H = L // 32; win = k.op('shr.u32', k.t, 2); tw = k.op('and.b32', k.t, 3); zs = k.h(D); pred = not isinstance(c, int)
    if not pred: head, part = c // 3, c % 3; isq, isv = part == 0, part == 2
    else:
        a, b = k.op('div.u32', c, H if vit else 3), k.op('rem.u32', c, H if vit else 3); head, part = (b, a) if vit else (a, b)
        isq, isv = k.r('pred'), k.r('pred'); k.o(f'setp.eq.u32 {isq},{part},0;', f'setp.eq.u32 {isv},{part},2;')
    pick = lambda cond, x, y: k.op('selp.b32', x, y, cond) if pred else x if cond else y
    if isv is not True:
        A = lambda a, b: k.op('add.rn.f16x2', a, b); M = lambda a, b: k.op('mul.rn.f16x2', a, b); half = lambda v: struct.unpack('<e', struct.pack('<e', v))[0]
        if isq is not False:
            f = k.op('ld.global.f32', f'[{k.at(SC, (head, 4)) if pred else SC}+{0 if pred else 4 * head}]', t='f32'); sc = k.h2(f, f)
        inv = []
        for r in range(2):   # the 32 squares in the order 16, 8, 4, 2, 1 apart
            m = [M(z[r], z[r]) for z in zs]; v = A(A(m[0], m[2]), A(m[1], m[3])); v = A(v, k.shuffle(v, 2)); v = A(v, k.shuffle(v, 1)); v = A(v, k.op('prmt.b32', v, v, '0x1032'))
            f = k.op('max.f32', k.f32(v)[0], '0f%08X' % struct.unpack('<I', struct.pack('<f', half(.000062)))[0], t='f32'); f = k.op('rsqrt.approx.f32', f, t='f32'); inv.append(k.h2(f, f))
        def one(z, r):
            x = pick(isq, M(z, k.k(half(32 ** .5))), z) if vit else z; y = M(x, inv[r]); return pick(isv, z, pick(isq, M(y, sc), y) if isq is not False else y)
        zs = [tuple(one(z[r], r) for r in range(2)) for z in zs]
    if vit:
        n = k.op('mul.lo.u32', k.op('and.b32', k.op('add.u32', num(k, 'N'), 31), '0xffffffe0'), 32); B = k.op('mad.wide.u32', k.op('mad.lo.u32', head, 3, part), n, Y, t='b64'); no = k.r('pred'); k.o(f'not.pred {no},{isv};')
        p = k.at(B, (k.t, 512), (k.g, 32), (k.q, 4)); w = k.pack(zs)
        for x, o in zip(w, (0, 256, 16, 272)): k.o(f'@{no} st.global.b32 [{p}+{o}],{x};')
        p = k.at(B, (k.op('shr.u32', k.t, 1), 1024), (k.q, 64), (k.op('shr.u32', k.g, 1), 8), (k.op('and.b32', k.t, 1), 4), (k.op('and.b32', k.g, 1), 1))
        for J in range(4):
            for r in range(2):
                for e in range(2): k.o(f"@{isv} st.global.b8 [{p}+{J * 256 + e * 32 + r * 2}],{k.op('shr.u32', w[J // 2 * 2 + r], (J % 2 * 2 + e) * 8)};")
        return
    rec = k.op('mad.lo.u32', win, H, head); p = k.at(Y, (rec, 64 * 96), (tw, 512), (k.g, 32), (k.q, 4)); off = 0
    if pred: p = k.at(p, (part, 2048))
    else: off = part * 2048
    for x, o in zip(k.pack(zs), (0, 256, 16, 272)): k.o(f'st.global.b32 [{p}+{off + o}],{x};')
def upsample(k, L, main):
    """x = round(parent + round(skip * gain)), nearest parent. PI[tile * 4 + t]: positions of the four parents; `main`: the parent is FP8 with a gain of its own."""
    x = k.op('bfe.u32', k.g, 1, 1); P = []; low = []
    for r in range(2):   # rows g: parents 0, 1; rows g+8: parents 2, 3
        i, v = k.index('PI', (k.t, 16), (k.op('add.u32', x, 2 * r), 4))
        c = k.r('pred'); k.o(f"setp.eq.u32 {c},{k.op('bfe.u32', i, 3, 1)},0;"); low.append(c)
        P.append(k.at('X', (k.op('shr.u32', i, 4), (16 if main else 32) * L), (k.op('mad.lo.u32', k.op('and.b32', i, 7), 4, k.q), 16)))
    S = k.lane(k.at('S', (k.index('SI', (k.t, 4))[0], 16 * L))); G = k.at('GU', (k.q, 16)); GM = k.at('GM', (k.q, 16)) if main else None; out = []
    for c in range(L // 32):
        sk = k.unpack(k.load(4, S, c * 512)); g = k.load(4, G, c * 64); par = []
        for r in range(2):
            if main:
                m = m if r else k.load(4, GM, c * 64); w = k.load(4, P[r], c * 512); w = [k.op('selp.b32', w[2 * i], w[2 * i + 1], low[r]) for i in range(2)]
                par.append([k.op('mul.rn.f16x2', k.op('cvt.rn.f16x2.e4m3x2', k.split(w[j // 2])[j % 2]), m[j]) for j in range(4)])
            else: w = k.load(4, P[r], c * 1024) + k.load(4, P[r], c * 1024 + 512); par.append([k.op('selp.b32', w[2 * j], w[2 * j + 1], low[r]) for j in range(4)])
        out.append([tuple(k.mask([k.op('add.rn.f16x2', par[r][j], k.op('mul.rn.f16x2', sk[j][r], g[j])) for r in range(2)], v)) for j in range(4)])
    return out
def features(k):
    """Block 0's input: 16 numbers per pixel (noise 3, 1, the picture 3, the last answer moved here 3, style, tone, structure, two more controls, 0; C6, C7: what tone and structure gain with a whole skin mask, over 255)
    times 16 x 32 weights, one product of the tensor cores for every 8 columns. X = frame.comp's record of the whole field, 8 binary16 a pixel (picture, last answer, -), N = the noise, P = the field's width."""
    i, v = k.index('XI', (k.t, 4)); tx = k.op('and.b32', i, 0xffff); ty = k.op('shr.u32', i, 16); M = lambda a, *b: k.op(a, *b, t='f32'); pitch = num(k, 'P')
    px = k.op('mad.lo.u32', tx, 4, k.op('and.b32', k.g, 3)); y0 = k.op('mad.lo.u32', ty, 4, k.op('shr.u32', k.g, 2)); F = []
    controls = [M('ld.global.f32', f'[C+{4 * o}]') for o in range(1, 8)]; more = controls[5:]; controls = [k.h1(M('mul.rn.f32', c, '0f3C000000') if o == 0 else c) for o, c in enumerate(controls[:5])]
    for r in range(2):
        at = k.op('mad.lo.u32', k.op('add.u32', y0, 2 * r), pitch, px); X = k.load(4, k.at('X', (at, 16))); b = k.load(2, k.at('N', (at, 8)))
        b = k.f32(b[0]) + k.f32(b[1])[:1]; pic = [f for w in X[:3] for f in k.f32(w)]
        col = [k.h1(M('mul.rn.f32', k.h1(M('sub.rn.f32', c, '0f3F000000')), '0f3E000000')) for c in pic]
        skin = M('cvt.rn.f32.u32', k.op('shr.u32', X[3], 24)); own = list(controls)   # frame.comp's skin mask in 255ths: Local Tone and Local Structure of this pixel
        for o in (1, 2): own[o] = k.h1(M('mad.rn.f32', skin, more[o - 1], controls[o]))
        f = b + [None] + col + own + [k.fz]; one = '0f3F800000'
        F.append([k.h2(*(one if x is None else x for x in f[n:n + 2])) for n in range(0, 16, 2)])
    pick = lambda w: (lambda lo, hi: k.op('selp.b32', hi, lo, high))(k.op('selp.b32', w[1], w[0], odd), k.op('selp.b32', w[3], w[2], odd))   # the pair of lane q
    odd, high = k.r('pred'), k.r('pred'); k.o(f"setp.ne.u32 {odd},{k.op('and.b32', k.q, 1)},0;", f"setp.ne.u32 {high},{k.op('and.b32', k.q, 2)},0;")
    A = [pick(F[r][o:o + 4]) for o in (0, 4) for r in range(2)]; w = k.at('GU', (k.l, 8)); z = []
    for j in range(4):
        W = k.load(2, w, j * 256); D = [k.r('f32') for _ in range(4)]
        k.o(f"mma.sync.aligned.m16n8k16.row.col.f32.f16.f16.f32 {{{','.join(D)}}},{{{','.join(A)}}},{{{','.join(W)}}},{{{','.join([k.fz] * 4)}}};")
        z.append(tuple(k.mask([k.h2(D[0], D[1]), k.h2(D[2], D[3])], v)))
    return [z]

# ---- kernels
def swin(L, src, out):
    """A whole block of 32, 64 or 128 channels for one 8x8 window: four warps, a tile each, nothing between its steps in video memory. x from `src`, two or
    three products of the feed-forward, residual, qkv, attention, projection, residual. out: 8, pool, or head: the picture's four numbers, binary16."""
    H = L // 32; P = [('X', 't')] + {'gather': [('XI', 'c')], 'features': [('XI', 'c'), ('N', 'c'), ('P', 'n'), ('C', 's'), ('GU', 'w')], 'up': [('PI', 'c'), ('S', 't'), ('SI', 'c'), ('GU', 'w')], 'main': [('PI', 'c'), ('S', 't'), ('SI', 'c'), ('GU', 'w'), ('GM', 'w')]}[src]
    P += [('W', 'w'), ('G', 'w'), ('SC', 'w'), ('B', 'w'), ('GP', 'w')] + [('Y', 't')] * ('8' in out) + [('YP', 't'), ('YI', 'c')] * ('pool' in out) + [('O', 't'), ('HW', 'w')] * ('head' in out)
    def make(k):
        warp = k.op('shr.u32', k.op('mov.u32', '%tid.x'), 5); k.t = k.op('mad.lo.u32', k.t, 4, warp); half2 = lambda f: k.h2(f, f)
        W = k.lane('W'); xh = None; hold = lambda v: v
        if src == 'gather': i, v = k.index('XI', (k.t, 4)); X = k.lane(k.at('X', (i, 16 * L))); x8 = [k.mask(k.load(4, X, c * 512), v) for c in range(H)]
        else: xh = features(k) if src == 'features' else upsample(k, L, src == 'main'); x8 = [k.pack(z) for z in xh]
        o2 = 4 * L * L; o3 = o2 + (L * 128 if H > 1 else 0); o4 = o3 + L * (L if H > 1 else 128); o5 = o4 + 3 * L * L; z = []
        for g in range(H): hid = [k.pack(k.act(k.gemm(x8, W, 0, 4 * g + c))) for c in range(4)]; z += [k.pack(k.h(k.gemm(hid, W, o2, g)))] if H > 1 else hid
        ys = []; y8 = []; G = k.at('G', (k.q, 16))
        for c in range(H): y = k.res16(k.gemm(z, W, o3, c), xh[c] if xh else k.unpack(x8[c]), k.load(4, G, c * 64)); ys.append(y); y8.append(k.pack(y))
        # ---- attention, head by head. Shared memory: K [token][32], V [32 tokens][8 channels][lane][8 tokens]
        sm = k.op('mov.u32', 'sm_' + k.name); row = k.op('mad.lo.u32', warp, 16, k.g); q4 = k.op('shl.b32', k.q, 2); mine = k.op('add.u32', k.op('mad.lo.u32', row, 32, q4), sm)
        any_ = k.op('add.u32', k.op('mad.lo.u32', k.g, 32, q4), sm); vals = k.op('mad.lo.u32', k.l, 8, sm); odd = k.r('pred'); k.o(f"setp.ne.u32 {odd},{k.op('and.b32', k.g, 1)},0;")
        to = k.op('mad.lo.u32', k.op('shr.u32', warp, 1), 1024, k.op('mad.lo.u32', k.op('mad.lo.u32', k.q, 2, k.op('and.b32', k.g, 1)), 32, k.op('mad.lo.u32', k.op('shr.u32', k.g, 1), 8, k.op('mad.lo.u32', k.op('and.b32', warp, 1), 4, sm))))
        sel, other = k.op('selp.b32', '0x7351', '0x6240', odd), k.op('selp.b32', '0x6240', '0x7351', odd); partner = k.op('xor.b32', k.l, 4); lane0 = k.op('and.b32', k.l, 28)
        A_ = lambda a, b: k.op('add.rn.f16x2', a, b); M_ = lambda a, b: k.op('mul.rn.f16x2', a, b); c4 = [k.op('mov.b32', x) for x in ('0x29c029c0', '0x3d343d34', '0x3c203c20', '0x3e473e47')]; ctx = []
        for h in range(H):
            def unit(zs, scale):
                inv = []
                for r in range(2):
                    m = [M_(z[r], z[r]) for z in zs]; v = A_(A_(m[0], m[2]), A_(m[1], m[3])); v = A_(v, k.shuffle(v, 2)); v = A_(v, k.shuffle(v, 1)); v = A_(v, k.op('prmt.b32', v, v, '0x1032'))
                    f = k.op('max.f32', k.f32(v)[0], '0f%08X' % struct.unpack('<I', struct.pack('<f', struct.unpack('<e', struct.pack('<e', .000062))[0]))[0], t='f32'); inv.append(half2(k.op('rsqrt.approx.f32', f, t='f32')))
                return k.pack([tuple(M_(M_(z[r], inv[r]), scale) if scale else M_(z[r], inv[r]) for r in range(2)) for z in zs])
            Q, K, V = (k.h(k.gemm(y8, W, o4, 3 * h + p)) for p in range(3)); A = unit(Q, half2(k.op('ld.global.f32', f'[SC+{4 * h}]', t='f32'))); K = unit(K, None); V = k.pack(V)
            if h: k.o('bar.sync 0;')
            for x, o in zip(K, (0, 256, 16, 272)): k.o(f'st.shared.b32 [{mine}+{o}],{x};')
            for J in (0, 2):
                own = k.op('prmt.b32', V[J], V[J + 1], sel); got = k.op('shfl.sync.idx.b32', k.op('prmt.b32', V[J], V[J + 1], other), partner, 31, '0xffffffff')
                lo, hi = k.op('selp.b32', got, own, odd), k.op('selp.b32', own, got, odd)
                for e, s_ in enumerate(('0x5140', '0x7362')): k.o(f"st.shared.b32 [{to}+{2048 + (J + e) * 256}],{k.op('prmt.b32', lo, hi, s_)};")
            k.o('bar.sync 0;')
            K = [[k.op('ld.shared.b32', f'[{any_}+{i * 256 + o}]') for o in (0, 16)] for i in range(8)]; V = []
            for m in range(8): d = [k.r(), k.r()]; k.o(f"ld.shared.v2.b32 {{{d[0]},{d[1]}}},[{vals}+{2048 + m * 256}];"); V.append(d)
            bias = k.at(k.at('B', (row, 128), (k.q, 4)), ); D = [k.mma([k.fz] * 4, A, K[i]) for i in range(8)]; pe = []
            for r in range(2):
                zz = []
                for i in range(8):
                    b2 = k.f32(k.op('ld.global.b32', f'[{bias}+{h * 8192 + r * 1024 + 16 * i}]')); t = k.h2(*[k.op('add.rn.f32', D[i][2 * r + e], b2[e], t='f32') for e in range(2)])
                    t = k.op('min.f16x2', k.op('max.f16x2', k.op('fma.rn.f16x2', t, c4[0], c4[1]), c4[2]), c4[3]); zz.append(k.op('shl.b32', k.op('and.b32', t, '0x03ff03ff'), 5))
                v = A_(zz[0], zz[1])
                for i in (2, 4, 6): v = A_(v, A_(zz[i], zz[i + 1]))
                u = [k.op('shfl.sync.idx.b32', v, k.op('add.u32', lane0, i), 31, '0xffffffff') for i in range(4)]; v = A_(A_(A_(u[0], u[1]), u[2]), u[3]); a, b = k.split(v)
                f = k.op('max.f32', k.op('cvt.f32.f16', k.op('add.rn.f16', a, b, t='b16'), t='f32'), '0f38820000', t='f32'); inv = half2(k.op('div.rn.f32', '0f3F800000', f, t='f32'))
                pe.append([k.op('cvt.rn.satfinite.e4m3x2.f16x2', M_(x, inv), t='b16') for x in zz])
            d = [[k.fz] * 4] * 4
            for g in range(2):
                pr = [k.op('mov.b32', f'{{{pe[r][4 * g + j]},{pe[r][4 * g + j + 1]}}}') for j in (0, 2) for r in range(2)]; d = [k.mma(d[m], pr, V[4 * g + m]) for m in range(4)]
            ctx.append(k.pack(k.h(d)))
        # ---- projection
        GP = k.at('GP', (k.q, 16)); Y = k.lane(k.at('Y', (k.t, 16 * L))) if '8' in out else None
        if 'pool' in out: yp, ok = pool_place(k, 'YP', 'YI', L)
        for c in range(H):
            z = k.res16(k.gemm(ctx, W, o5, c), ys[c] if L == 32 else k.unpack(y8[c]), k.load(4, GP, c * 64))
            if '8' in out: k.store(Y, c * 512, k.pack(z))
            if 'pool' in out:
                for n, w in enumerate(pool(k, z, 2)): k.o(f'@{ok} st.global.b32 [{yp}+{c * 512 + n * 8}],{w};')
            if 'head' in out:   # 32 channels, 8 in each lane of a row, times four rows of numbers
                hw = k.at('HW', (k.q, 8)); res = []
                w = [[[k.r('f32'), k.r('f32')] for _ in range(4)] for _ in range(4)]
                for n in range(4):
                    for j in range(4): k.o(f'ld.global.v2.f32 {{{w[n][j][0]},{w[n][j][1]}}},[{hw}+{n * 128 + j * 32}];')
                for r in range(2):
                    e = [f for j in range(4) for f in k.f32(z[j][r])]; o = []
                    for n in range(4):
                        f = k.op('mul.rn.f32', e[0], w[n][0][0], t='f32')
                        for i in range(1, 8): f = k.op('fma.rn.f32', e[i], w[n][i // 2][i % 2], f, t='f32')
                        for m in (1, 2): f = k.op('add.rn.f32', f, k.op('shfl.sync.idx.b32', f, k.op('xor.b32', k.l, m), 31, '0xffffffff', t='f32'), t='f32')
                        o.append(f)
                    res += [k.h2(o[0], o[1]), k.h2(o[2], o[3])]
                po = k.at('O', (k.t, 128), (k.g, 8)); first = k.r('pred'); k.o(f'setp.eq.u32 {first},{k.q},0;', f'@{first} st.global.v2.b32 [{po}],{{{res[0]},{res[1]}}};', f'@{first} st.global.v2.b32 [{po}+64],{{{res[2]},{res[3]}}};')
    n = f"swin{L}_{src}_{'_'.join(out)}"
    if n not in kernels: k = Ker(n, P, False); make(k); kernels[n] = k.text().replace('){\n', f'){{\n.shared .align 16 .b8 sm_{n}[4096];\n', 1); order.append(n); shapes[n] = P, 4
def product(K, N, G=1, nc=1, post='h', rows=False, idx=False, skip=None, sidx=False, out=('8',), vit=False):
    """One product, nc output chunks per workgroup (ctaid.x), one tile per workgroup row (ctaid.y). rows: X is the attention's [token][L] instead of
    tiles; idx / sidx: X / the residual gathered by index; skip: format of the residual; out: 8, 16 (both formats of tile), pool, norm."""
    P = [('X', 't'), ('W', 'w')] + [('XI', 'c')] * idx + ([('S', 't'), ('G', 'w')] if skip else []) + [('SI', 'c')] * sidx + [('Y', 't')] * ('8' in out or 'norm' in out) + [('Y16', 't')] * ('16' in out) + ([('YP', 't'), ('YI', 'c')] if 'pool' in out else []) + [('SC', 'w')] * ('norm' in out) + [('N', 'n')] * vit
    RX = K * G; C = K // 32; half = nc == 1 and 'norm' not in out; J = 2 if half else 4
    def make(k):
        i, v = k.index('XI', (k.t, 4)) if idx else (k.t, None); o0 = k.op('mul.lo.u32', k.tx, nc)
        if rows: X = k.at('X', (k.op('mad.lo.u32', i, 16, k.g), RX), (k.q, 4)); ld = lambda c: [k.op('ld.global.b32', f'[{X}+{c * 32 + e}]') for e in (0, 8 * RX, 16, 8 * RX + 16)]
        else: X = k.lane(k.at('X', (i, 16 * RX))); ld = lambda c: k.mask(k.load(4, X, c * 512), v)
        if G > 1: X = k.at(X, (k.op('div.u32', o0, N // G // 32), C * 512))
        W = k.at(k.lane('W'), (o0, 32 * K), *([(k.p, 16 * K)] if half else []))
        if nc == 1:
            d = [[k.fz] * 4] * J; q = []
            for c in range(C + AHEAD):
                if c < C: q.append((ld(c), k.load(4, W, c * 512) + ([] if half else k.load(4, W, (C + c) * 512))))
                if c >= min(AHEAD, C) and q: a, w = q.pop(0); d = [k.mma(d[j], a, w[2 * j:2 * j + 2]) for j in range(J)]
            assert not q; outs = [d]
        else: A = [ld(c) for c in range(C)]; outs = [k.gemm(A, W, 0, o) for o in range(nc)]
        side = lambda p, n: k.at(p, (k.p, n)) if half else p
        if skip:
            si, sv = k.index('SI', (k.t, 4)) if sidx else (k.t, None); wide = 2 if skip == '16' else 1
            S = side(k.at(k.lane(k.at('S', (si, 16 * N * wide))), (o0, 512 * wide)), 512 if wide == 2 else 8); gp = side(k.at('G', (k.q, 16), (o0, 64)), 8)
        if '8' in out: Y = side(k.at(k.lane(k.at('Y', (k.t, 16 * N))), (o0, 512)), 8)
        if '16' in out: Y6 = side(k.at(k.lane(k.at('Y16', (k.t, 32 * N))), (o0, 1024)), 512)
        if 'pool' in out: yp, ok = pool_place(k, 'YP', 'YI', N); yp = side(k.at(yp, (o0, 512)), 8)
        for c, d in enumerate(outs):
            if 'norm' in out: store_norm(k, 'Y', 'SC', N // 3, d, o0, vit); continue
            if skip:
                if skip == '16': a = sum((k.load(4, S, c * 1024 + p * 512) for p in range(J // 2)), []); sk = [(a[2 * j], a[2 * j + 1]) for j in range(J)]
                else: sk = k.unpack(k.mask(k.load(J, S, c * 512), sv))
                z = (k.res16 if post == 'res16' else k.res0)(d, sk, k.load(J, gp, c * 64))
            else: z = {'h': k.h, 'act': k.act, 'vit': k.vit}[post](d)
            if '8' in out: k.store(Y, c * 512, k.pack(z))
            if '16' in out: [k.store(Y6, c * 1024 + p * 512, [*z[2 * p], *z[2 * p + 1]]) for p in range(J // 2)]
            if 'pool' in out:
                for n, w in enumerate(pool(k, z, J // 2)): k.o(f'@{ok} st.global.b32 [{yp}+{c * 512 + n * 8}],{w};')
    n = f"p{K}_{N}" + (f"_g{G}" if G > 1 else '') + f"_{post}" + '_rows' * rows + '_x' * idx + (f'_s{skip}' + 'x' * sidx if skip else '') + '_' + '_'.join(out)
    return kernel(n, P, make, half)
def up(L, o16):
    P = [('X', 't'), ('PI', 'c'), ('S', 't'), ('SI', 'c'), ('GU', 'w'), ('Y', 't')] + [('Y16', 't')] * o16
    def make(k):
        Y = k.lane(k.at('Y', (k.t, 16 * L))); Y6 = k.lane(k.at('Y16', (k.t, 32 * L))) if o16 else None
        for c, z in enumerate(upsample(k, L, False)):
            k.store(Y, c * 512, k.pack(z))
            if o16: [k.store(Y6, c * 1024 + p * 512, [*z[2 * p], *z[2 * p + 1]]) for p in range(2)]
    return kernel(f"up{L}", P, make)


# ---- every kernel planner.hpp launches
R = dict(rows=True)
for L, H in ((32, 1), (64, 2), (128, 4)):
    for src in ('gather', 'up') + (('features', 'main') if L == 32 else ()):
        for o in {'gather': (('8',), ('8', 'pool')), 'up': (('8',),), 'features': (('8', 'pool'),), 'main': (('head',),)}[src]: swin(L, src, o)
    product(2 * L, L, nc=H if 2 * L <= 128 else 1, out=('16',)); product(L, 2 * L, nc=2 * H)
L = 256; product(512, L, out=('16',)); up(L, True); product(L, 1024, post='act', idx=True); product(L, 1024, post='act'); product(128, L, 8); product(L, L, post='res16', skip='8', sidx=True); product(L, L, post='res16', skip='16')
product(L, 768, out=('norm',)); product(L, L, post='res16', skip='8', **R); product(L, L, post='res16', skip='8', out=('8', 'pool'), **R); product(L, 512)
L = 512
for i in (False, True): product(L, L, idx=i); product(L, L, post='res0', skip='8', sidx=i)
product(64, 2048, 8, post='act'); product(256, L, 8); product(L, 1536, out=('norm',)); product(L, L, post='res0', skip='8', **R); product(L, L, post='res0', skip='8', out=('8', 'pool'), **R); product(L, 1024); product(1024, L, out=('16',)); up(L, False)
L = 1024; product(L, 4096, post='vit'); product(4096, L, post='res0', skip='8'); product(L, 3072, out=('norm',), vit=True); product(L, L, post='res0', skip='8')
attention(); attention_all()

# ---- where the weights are, in words of the weights file
# src/plan*: what graph.py wrote beside `data` for each network; only the weights' places and the blocks' shapes are read
def model(plan, table, blend, doubles):
    raw = open(f'{D}/src/{plan}', 'rb').read(); _, nops, base, _ = struct.unpack_from('<4I', raw); ops = [list(a) for a in struct.iter_unpack('<15i', raw[16:16 + 60 * nops])]
    head = next(o for o in ops if o[CODE] == 8)[W0] - base; words = head + 96 # the last weights of the file
    W = lambda o: '{%d,%d,%d,%d}' % (o[PACKED] - base if o[PACKED] else o[W0] - base, o[K_], o[L_], o[GAIN] - base if o[GAIN] else -1); rows = []
    for b, (L, kind, sx, sy, skip, level) in enumerate(table):
        mine = [a for a in ops if a[BLOCK] == b]; mm = [o for o in mine if o[CODE] == 0]; att = next((o for o in mine if o[CODE] == 1), None); bias = next((o for o in mine if o[CODE] == 14), None); u = next((o for o in mine if o[CODE] in (5, 6, 7)), None)
        assert (att[L_] if att else 512) == L, (b, L)
        vals = (att[W0] - base if att else -1, bias[W0] - base if bias and kind != nets.VIT else -1, u[GAIN] - base if u else -1, u[W0] - base if u and u[CODE] == 7 else -1)
        assert all(-1 <= v < words for v in vals), (b, vals); rows.append('{%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,{%s}}' % (L, kind, sx, sy, skip, level, len(mm), *vals, ','.join(map(W, mm))))
    return rows, '{%s,%d,%d,%d,%.17gf,%s}' % ('%s', len(rows), words, head, blend, 'true' if doubles else 'false')
small = model('plan', nets.SMALL, 0.76708984375, True)       # blend: the model's own blend_scale (its last block)
large = model('plan-a', nets.LARGE, 0.73974609375, False)
ptx = '.version 8.8\n.target sm_120\n.address_size 64\n' + '\n'.join(kernels[n] for n in order) + '\n'
out = ['// Generated by gen.py: do not edit.', '#pragma once', 'struct Net {',
       'struct Kernel { const char *name; int warps; const char *params; }; // params: name:space, t the run\'s memory, c tables, w weights, s the pass\'s controls, n a number',
       'struct Mat { int at, K, L, gain; };', 'enum Kind { Pre, Plain, Down, Vit, Decoder, Up, Post };', 'struct Block { int L, kind, sx, sy, skip, level, count, scale, bias, up, main; Mat mm[7]; };',
       'struct Model { const Block *blocks; int count, dataWords, headAt; float blend; bool doubles; };',
       'static constexpr Kernel kernels[]={' + ',\n'.join('{"%s",%d,"%s"}' % (n, shapes[n][1], ' '.join(f'{p}:{t}' for p, t in shapes[n][0])) for n in order) + '};',
       *('static constexpr Block %s[]={' % n + ',\n'.join(m[0]) + '};' for n, m in (('smallBlocks', small), ('largeBlocks', large))),
       'static constexpr Model small = ' + small[1] % 'smallBlocks' + ', large = ' + large[1] % 'largeBlocks' + '; // Preset B and Preset A']
def write(path, text):
    if not os.path.exists(path) or open(path).read() != text: open(path, 'w').write(text)
# The build's identity, compiled into the host and written into the model folder's `plan` by build.sh: the host runs no other set.
crc = zlib.crc32(('\n'.join(out) + ptx + ''.join(open(f'{D}/{f}').read() for f in ('planner.hpp', 'frame.comp', 'nr_style_grade.glsl'))).encode())
write(D + '/g.ptx', ptx); write(D + '/net_plan.h', '\n'.join(out + [f'static constexpr unsigned build={crc}u;', '};']) + '\n')
print(len(order), 'kernels')
