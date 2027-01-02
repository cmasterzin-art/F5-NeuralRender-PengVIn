"""pesos.py juntar <dll> <diff> <lzms> <out>: a copy of the DLL with a weights set's changes in it (never loaded; the unpackers read it as they do the stock one).
pesos.py fechar <model .bin> <data> <out>: the file nvk_model.hpp (Backend::custom) reads: magic, version, checksum and fourth row of the output projection, then data."""
import array, os, struct, subprocess, sys, zlib
def digest(b):  # as in manifest.py
    h = len(b); b += bytes(-len(b) % 8)
    for w in array.array('Q', b): h = (h ^ w) * 0x9E3779B97F4A7C15 & 0xffffffffffffffff; h ^= h >> 32
    return h
def juntar(dll, diff, lzms, out):
    import inspect_nr, numpy as np
    b = bytearray(open(dll, 'rb').read()); r, = [r for r in inspect_nr.PE(bytes(b)).resources() if 'WEIGHTS_CC_SMALL_FP8' in r['path']]; at, size = r['file_offset'], r['size']; stock = bytes(b[at:at + size])
    h = open(diff, 'rb').read(); magic, version, full, old, new, packed = struct.unpack_from('<4sIQIIQ', h)
    if (magic, version, full, old, packed) != (b'NRWD', 1, size, zlib.crc32(stock), len(h) - 32): sys.exit('The .diff is damaged, or not for version 310.9.16.')
    open(out + '.p', 'wb').write(h[32:]); subprocess.run([lzms, out + '.p', out + '.d'], check=True)
    d = np.fromfile(out + '.d', 'u1')
    if len(d) != size: sys.exit('The .diff is damaged.')
    made = (d + np.frombuffer(stock, 'u1')).astype('u1').tobytes()
    if zlib.crc32(made) != new: sys.exit('The .diff is damaged.')
    b[at:at + size] = made; open(out, 'wb').write(b); os.remove(out + '.p'); os.remove(out + '.d')
def fechar(model, data, out):
    raw = open(model, 'rb').read(); at = 16; data = open(data, 'rb').read()
    for _ in range(struct.unpack_from('<I', raw, 8)[0]):
        n, = struct.unpack_from('<I', raw, at); name = raw[at + 4:at + 4 + n].decode(); start, _ = struct.unpack_from('<QQ', raw, at + 4 + n); at += 20 + n
        if name.endswith('block30.layer0.layer.out_project.bin'): rows = struct.unpack_from('<512e', raw, start)
    assert struct.unpack('<96f', data[-384:]) == rows[:96], 'the weights are not of this model'
    open(out, 'wb').write(struct.pack('<4sIQ32f', b'F5WS', 1, digest(data), *rows[96:128]) + data)
{'juntar': juntar, 'fechar': fechar}[sys.argv[1]](*sys.argv[2:])
