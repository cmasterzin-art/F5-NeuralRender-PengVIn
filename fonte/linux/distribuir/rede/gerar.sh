#!/usr/bin/env bash
# gerar.sh <nvngx_dlssnr.dll 310.9.16> <neural folder>: makes the network files from your own copy of the NVIDIA DLL: "data" and "plan" (Preset B),
# "data-a" and "plan-a" (Preset A). It only reads the data in the DLL; it never loads or runs it. The result is checked by SHA-256.
# The extraction tools are from DLSSNR-AMD (MIT, mochizuki0323).
set -euo pipefail
aqui=$(dirname "$(realpath "$0")"); dll=$(realpath "$1"); neural=$(realpath "$2"); export PYTHONDONTWRITEBYTECODE=1
echo '2bc19bc09a7b89dd44f73e2ac0108fcc586e2154bdd0830f242f4f040e28789f  '"$dll" | sha256sum --quiet -c - >/dev/null 2>&1 || { echo "This is not nvngx_dlssnr.dll version 310.9.16: $dll" >&2; exit 1; }
t=$(mktemp -d "$neural/../.rede.XXXXXX"); trap 'rm -rf -- "${t:?}"' EXIT; mkdir "$t/n"; cd "$aqui"
rede() { # <resource> <name> <last block> <folder>
  local w=$4; mkdir -p "$w/graph" "$w/n"; cp -- "descriptor-$2.json" "$w/graph/descriptor.json"
  python3 inspect_nr.py "$dll" --output "$w/inventory" --extract --resource "$1" >/dev/null
  python3 unpack_swin_family.py --artifacts "$w" --output "$w/unpacked" --max-c 256 >/dev/null
  python3 unpack_splitswin.py --artifacts "$w" --output "$w/unpacked-splitswin" >/dev/null
  python3 unpack_vit.py --artifacts "$w" --output "$w/unpacked-vit" >/dev/null
  python3 unpack_preblock.py "$w/inventory/weights/block0.layer0.layer.bin" "$w/unpacked-preblock" >/dev/null
  python3 unpack_postblock.py "$w/inventory/weights/block$3.layer0.layer.bin" "$w/unpacked-postblock" >/dev/null
  python3 pack_model.py --root "$w" --list "model-files-$2.txt" --out "$w/m.bin" --verify "model-files-$2.sha256" >/dev/null
  COMPACT=1 python3 graph.py "$w/m.bin" "$w/n" >/dev/null
}
echo '   reading the two networks from the DLL (about a minute)'
rede WEIGHTS_CC_SMALL_FP8 CC_SMALL_FP8 30 "$t/b" & b=$!; rede WEIGHTS_HT CC_SILVER_AARDWOLD 70 "$t/a" & a=$!
wait $b && ok=1 || ok=0; wait $a || ok=0; [[ $ok = 1 ]] || { echo 'The networks could not be read from the DLL.' >&2; exit 1; }
echo '   building the network files'
mv -- "$t/b/n/data" "$t/n/data"; mv -- "$t/a/n/data" "$t/n/data-a"; cp -- "$neural/g.cubin" "$neural/g89.cubin" "$neural/frame.spv" "$t/n/"
python3 manifest.py "$t/n" "$t/b/m.bin" "$t/a/m.bin"
(cd "$t/n" && sha256sum --quiet -c "$aqui/rede.sha256") || { echo 'The generated network files are not the expected ones.' >&2; exit 1; }
for f in data-a plan-a data plan; do mv -fT -- "$t/n/$f" "$neural/$f"; done
