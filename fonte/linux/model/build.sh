#!/usr/bin/env bash
# build.sh [out = ../../f5/neural]: rebuilds the neural folder and net_plan.h from the local model files (motor/data*, modelo/*.bin), then
# linux/build.sh and link.sh make the library that goes with it: the two refuse to run with each other's older version.
set -e; D=$(dirname "$(realpath "$0")"); F=$(realpath "$D/../.."); N=$(realpath -m "${1:-$F/f5/neural}"); W=$(mktemp -d); trap 'rm -rf "${W:?}"' EXIT; mkdir -p "$N"
python3 "$D/gen.py"
for f in data data-a; do cmp -s "$F/motor/$f" "$N/$f" || { cp --reflink=auto -- "$F/motor/$f" "$N/.data" && mv -fT -- "$N/.data" "$N/$f"; }; done
glslc --target-env=vulkan1.2 -O -I "$D" "$D/frame.comp" -o "$N/frame.spv"; spirv-val --target-env vulkan1.2 "$N/frame.spv"
"$F/ferramentas/ptxas" -arch=sm_120 "$D/g.ptx" -o "$W/g.cubin"; mv -fT -- "$W/g.cubin" "$N/g.cubin"
sed 's/^\.target sm_120$/.target sm_89/' "$D/g.ptx" > "$W/g89.ptx"; "$F/ferramentas/ptxas" -arch=sm_89 "$W/g89.ptx" -o "$W/g89.cubin"; mv -fT -- "$W/g89.cubin" "$N/g89.cubin" # RTX 40
python3 "$D/manifest.py" "$N" "$F/modelo/CC_SMALL_FP8.bin" "$F/modelo/CC_SILVER_AARDWOLD.bin"
