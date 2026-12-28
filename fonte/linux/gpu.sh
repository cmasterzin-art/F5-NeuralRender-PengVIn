#!/usr/bin/env bash
# gpu.sh <dir> <name> <in.rgb24 1920x1080> <frames> <before|after|finished> [Key=value in DlssNr …]: one run of the executor on the card
D=$1; N=$2; I=$3; F=$4; B=; [ "$5" = after ] || B=$5; shift 5; L=$(dirname "$(realpath "$0")"); export F5_HOME=$D/$N.home; mkdir -p "$F5_HOME"
ln -sfn "$L/../upstream/f5/LUTs" "$F5_HOME/LUTs"
{ echo "[DlssNr]"; for k in "$@"; do echo "${k/=/ = }"; done; echo "[Log]"; echo "LogLevel = 2"; } > "$F5_HOME/OptiScaler.ini"
timeout 55 "$L/obj/gpu_shot" "${SO:-$L/obj/libf5.so}" 1920 1080 1280 720 "$I" "$D/$N.rgb" "$F" $B > "$D/$N.log" 2>&1; echo "== $N rc $? $(grep "^frames" "$D/$N.log")"
grep -i "\[error\]\|\[warn\|Assert\|failed\|clean end" "$D/$N.log" | cut -c1-220 | head -8
