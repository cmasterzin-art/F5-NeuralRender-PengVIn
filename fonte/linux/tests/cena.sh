#!/usr/bin/env bash
# cena.sh <name> <home dir name>: the frozen scene build/teste/cena.txt with the F5 mod loaded and input from medidas/<name>.input
B=$(dirname "$(dirname "$(dirname "$(realpath "$0")")")")/build/teste; P=~/.local/share/PengVIn; D=$B/medidas; mkdir -p "$D"; : > "$D/$1.input"
export NVK_EXPERIMENTAL=dlss VK_DRIVER_FILES="$P/deps/nvk-inst/share/vulkan/icd.d/nouveau_icd.x86_64.json" F5_HOME=$B/$2 F5_TEST_INPUT=$D/$1.input
timeout 280 "$B/pengvin" run --scene "$B/cena.txt" --set "title.mods=$B/mods" --set display.neural_rendering=true --json > "$D/$1.log" 2>&1; echo "rc $?" >> "$D/$1.log"
