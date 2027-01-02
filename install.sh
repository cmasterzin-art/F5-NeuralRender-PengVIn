#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# bash install.sh [path to nvngx_dlssnr.dll]: installs F5 as a profile next to PengVIn. The official PengVIn is not changed.
set -uo pipefail
aqui=$(dirname "$(realpath "$0")"); P=${PENGVIN_HOME:-"$HOME/.local/share/PengVIn"}; X=${F5_DESTINO:-"$HOME/.local/share/PengVIn-F5"}
para() { printf '\n%s\n' "$1" >&2; exit 1; }
((EUID)) || para 'Run this as your own user, without sudo.'
PATH=${CARGO_HOME:-$HOME/.cargo}/bin:$PATH
[[ -e $P/current ]] || para "Install PengVIn first ($P/current was not found)."
falta=(); for c in python3 git cargo cc glslangValidator flock sha256sum; do command -v "$c" >/dev/null || falta+=("$c"); done
python3 -c 'import numpy' 2>/dev/null || falta+=('numpy for Python (Arch: python-numpy; Fedora and Ubuntu: python3-numpy)')
((${#falta[@]} == 0)) || para "Install these first: $(printf '%s, ' "${falta[@]}" | sed 's/, $//')."
placa=
for d in /sys/bus/pci/devices/*; do
  [[ $(<"$d/vendor") == 0x10de ]] || continue
  n=$(($(<"$d/device")))
  if ((n == 0x2f04)); then placa=tested; break; fi
  if ((n >= 0x2680 && n <= 0x28ff)); then placa='RTX 40'; elif ((n >= 0x2b80 && n <= 0x2dff || n >= 0x2f00 && n <= 0x2f7f)); then placa='RTX 50'; fi
done
# AMD: the network is DLSSNR-AMD's, which PengVIn installs itself, and only for the cards it runs on.
if [[ ! $placa ]]; then
  for d in /sys/bus/pci/devices/*; do [[ $(<"$d/vendor") == 0x1002 && $(<"$d/class") == 0x03* ]] && placa=AMD; done
  if [[ $placa ]]; then
    for d in "$P"/deps/dlssnr-*/; do [[ -f $d/build-v2.sha256 && ( -f $d/libpengvin-dlssnr.so || -f $d/libpengvin-dlssnr-rdna3.so ) ]] && placa='AMD ready'; done
    [[ $placa == 'AMD ready' ]] || para 'On AMD, F5 uses the network that PengVIn installs, and it is not installed yet. It needs a Radeon RX 7000 or RX 9000 card. Open the official PengVIn, install Neural rendering (DLSSNR-AMD) in Graphics Components, and run this again.'
  fi
fi
[[ $placa ]] || para 'This version is for GeForce RTX 40 and RTX 50 and Radeon RX 7000 and RX 9000 cards, and none was found in this computer.'
if [[ $placa == AMD* ]]; then
  printf '\nAMD support is experimental: testers have run it on RX 9000 cards, but nobody has tried an RX 7000 yet, nor this version on any AMD card. At worst, it can freeze the display and force a reboot.\nSave your work and close your games.\n'
  read -r -p 'Continue? [y/N] ' r || r=; [[ $r == [yYsS]* ]] || para 'Nothing was installed.'
elif [[ $placa != tested ]]; then
  printf '\nYour card is an %s model that has not been tested yet; only the RTX 5070 has.\nBefore installing, a short test runs the network on it. At worst, it can freeze the display and force a reboot.\nSave your work and close your games.\n' "$placa"
  read -r -p 'Continue? [y/N] ' r || r=; [[ $r == [yYsS]* ]] || para 'Nothing was installed.'
fi
(cd "$aqui/f5" && sha256sum --quiet -c SHA256SUMS) || para 'The files in this folder are incomplete or damaged. Download it again.'
python3 -c 'import ctypes, sys; ctypes.CDLL(sys.argv[1])' "$aqui/f5/libf5.so" || para 'The F5 library does not load on this system. It needs glibc 2.43 or newer, freetype and vulkan-icd-loader.'
[[ ! -e $X/linux ]] || para "$X is the development folder of the mod. It was left alone."
certa() { [[ -f $1/data && -f $1/plan && -f $1/data-a && -f $1/plan-a ]] && (cd "$1" && sha256sum --quiet -c "$aqui/rede/rede.sha256") >/dev/null 2>&1; }
# An earlier version of the mod left the same weights here: only the small "plan" files are renewed.
pesos() { [[ -f $X/f5/neural/plan && -f $X/f5/neural/plan-a ]] && (cd "$X/f5/neural" 2>/dev/null && grep -E ' data(-a)?$' "$aqui/rede/rede.sha256" | sha256sum --quiet -c -) >/dev/null 2>&1; }
dll=${1:-$aqui/nvngx_dlssnr.dll}
if [[ $placa != AMD* ]]; then
if ! certa "$X/f5/neural" && ! pesos && [[ ! -f $dll && -f $X/f5/neural/data ]]; then para 'This version also has Preset A, the larger network, which is not on this computer yet. It needs nvngx_dlssnr.dll version 310.9.16 one more time: put it in this folder or run: bash install.sh /path/to/nvngx_dlssnr.dll'; fi
certa "$X/f5/neural" || pesos || [[ -f $dll ]] || para "nvngx_dlssnr.dll version 310.9.16 is missing. Put it in this folder or run: bash install.sh /path/to/nvngx_dlssnr.dll"
fi
# The look "VI pretest": its changes are added to the weights in your DLL, in the format of this card's network. If this fails, F5 installs without it.
modelo() {
local somas=SHA256SUMS feito=WEIGHTS_CC_SMALL_FP8.B363EDC9.f5 tipo= r
[[ $placa != AMD* ]] || { somas=SHA256SUMS.amd; feito=WEIGHTS_CC_SMALL_FP8.B363EDC9.amd.bin; tipo=amd; }
nome='VI pretest'; D=${XDG_DATA_HOME:-$HOME/.local/share}/PengVIn/f5; W=$D/nr_weights/$nome
pronto() { (cd "$W" 2>/dev/null && sha256sum --quiet -c "$aqui/pesos/$nome/$somas") >/dev/null 2>&1; }
if ! pronto; then
  if [[ -f $dll ]]; then
    echo "==> Building the model \"$nome\" from your DLL"
    mkdir -p "$W" && cp -- "$aqui/pesos/$nome"/* "$W/" && bash "$aqui/rede/pesos.sh" "$dll" "$W" $tipo && pronto || { rm -f -- "$W/$feito"; echo "The model \"$nome\" could not be built. F5 works without it."; }
  else echo "The model \"$nome\" needs nvngx_dlssnr.dll 310.9.16 one more time, and it is not in this folder. F5 installs without it; to add it later, put the DLL here and run this again."; fi
fi
# Chosen once: if you pick another model later, updates respect that.
if pronto && [[ ! -e $W/.chosen ]]; then
  [[ ! -f $D/OptiScaler.ini ]] || cp -- "$D/OptiScaler.ini" "$D/OptiScaler.ini.before-vi-pretest"
  if r=$(python3 "$aqui/rede/ligar.py" "$D/OptiScaler.ini" "$nome"); then : > "$W/.chosen"; [[ $r != on ]] || echo "==> \"$nome\" is on for Preset B"; fi
fi
}
echo "==> Copying to $X"
mkdir -p "$X/f5" && cp -r -- "$aqui/f5/." "$X/f5/" && rm -rf -- "${X:?}/patch" && cp -r -- "$aqui/patch" "$X/patch" && cp -- "$aqui/f5-pengvin" "$X/.f5-pengvin" && chmod 755 "$X/.f5-pengvin" && mv -fT -- "$X/.f5-pengvin" "$X/f5-pengvin" || para 'Could not copy the files.'
if [[ $placa == AMD* ]]; then : > "$X/amd"; modelo; exec "$X/f5-pengvin"; fi
rm -f -- "$X/amd"
if ! certa "$X/f5/neural" && pesos; then echo '==> Renewing the network file'; python3 "$aqui/rede/replan.py" "$X/f5/neural" || true; fi
if ! certa "$X/f5/neural"; then echo '==> Generating the network from your DLL'; bash "$aqui/rede/gerar.sh" "$dll" "$X/f5/neural" || para 'Could not generate the network.'; fi
echo '==> Testing the network on your GPU'
python3 "$aqui/prova/prova.py" "$X/f5" || para 'The network did not give the expected result on this GPU, so F5 was not installed. Please open a GitHub issue with the lines above.'
modelo
exec "$X/f5-pengvin"
