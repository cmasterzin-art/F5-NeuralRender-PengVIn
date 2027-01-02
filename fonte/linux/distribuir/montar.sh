#!/usr/bin/env bash
# montar.sh <pasta nova>: monta a versão para distribuir, sem os arquivos da NVIDIA (data, data-a, plan, plan-a, DLL, ptxas) e sem caminhos pessoais.
set -euo pipefail
D=$(dirname "$(realpath "$0")"); F=$(realpath "$D/../.."); S=$(realpath -m "$1"); [[ ! -e $S ]] || { echo "$S já existe" >&2; exit 1; }
mkdir -p "$S"/{f5/neural,rede,licencas,fonte/linux}
cp -- "$D"/{install.sh,README.md,README.pt-BR.md,CREDITS.md} "$S/"; cp -- "$F/f5/LICENSE" "$S/LICENSE"; cp -- "$D/gitignore" "$S/.gitignore"; echo "* -text" > "$S/.gitattributes"; python3 -I "$D/traduzir.py" "$F/f5-pengvin" "$S/f5-pengvin"; chmod 755 "$S/f5-pengvin" "$S/install.sh"; cp -r -- "$F/patch" "$S/patch"; cp -r -- "$D/prova" "$S/prova"; cp -r -- "$D/pesos" "$S/pesos"
cp -r -- "$F"/f5/{mod,dados,LICENSE} "$S/f5/"; cp -- "$F"/f5/neural/{g.cubin,g89.cubin,frame.spv} "$S/f5/neural/"; cp -r -- "$F/f5/neural/amd" "$S/f5/neural/"
python3 -I - "$F/f5/libf5.so" "$S/f5/libf5.so" "$F" <<'P'
import sys
a, b, home = sys.argv[1:]; old = home.encode(); s = open(a, 'rb').read()
open(b, 'wb').write(s.replace(old, b'/f5' + b'/' * (len(old) - 3)))  # same length: nothing moves
P
chmod 755 "$S/f5/libf5.so"; (cd "$S/f5"; find . -type f ! -name SHA256SUMS -print0 | sort -z | xargs -0 sha256sum > SHA256SUMS)
cp -- "$D"/rede/* "$F"/linux/model/{manifest.py,net_plan.h,nets.py} "$S/rede/"; (cd "$F/f5/neural"; sha256sum data data-a plan plan-a) > "$S/rede/rede.sha256"
cp -- "$F/f5/LICENSE" "$S/licencas/GPL-3.0.txt"; cp -- "$F/linux/model/LICENCAS-MIT.txt" "$S/licencas/"; cp -r -- "$F/upstream/f5/Licenses" "$S/licencas/F5"
# Fonte correspondente: as mudanças no F5 e a parte Linux
git -C "$F/upstream/f5" add -N . # os arquivos novos também entram no diff
git -C "$F/upstream/f5" diff --full-index --binary 48a5c9e > "$S/fonte/f5-linux.patch"
git -C "$F/upstream/f5/external/RmlUi" diff --full-index --binary HEAD > "$S/fonte/rmlui.patch"
tar -C "$F/linux" --exclude='./obj*' --exclude='*.pyc' --exclude='*.orig' --exclude=__pycache__ --exclude='./host-merge*' --exclude='./distribuir/prova/prova' --exclude='./distribuir/pesos/*/*.diff' -cf - . | tar -C "$S/fonte/linux" -xf -
python3 -I - "$S/fonte/linux" "$F" <<'P'
import os, sys
root, home = sys.argv[1:]
for d, _, names in os.walk(root):
    for n in names:
        p = os.path.join(d, n); s = open(p, 'rb').read()
        if home.encode() in s: open(p, 'wb').write(s.replace(home.encode(), os.path.relpath(os.path.dirname(root), d).encode()))
P
cat > "$S/fonte/README.md" <<'T'
Source of `f5/libf5.so`, for anyone who wants to rebuild it. In a work folder: `linux/` from here; F5 at revision 48a5c9ef, with `f5-linux.patch` applied, in `upstream/f5/`, and `rmlui.patch` applied in its submodule `external/RmlUi/`; `motor/data`, `motor/data-a`, `modelo/CC_SMALL_FP8.bin` and `modelo/CC_SILVER_AARDWOLD.bin` generated from your DLL (see `../rede/gerar.sh`); DLSSNR-AMD's source in `motor/dlssnr-amd/` (94190508, for RDNA3) and `motor/dlssnr-amd-0.1.2/` (abefa733, for RDNA4), each with PengVIn's `rdna3.patch` (the second without its part for `nr_device_features.hpp`); and `ptxas` from NVIDIA's CUDA in `ferramentas/`. Then run `linux/pacote.sh`. The PengVIn patch is in `../patch/`.
T
! grep -rlaE "$USER|$HOME" "$S" || { echo 'há dados pessoais nos arquivos acima' >&2; exit 1; }
! find "$S" \( -name data -o -name data-a -o \( -name plan -o -name plan-a \) -path '*neural*' -o -iname '*.dll' -o -name 'ptxas*' -o -name '*.bin' -o -name '*.f5' \) | grep . || { echo 'há arquivos da NVIDIA acima' >&2; exit 1; }
du -sh "$S"
