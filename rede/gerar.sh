#!/usr/bin/env bash
# gerar.sh <nvngx_dlssnr.dll 310.9.16> <neural folder>: makes "data" and "plan" from your own copy of the NVIDIA DLL.
# It only reads the data in the DLL; it never loads or runs it. The result is checked by SHA-256.
# The extraction tools are from DLSSNR-AMD (MIT, mochizuki0323).
set -euo pipefail
aqui=$(dirname "$(realpath "$0")"); dll=$(realpath "$1"); neural=$(realpath "$2"); export PYTHONDONTWRITEBYTECODE=1
echo '2bc19bc09a7b89dd44f73e2ac0108fcc586e2154bdd0830f242f4f040e28789f  '"$dll" | sha256sum --quiet -c - >/dev/null 2>&1 || { echo "This is not nvngx_dlssnr.dll version 310.9.16: $dll" >&2; exit 1; }
w=$(mktemp -d "$neural/../.rede.XXXXXX"); trap 'rm -rf -- "${w:?}"' EXIT; mkdir -p "$w/graph" "$w/n"
cp -- "$aqui/descriptor-CC_SMALL_FP8.json" "$w/graph/descriptor.json"; cd "$aqui"
echo '   reading the weights from the DLL (about half a minute)'
python3 inspect_nr.py "$dll" --output "$w/inventory" --extract --resource WEIGHTS_CC_SMALL_FP8 >/dev/null
python3 unpack_swin_family.py --artifacts "$w" --output "$w/unpacked" --max-c 256 >/dev/null
python3 unpack_splitswin.py --artifacts "$w" --output "$w/unpacked-splitswin" >/dev/null
python3 unpack_vit.py --artifacts "$w" --output "$w/unpacked-vit" >/dev/null
python3 unpack_preblock.py "$w/inventory/weights/block0.layer0.layer.bin" "$w/unpacked-preblock" >/dev/null
python3 unpack_postblock.py "$w/inventory/weights/block30.layer0.layer.bin" "$w/unpacked-postblock" >/dev/null
python3 pack_model.py --root "$w" --list model-files-CC_SMALL_FP8.txt --out "$w/m.bin" --verify model-files-CC_SMALL_FP8.sha256 >/dev/null
echo '   building the network file'
COMPACT=1 python3 graph.py "$w/m.bin" "$w/n" >/dev/null
cp -- "$neural/g.cubin" "$neural/g89.cubin" "$neural/frame.spv" "$w/n/"
python3 manifest.py "$w/n" "$w/m.bin"
(cd "$w/n" && sha256sum --quiet -c "$aqui/rede.sha256") || { echo 'The generated network file is not the expected one.' >&2; exit 1; }
mv -fT -- "$w/n/data" "$neural/data"; mv -fT -- "$w/n/plan" "$neural/plan"
