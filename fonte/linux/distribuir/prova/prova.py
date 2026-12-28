#!/usr/bin/env python3
"""prova.py <f5> [--gravar]: runs the network on this computer's card over a drawn picture and compares the answer with the RTX 5070's.
0: they match. 1: they do not. 2: it could not run."""
import array, glob, math, os, re, shutil, subprocess, sys, tempfile
W, H = 1920, 1080; aqui = os.path.dirname(os.path.abspath(__file__)); f5 = os.path.abspath(sys.argv[1]); ref = aqui + '/referencia-5070'
icd = glob.glob(os.environ.get('PENGVIN_HOME', os.path.expanduser('~/.local/share/PengVIn')) + '/deps/nvk-inst/share/vulkan/icd.d/nouveau_icd.*.json')
if not icd: print('Não encontrei o driver NVK do PengVIn.'); sys.exit(2)
def picture():
    out = bytearray(W * H * 3); seed = 1
    for y in range(H):
        for x in range(W):
            seed = seed * 1103515245 + 12345 & 0x7fffffff; n = (seed >> 16 & 15) - 8
            if (x - 960) ** 2 + (y - 430) ** 2 < 230 ** 2: c = (205 - abs(x - 900) // 4, 150 - abs(x - 900) // 5, 120 - abs(x - 900) // 6)
            elif y > 700: c = (92, 70, 48) if (x // 60 + y // 40) % 2 else (70, 82, 52)
            elif x % 320 < 40: c = (130, 60, 44)
            else: c = (90 + y // 12, 110 + y // 14, 140 + x // 40)
            i = (y * W + x) * 3; out[i:i + 3] = bytes(max(0, min(255, v + n)) for v in c)
    return bytes(out)
def reduce(d):  # 8x8 block means (x16), then a full-size crop
    means = array.array('H')
    for y in range(0, H, 8):
        rows = [d[(y + k) * W * 3:(y + k + 1) * W * 3] for k in range(8)]
        for x in range(0, W * 3, 24):
            for c in range(3): means.append(sum(sum(r[x + c:x + 24:3]) for r in rows) // 4)
    return means.tobytes() + b''.join(d[(y * W + 832) * 3:(y * W + 1088) * 3] for y in range(300, 556))
with tempfile.TemporaryDirectory() as t:
    entrada = picture(); open(t + '/in', 'wb').write(entrada); open(t + '/OptiScaler.ini', 'w').write('[DlssNr]\nEnabled = true\n')
    shutil.copyfile(aqui + '/prova', t + '/prova'); os.chmod(t + '/prova', 0o700)  # a ZIP can lose the permission
    env = dict(os.environ, F5_HOME=t, F5_MODEL=f5 + '/neural', NVK_EXPERIMENTAL='dlss', VK_DRIVER_FILES=icd[0])
    try: r = subprocess.run([t + '/prova', f5 + '/libf5.so', str(W), str(H), '1280', '720', t + '/in', t + '/out', '30'], env=env, capture_output=True, text=True, errors='replace', timeout=100)
    except subprocess.TimeoutExpired: print('A placa não respondeu a tempo.'); sys.exit(2)
    placa = re.search(r'^device (.*)', r.stdout, re.M); print('Placa:', placa[1] if placa else 'não encontrada')
    if r.returncode or not os.path.exists(t + '/out'): print((r.stdout + r.stderr)[-1500:]); sys.exit(2)
    d = open(t + '/out', 'rb').read(); change = float(re.search(r'mean change vs input ([\d.]+)', r.stdout)[1]); ms = re.search(r'gpu ([\d.]+) ms', r.stdout)[1]
if change < .002: print('A rede não rodou nesta placa.\n' + '\n'.join(l for l in (r.stdout + r.stderr).splitlines() if 'F5-NVK' in l or 'rror' in l)[-1500:]); sys.exit(1)
got = reduce(d)
if '--gravar' in sys.argv: open(ref, 'wb').write(got); print('referência gravada', len(got)); sys.exit(0)
want = open(ref, 'rb').read(); n = 240 * 135 * 3 * 2
a, b = (array.array('H', x[:n]) for x in (got, want)); blocks = sorted(abs(p - q) / 16 for p, q in zip(a, b)); mean = sum(blocks) / len(blocks); worst = blocks[int(len(blocks) * .999)]
e = sum((p - q) ** 2 for p, q in zip(got[n:], want[n:])) / len(want[n:]); psnr = 99 if e == 0 else 10 * math.log10(65025 / e)
ok = mean < .5 and worst < 4 and psnr > 38
print(f'Tempo por passe em 1080p: {ms} ms. Diferença para a RTX 5070: média {mean:.3f}, pior {worst:.2f}, detalhe {psnr:.1f} dB: {"igual o bastante" if ok else "DIFERENTE"}'); sys.exit(0 if ok else 1)
