#!/usr/bin/env bash
# jogo.sh <name> <home dir name>: one short benchmark lap in the title with the test copy; the installed PengVIn and its settings stay as they are.
B=$(dirname "$(dirname "$(dirname "$(realpath "$0")")")")/build/teste; P=~/.local/share/PengVIn; n=$1; D=$B/medidas; mkdir -p "$D"
export NVK_EXPERIMENTAL=dlss VK_DRIVER_FILES="$P/deps/nvk-inst/share/vulkan/icd.d/nouveau_icd.x86_64.json" F5_HOME=$B/$2
sed -e 's/^p304 /cooldown /' -e '/^p320 /q' "$B/source/config/flight-stress.txt" > "$D/$n.route"
flock "$B/../otim/gpu.lock" timeout 420 "$B/pengvin" benchmark --route "$D/$n.route" --allow-fg --set "title.mods=$B/mods" --set display.neural_rendering=true "${@:3}" --json --export "$D/$n.json" > "$D/$n.log" 2>&1; echo "rc $?" >> "$D/$n.log"
