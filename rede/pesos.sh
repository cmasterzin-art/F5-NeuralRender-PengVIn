#!/usr/bin/env bash
# pesos.sh <nvngx_dlssnr.dll 310.9.16> <folder of a weights set> [amd]: makes the file F5 on Linux reads (WEIGHTS_CC_SMALL_FP8.B363EDC9.f5; for AMD cards, .amd.bin) from the set's .diff
# and your own copy of the NVIDIA DLL, which is only read. The result holds NVIDIA's weights with the set's changes: it is for this computer, do not pass it on.
set -euo pipefail
aqui=$(dirname "$(realpath "$0")"); dll=$(realpath "$1"); pasta=$(realpath "$2"); export PYTHONDONTWRITEBYTECODE=1 NETWORK=CC_SMALL_FP8 N=CC_SMALL_FP8; K=WEIGHTS_CC_SMALL_FP8; diff=$pasta/$K.B363EDC9.diff
echo '2bc19bc09a7b89dd44f73e2ac0108fcc586e2154bdd0830f242f4f040e28789f  '"$dll" | sha256sum --quiet -c - >/dev/null 2>&1 || { echo "This is not nvngx_dlssnr.dll version 310.9.16: $dll" >&2; exit 1; }
[[ -f $diff ]] || { echo "This set has no file for Preset B of version 310.9.16: $pasta" >&2; exit 1; }
t=$(mktemp -d "$pasta/.f5.XXXXXX"); trap 'rm -rf -- "${t:?}"' EXIT; cd "$aqui"; for l in "$aqui/nets.py" "$aqui/../../model/nets.py"; do [[ ! -f $l ]] || { PYTHONPATH=$(dirname "$l"); export PYTHONPATH; break; }; done
mkdir -p "$t/graph" "$t/n"; cp -- "descriptor-$N.json" "$t/graph/descriptor.json"; cc -O2 -o "$t/lzms" lzms.c
python3 pesos.py juntar "$dll" "$diff" "$t/lzms" "$t/dll"
python3 inspect_nr.py "$t/dll" --output "$t/inventory" --extract --resource "$K" >/dev/null
python3 unpack_swin_family.py --artifacts "$t" --output "$t/unpacked" --max-c 256 >/dev/null
python3 unpack_splitswin.py --artifacts "$t" --output "$t/unpacked-splitswin" >/dev/null
python3 unpack_vit.py --artifacts "$t" --output "$t/unpacked-vit" >/dev/null
python3 unpack_preblock.py "$t/inventory/weights/block0.layer0.layer.bin" "$t/unpacked-preblock" >/dev/null
python3 unpack_postblock.py "$t/inventory/weights/block30.layer0.layer.bin" "$t/unpacked-postblock" >/dev/null
python3 pack_model.py --root "$t" --list "model-files-$N.txt" --out "$t/m.bin" >/dev/null
if [[ ${3:-} == amd ]]; then mv -fT -- "$t/m.bin" "$pasta/$K.B363EDC9.amd.bin"; echo "ready: ${pasta##*/}"; exit; fi
COMPACT=1 python3 graph.py "$t/m.bin" "$t/n" >/dev/null
python3 pesos.py fechar "$t/m.bin" "$t/n/data" "$t/pronto"; mv -fT -- "$t/pronto" "$pasta/$K.B363EDC9.f5"; echo "ready: ${pasta##*/}"
