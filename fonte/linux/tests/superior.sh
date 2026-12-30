#!/usr/bin/env bash
# superior.sh <dir> <name> <in.rgb24> <frames> "<bench key=value ...>" [Key=value in DlssNr ...]: one run of gpu_superior (SO, F5_MODEL, NVK_EXPERIMENTAL as gpu.sh). `superior.sh build` makes it.
T=$(dirname "$(realpath "$0")"); L=$(dirname "$T"); O=$L/obj
if [ "$1" = build ]; then . "$L/flags.sh"; V=$L/obj-o2
 clang++ "${F5FLAGS[@]}" -include-pch "$V/pch.h.pch" -O2 -c "$T/superior_cfg.cpp" -o "$O/superior_cfg.o" && clang++ -std=c++23 -O2 -I "$L" "$T/gpu_superior.cpp" -include bit "$O/superior_cfg.o" -Wl,--gc-sections -Wl,--unresolved-symbols=ignore-all -lvulkan -ldl -o "$O/gpu_superior" || exit
 { echo "static const uint32_t fake_amd_spv[] = {"; glslc --target-env=vulkan1.2 -O -mfmt=num "$T/fake_amd.comp" -o -; echo "};"; } > "$O/fake_amd_spv.h"; clang++ -std=c++23 -O2 -fPIC -shared -I "$O" "$T/fake_amd.cpp" -lvulkan -o "$O/fake_amd.so"; exit; fi
D=$1; N=$2; I=$3; F=$4; B=$5; shift 5; export F5_HOME=$D/$N.home; mkdir -p "$F5_HOME"; ln -sfn "$L/../upstream/f5/LUTs" "$F5_HOME/LUTs"
{ echo "[DlssNr]"; echo "Enabled = true"; for k in "$@"; do echo "${k/=/ = }"; done; echo "[Log]"; echo "LogLevel = 2"; } > "$F5_HOME/OptiScaler.ini"
timeout ${LONGEST:-110} "$O/gpu_superior" "$SO" "$I" "$D/$N.u16" "$F" $B > "$D/$N.log" 2>&1; echo "== $N rc $? $(grep "^frames" "$D/$N.log")"
grep -i "\[error\]\|\[warn\|Assert\|clean end\|status \"\|^stop\|= -4" "$D/$N.log" | cut -c1-260 | head -${LINES_MOST:-20}
