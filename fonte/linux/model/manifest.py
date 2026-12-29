#!/usr/bin/env python3
"""manifest.py <model folder> <CC_SMALL_FP8.bin> [CC_SILVER_AARDWOLD.bin]: writes <folder>/plan: the build's number, the checksum of every other file of the folder and the
fourth row of the output projection (how much of the last answer to keep), which `data` lacks. nvk_model.hpp (Backend::init) refuses a folder that does not match."""
import array, os, re, struct, sys
D = os.path.dirname(os.path.abspath(__file__)); N, MODEL, *LARGE = sys.argv[1:]; build = int(re.search(r'\bbuild=(\d+)', open(D + '/net_plan.h').read())[1])
def digest(b):
    h = len(b); b += bytes(-len(b) % 8)
    for w in array.array('Q', b): h = (h ^ w) * 0x9E3779B97F4A7C15 & 0xffffffffffffffff; h ^= h >> 32
    return h
def fourth(model, block, data):  # the output projection's rows are 32 wide; the first three end the data file
    raw = open(model, 'rb').read(); at = 16
    for _ in range(struct.unpack_from('<I', raw, 8)[0]):
        n, = struct.unpack_from('<I', raw, at); name = raw[at + 4:at + 4 + n].decode(); start, size = struct.unpack_from('<QQ', raw, at + 4 + n); at += 20 + n
        if name.endswith(f'block{block}.layer0.layer.out_project.bin'): rows = struct.unpack_from('<512e', raw, start)
    assert struct.unpack('<96f', data[-384:]) == rows[:96], 'the weights are not of this model'
    return rows[96:128]
data = open(N + '/data', 'rb').read()
files = [data] + [open(f'{N}/{f}', 'rb').read() for f in ('g.cubin', 'frame.spv', 'g89.cubin')]
open(N + '/plan', 'wb').write(struct.pack('<2I4Q32f', 0x4e463546, build, *map(digest, files), *fourth(MODEL, 30, data)))
if LARGE:  # Preset A's network: plan-a holds the build's number, the checksum of data-a and its fourth row
    data = open(N + '/data-a', 'rb').read(); open(N + '/plan-a', 'wb').write(struct.pack('<2IQ32f', 0x4e463546, build, digest(data), *fourth(LARGE[0], 70, data)))
