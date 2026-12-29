#!/usr/bin/env python3
"""replan.py <neural folder>: renews "plan" after a mod update, from the "data", "data-a", "plan" and "plan-a" already generated on this computer, so the DLL is not needed again."""
import os, re, struct, sys, array
D = os.path.dirname(os.path.abspath(__file__)); N = sys.argv[1]
build = int(re.search(r'\bbuild=(\d+)', open(D + '/net_plan.h').read())[1])
def digest(b):  # as in manifest.py
    h = len(b); b += bytes(-len(b) % 8)
    for w in array.array('Q', b): h = (h ^ w) * 0x9E3779B97F4A7C15 & 0xffffffffffffffff; h ^= h >> 32
    return h
old = open(N + '/plan', 'rb').read()
if len(old) != 168 or old[:4] != struct.pack('<I', 0x4e463546): sys.exit('replan.py: unknown plan')
files = [open(f'{N}/{f}', 'rb').read() for f in ('data', 'g.cubin', 'frame.spv', 'g89.cubin')]
open(N + '/plan.new', 'wb').write(struct.pack('<2I4Q', 0x4e463546, build, *map(digest, files)) + old[40:])
os.replace(N + '/plan.new', N + '/plan')
if os.path.exists(N + '/plan-a'):  # Preset A's network
    old = open(N + '/plan-a', 'rb').read()
    if len(old) != 144 or old[:4] != struct.pack('<I', 0x4e463546): sys.exit('replan.py: unknown plan-a')
    open(N + '/plan.new', 'wb').write(struct.pack('<2IQ', 0x4e463546, build, digest(open(N + '/data-a', 'rb').read())) + old[16:]); os.replace(N + '/plan.new', N + '/plan-a')
