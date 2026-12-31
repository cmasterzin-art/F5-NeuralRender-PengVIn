"""Per-kernel WMMA schedules. Operands, accumulation order, and host tile extents stay fixed.
SPDX-License-Identifier: GPL-3.0-only
"""
import json
from pathlib import Path
import sys

arch = sys.argv[1]
directory = Path('windows/shaders/rdna3' if arch == '3' else 'linux/shaders/rdna4')
path = directory / 'pipelines.json'
table = json.loads(path.read_text())
pipelines = table['pipelines']


def assign(entry, macro, value):
    key = macro + '='
    defs = entry['defines']
    entry['defines'] = [x for x in defs if not x.startswith(key)] + [key + str(value)]


# Both generations' cooperative matrix layouts require a subgroup of 32 lanes.
# Keep the same 64x256 output tile. On gfx11 each wave owns two columns rather
# than four; on gfx12 keep four and reduce the live FP8 operand banks instead.
proj = pipelines['gemmvproj']
if arch == '3':
    assign(proj, 'NR_WN', 8)
    assign(proj, 'NR_NFRAG', 2)
    assign(pipelines['attn'], 'NR_APIPE', 1)
    for name, entry in pipelines.items():
        if 'NR_HWAVES=1' not in entry['defines']:
            continue
        assign(entry, 'NR_F5_MID', 1)
        if 'NR_V_SWAP=1' in entry['defines']:
            assign(entry, 'NR_F5_STREAM', 1)
        assign(entry, 'NR_EXPAND_KLOOP', '[[dont_unroll]]')
        # The INT4 overlays subtract NR_EXPAND_GROUP=4 before setting group 1.
        # Keep the overlay contract and apply the smaller group afterwards.
        assign(entry, 'NR_F5_PAIR', 1)
else:
    assign(proj, 'NR_KFRAG', 1)
    assign(pipelines['attn'], 'NR_APIPE', 1)
    assign(pipelines['fswin64'], 'NR_EXPAND_GROUP', 2)
path.write_text(json.dumps(table, indent=1) + '\n')
