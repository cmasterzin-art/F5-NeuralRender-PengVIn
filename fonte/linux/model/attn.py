"""The attention kernels: scores, softmax and P*V of one window and head per workgroup (4 warps, 64 tokens, 32 channels).
X [window][head][Q,K,V][token][32], FP8, normalized; the channel order inside the 32 is free (the same in Q, K and V) and is the one Y gets.
attn64: with position bias. vit64: without; its last four slots stand for the padding tokens of the raster and count Mask times
(two halves: slots 60-61, 62-63), and its probabilities are quantized before the normalization, which then falls on the product."""
W, T, U = 4, 128, 64

def kernel(name, vit):
    out = []; e = out.append
    e(f""".visible .entry {name}(.param .u64 X,.param .u64 B,.param .u64 Y,.param .u32 Weights,.param .u32 Heads){{
.shared .align 16 .b8 sm_{name}[{U*96}];
.reg .b32 r<70>, y<32>, n<8>, a<4>, b<16>, v<16>, z<16>, g<2>, sm, sq, sv;
.reg .b64 p<20>;
.reg .f32 d<32>, l<32>, f<8>;
.reg .b16 h<2>, e<16>;
.reg .pred odd, high;
ld.param.u64 p0,[X];
ld.param.u64 p1,[B];
ld.param.u64 p2,[Y];
ld.param.u32 r0,[Weights];
ld.param.u32 r1,[Heads];
mov.u32 r2,%tid.x;
and.b32 r3,r2,31;
shr.u32 r4,r2,5;
mov.u32 r5,%ctaid.x;
rem.u32 r7,r5,r1;
div.u32 r8,r5,r1;
mov.u32 sm,sm_{name};
mul.wide.u32 p6,r5,{U*96};
add.u64 p6,p0,p6;""")
    # V: a lane takes 4 channels of tokens i, i+1, i+8, i+9
    e("and.b32 r20,r2,15;\nshr.u32 r21,r2,4;\nshr.u32 r22,r20,2;\nshl.b32 r22,r22,4;\nand.b32 r23,r20,3;\nshl.b32 r23,r23,1;\nadd.u32 r22,r22,r23;")
    e(f"shl.b32 r24,r22,5;\nshl.b32 r26,r21,2;\nadd.u32 r24,r24,r26;\nadd.u32 r24,r24,{U*64};\ncvt.u64.u32 p16,r24;\nadd.u64 p16,p6,p16;")
    for i, o in enumerate((0, 32, 256, 288)): e(f"ld.global.b32 y{i},[p16+{o}];")
    # Q and K: a vector of 32 per lane, straight into shared memory
    e("mul.wide.u32 p8,r2,32;\nadd.u64 p8,p6,p8;\nld.global.v4.b32 {n0,n1,n2,n3},[p8];\nld.global.v4.b32 {n4,n5,n6,n7},[p8+16];")
    e("mad.lo.u32 r13,r2,32,sm;\nst.shared.v4.b32 [r13],{n0,n1,n2,n3};\nst.shared.v4.b32 [r13+16],{n4,n5,n6,n7};")
    # V, transposed: channel by token, tokens of each 16 in the order the P fragments have them: 0 1 8 9, 2 3 10 11, ...
    e(f"mul.lo.u32 r25,r21,{4*U};\nmad.lo.u32 r25,r20,4,r25;\nadd.u32 r25,r25,sm;")
    e("prmt.b32 r26,y0,y1,0x5140;\nprmt.b32 r27,y2,y3,0x5140;\nprmt.b32 r28,y0,y1,0x7362;\nprmt.b32 r29,y2,y3,0x7362;")
    for j, (s, sel) in enumerate((("r26,r27", "0x5410"), ("r26,r27", "0x7632"), ("r28,r29", "0x5410"), ("r28,r29", "0x7632"))):
        e(f"prmt.b32 r30,{s},{sel};\nst.shared.b32 [r25+{U*64+j*U}],r30;")
    e("bar.sync 0;")
    e("shr.u32 r31,r3,2;\nand.b32 r32,r3,3;\nshl.b32 r33,r32,2;\nmad.lo.u32 r34,r31,32,r33;\nadd.u32 sq,sm,r34;")
    e(f"mad.lo.u32 r35,r31,{U},r33;\nadd.u32 sv,sm,r35;")
    for i in range(8): e(f"ld.shared.b32 b{2*i},[sq+{U*32+i*256}];\nld.shared.b32 b{2*i+1},[sq+{U*32+i*256+16}];")
    for g in range(4):
        for n in range(4): e(f"ld.shared.b32 v{g*4+n},[sv+{U*64+n*8*U+16*g}];")
    e("and.b32 r57,r32,1;\nsetp.ne.u32 odd,r57,0;\nsetp.ge.u32 high,r32,2;\nmov.b32 f7,0;\nshl.b32 r36,r32,1;")
    e("mov.b32 r50,0x2dbb2dbb;\nmov.b32 r51,0x3ed63ed6;\nmov.b32 r52,0x3dc23dc2;\nmov.b32 r53,0x3fe93fe9;" if vit else
      "mov.b32 r50,0x29c029c0;\nmov.b32 r51,0x3d343d34;\nmov.b32 r52,0x3c203c20;\nmov.b32 r53,0x3e473e47;")
    if vit:   # columns 56..63: how often each counts
        e("shr.u32 r55,r0,16;\nand.b32 r56,r0,0xffff;\nselp.b32 r47,r55,r56,odd;\nmul.lo.u32 r47,r47,0x10001;\nselp.b32 r47,r47,0x3c003c00,high;")
    e("shl.b32 r37,r4,4;\nmad.lo.u32 r38,r37,32,sq;\nld.shared.b32 a0,[r38];\nld.shared.b32 a1,[r38+256];\nld.shared.b32 a2,[r38+16];\nld.shared.b32 a3,[r38+272];\nadd.u32 r39,r37,r31;")
    for i in range(8):
        e(f"mma.sync.aligned.m16n8k32.row.col.f32.e4m3.e4m3.f32 {{d{4*i},d{4*i+1},d{4*i+2},d{4*i+3}}},{{a0,a1,a2,a3}},{{b{2*i},b{2*i+1}}},{{f7,f7,f7,f7}};")
    if not vit:
        e("mad.lo.u32 r41,r7,64,r39;\nmad.lo.u32 r41,r41,64,r36;\nmul.wide.u32 p12,r41,2;\nadd.u64 p12,p1,p12;")
        for i in range(8):
            for k, o in ((0, 0), (2, 1024)): e(f"ld.global.b32 r26,[p12+{o+16*i}];\nmov.b32 {{h0,h1}},r26;\ncvt.f32.f16 l{4*i+k},h0;\ncvt.f32.f16 l{4*i+k+1},h1;")
    for o in range(2):                                           # rows r, then rows r + 8
        for i in range(8):
            k, z = 4 * i + 2 * o, f"z{2*i+o}"
            if not vit: e(f"add.rn.f32 d{k},d{k},l{k};\nadd.rn.f32 d{k+1},d{k+1},l{k+1};")
            e(f"cvt.rn.f16x2.f32 {z},d{k+1},d{k};\nfma.rn.f16x2 {z},{z},r50,r51;\nmax.f16x2 {z},{z},r52;\nmin.f16x2 {z},{z},r53;\nand.b32 {z},{z},0x03ff03ff;\nshl.b32 {z},{z},{4 if vit else 5};")
        last = f"z{14+o}"
        if vit: e(f"mul.rn.f16x2 r42,{last},r47;"); last = "r42"
        for i in range(0, 8, 2):
            e(f"add.rn.f16x2 r{43 if i else 44},z{2*i+o},{last if i == 6 else f'z{2*i+2+o}'};")
            if i: e("add.rn.f16x2 r44,r44,r43;")
        for i, r in enumerate(("r45", "r46", "r48", "r49")): e(f"shfl.sync.idx.b32 {r},r44,{i},0x1c03,0xffffffff;")
        e("add.rn.f16x2 r45,r45,r46;\nadd.rn.f16x2 r45,r45,r48;\nadd.rn.f16x2 r45,r45,r49;\nmov.b32 {h0,h1},r45;\nadd.rn.f16 h0,h0,h1;")
        e(f"cvt.f32.f16 f1,h0;\nmax.f32 f1,f1,0f38820000;\ndiv.rn.f32 f1,0f3f800000,f1;\ncvt.rn.f16.f32 h0,f1;\nmov.b32 g{o},{{h0,h0}};")
        for i in range(8):
            z = f"z{2*i+o}"
            if not vit: e(f"mul.rn.f16x2 {z},{z},g{o};")
            e(f"cvt.rn.satfinite.e4m3x2.f16x2 e{2*i+o},{z};")
        if vit: e(f"cvt.rn.f16x2.e4m3x2 r42,e{14+o};\nmul.rn.f16x2 r42,r42,r47;\ncvt.rn.satfinite.e4m3x2.f16x2 e{14+o},r42;")
    for g in range(2):
        e(f"mov.b32 a0,{{e{8*g},e{8*g+2}}};\nmov.b32 a1,{{e{8*g+1},e{8*g+3}}};\nmov.b32 a2,{{e{8*g+4},e{8*g+6}}};\nmov.b32 a3,{{e{8*g+5},e{8*g+7}}};")
        for n in range(4):
            acc = ",".join(["f7"] * 4 if g == 0 else [f"d{4*n+i}" for i in range(4)])
            e(f"mma.sync.aligned.m16n8k32.row.col.f32.e4m3.e4m3.f32 {{d{4*n},d{4*n+1},d{4*n+2},d{4*n+3}}},{{a0,a1,a2,a3}},{{v{8*g+n},v{8*g+4+n}}},{{{acc}}};")
    e(f"mad.lo.u32 r42,r8,{U},r39;\nmad.lo.u32 r42,r42,r1,r7;\nmul.wide.u32 p13,r42,32;\nadd.u64 p13,p2,p13;\nmul.wide.u32 p14,r1,256;\nadd.u64 p14,p13,p14;")
    for n in range(4):
        for o in range(2):
            k = 4 * n + 2 * o
            e(f"cvt.rn.f16x2.f32 r43,d{k+1},d{k};")
            if vit: e(f"mul.rn.f16x2 r43,r43,g{o};")
            e(f"cvt.rn.satfinite.e4m3x2.f16x2 e{2*n+o},r43;")
    # 4x4 transpose over the four lanes of a row: each then writes 8 bytes of rows r and r + 8
    for n in range(4): e(f"mov.b32 r{40+n},{{e{2*n},e{2*n+1}}};")
    def swap(partner, pairs, pred):
        for a, b in pairs:
            e(f"selp.b32 r26,r{a},r{b},{pred};\nselp.b32 r27,r{b},r{a},{pred};\nshfl.sync.idx.b32 r26,r26,{partner},0x1c03,0xffffffff;")
            e(f"selp.b32 r{a},r26,r27,{pred};\nselp.b32 r{b},r27,r26,{pred};")
    e("xor.b32 r60,r32,1;\nxor.b32 r61,r32,2;")
    swap("r60", ((40, 41), (42, 43)), "odd"); swap("r61", ((40, 42), (41, 43)), "high")
    e("prmt.b32 r26,r40,r41,0x5410;\nprmt.b32 r27,r42,r43,0x5410;\nprmt.b32 r28,r40,r41,0x7632;\nprmt.b32 r29,r42,r43,0x7632;")
    e("mul.wide.u32 p15,r32,8;\nadd.u64 p13,p13,p15;\nadd.u64 p14,p14,p15;\nst.global.v2.b32 [p13],{r26,r27};\nst.global.v2.b32 [p14],{r28,r29};\nret;\n}")
    return "\n".join(out)
