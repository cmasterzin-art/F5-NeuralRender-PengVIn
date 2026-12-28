#!/usr/bin/env bash
# montar.sh <pasta nova>: monta a versão para distribuir, sem os arquivos da NVIDIA (data, plan, DLL, ptxas) e sem caminhos pessoais.
set -euo pipefail
D=$(dirname "$(realpath "$0")"); F=$(realpath "$D/../.."); S=$(realpath -m "$1"); [[ ! -e $S ]] || { echo "$S já existe" >&2; exit 1; }
mkdir -p "$S"/{f5/neural,rede,licencas,fonte/linux}
cp -- "$D"/{instalar.sh,LEIA-ME.md,CREDITOS.md} "$F/f5-pengvin" "$S/"; cp -r -- "$F/patch" "$S/patch"; cp -r -- "$D/prova" "$S/prova"
cp -r -- "$F"/f5/{mod,dados,LICENSE} "$S/f5/"; cp -- "$F"/f5/neural/{g.cubin,g89.cubin,frame.spv} "$S/f5/neural/"
python3 -I - "$F/f5/libf5.so" "$S/f5/libf5.so" "$F" <<'P'
import sys
a, b, home = sys.argv[1:]; old = home.encode(); s = open(a, 'rb').read()
open(b, 'wb').write(s.replace(old, b'/f5' + b'/' * (len(old) - 3)))  # same length: nothing moves
P
chmod 755 "$S/f5/libf5.so"; (cd "$S/f5"; find . -type f ! -name SHA256SUMS -print0 | sort -z | xargs -0 sha256sum > SHA256SUMS)
cp -- "$D"/rede/* "$F"/linux/model/{manifest.py,net_plan.h} "$S/rede/"; (cd "$F/f5/neural"; sha256sum data plan) > "$S/rede/rede.sha256"
cp -- "$F/f5/LICENSE" "$S/licencas/GPL-3.0.txt"; cp -- "$F/linux/model/LICENCAS-MIT.txt" "$S/licencas/"; cp -r -- "$F/upstream/f5/Licenses" "$S/licencas/F5"
# Fonte correspondente: as mudanças no F5 e a parte Linux
git -C "$F/upstream/f5" diff --full-index 48a5c9e > "$S/fonte/f5-linux.patch"
tar -C "$F/linux" --exclude='./obj*' --exclude='*.pyc' --exclude=__pycache__ --exclude='./host-merge*' --exclude='./distribuir/prova/prova' -cf - . | tar -C "$S/fonte/linux" -xf -
python3 -I - "$S/fonte/linux" "$F" <<'P'
import os, sys
root, home = sys.argv[1:]
for d, _, names in os.walk(root):
    for n in names:
        p = os.path.join(d, n); s = open(p, 'rb').read()
        if home.encode() in s: open(p, 'wb').write(s.replace(home.encode(), os.path.relpath(os.path.dirname(root), d).encode()))
P
cat > "$S/fonte/LEIA-ME.md" <<'T'
Fonte de `f5/libf5.so`, para quem quiser recompilar. Numa pasta de trabalho: `linux/` daqui; o F5 na revisão 48a5c9ef, com `f5-linux.patch` aplicado, em `upstream/f5/`; `motor/data` e `modelo/CC_SMALL_FP8.bin` gerados da sua DLL (veja `../rede/gerar.sh`); e o `ptxas` do CUDA da NVIDIA em `ferramentas/`. Depois, `linux/pacote.sh`. O patch do PengVIn está em `../patch/`.
T
! grep -rlaE "$USER|$HOME" "$S" || { echo 'há dados pessoais nos arquivos acima' >&2; exit 1; }
! find "$S" \( -name data -o -name plan -path '*neural*' -o -iname '*.dll' -o -name 'ptxas*' -o -name '*.bin' \) | grep . || { echo 'há arquivos da NVIDIA acima' >&2; exit 1; }
du -sh "$S"
