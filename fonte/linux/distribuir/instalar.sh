#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# bash instalar.sh [caminho da nvngx_dlssnr.dll]: instala o F5 como um perfil ao lado do PengVIn. O PengVIn oficial não é alterado.
set -uo pipefail
aqui=$(dirname "$(realpath "$0")"); P=${PENGVIN_HOME:-"$HOME/.local/share/PengVIn"}; X=${F5_DESTINO:-"$HOME/.local/share/PengVIn-F5"}
para() { printf '\n%s\n' "$1" >&2; exit 1; }
((EUID)) || para 'Rode com o seu usuário, sem sudo.'
PATH=${CARGO_HOME:-$HOME/.cargo}/bin:$PATH
[[ -e $P/current ]] || para "Instale o PengVIn primeiro (não encontrei $P/current)."
falta=(); for c in python3 git cargo cc glslangValidator flock sha256sum; do command -v "$c" >/dev/null || falta+=("$c"); done
python3 -c 'import numpy' 2>/dev/null || falta+=('numpy para Python (Arch: python-numpy; Fedora e Ubuntu: python3-numpy)')
((${#falta[@]} == 0)) || para "Instale antes: $(printf '%s, ' "${falta[@]}" | sed 's/, $//')."
placa=
for d in /sys/bus/pci/devices/*; do
  [[ $(<"$d/vendor") == 0x10de ]] || continue
  n=$(($(<"$d/device")))
  if ((n == 0x2f04)); then placa=testada; break; fi
  if ((n >= 0x2680 && n <= 0x28ff)); then placa='RTX 40'; elif ((n >= 0x2b80 && n <= 0x2dff || n >= 0x2f00 && n <= 0x2f7f)); then placa='RTX 50'; fi
done
[[ $placa ]] || para 'Esta versão é para placas GeForce RTX 40 e RTX 50, e não encontrei uma neste computador.'
if [[ $placa != testada ]]; then
  printf '\nSua placa é uma %s que ainda não foi testada; só a RTX 5070 foi.\nAntes de instalar, um teste curto roda a rede na placa. No pior caso, ele pode travar o vídeo e pedir para reiniciar.\nSalve o que estiver aberto e feche os jogos.\n' "$placa"
  read -r -p 'Continuar? [s/N] ' r || r=; [[ $r == [sS]* ]] || para 'Nada foi instalado.'
fi
(cd "$aqui/f5" && sha256sum --quiet -c SHA256SUMS) || para 'Os arquivos desta pasta estão incompletos ou danificados. Copie-a de novo.'
python3 -c 'import ctypes, sys; ctypes.CDLL(sys.argv[1])' "$aqui/f5/libf5.so" || para 'A biblioteca do F5 não abre neste sistema. Ela precisa de glibc 2.43 ou mais nova, freetype e vulkan-icd-loader.'
[[ ! -e $X/linux ]] || para "$X é a pasta de desenvolvimento do mod. Não vou mexer nela."
certa() { [[ -f $1/data && -f $1/plan ]] && (cd "$1" && sha256sum --quiet -c "$aqui/rede/rede.sha256") >/dev/null 2>&1; }
dll=${1:-$aqui/nvngx_dlssnr.dll}
certa "$X/f5/neural" || [[ -f $dll ]] || para "Falta a nvngx_dlssnr.dll versão 310.9.16. Coloque-a nesta pasta ou rode: bash instalar.sh /caminho/nvngx_dlssnr.dll"
echo "==> Copiando para $X"
mkdir -p "$X/f5" && cp -r -- "$aqui/f5/." "$X/f5/" && rm -rf -- "${X:?}/patch" && cp -r -- "$aqui/patch" "$X/patch" && cp -- "$aqui/f5-pengvin" "$X/.f5-pengvin" && chmod 755 "$X/.f5-pengvin" && mv -fT -- "$X/.f5-pengvin" "$X/f5-pengvin" || para 'Não consegui copiar os arquivos.'
if ! certa "$X/f5/neural"; then echo '==> Gerando a rede a partir da sua DLL'; bash "$aqui/rede/gerar.sh" "$dll" "$X/f5/neural" || para 'Não foi possível gerar a rede.'; fi
echo '==> Testando a rede na sua placa'
python3 "$aqui/prova/prova.py" "$X/f5" || para 'A rede não deu o resultado esperado nesta placa, então o F5 não foi instalado. Mande as linhas acima para quem passou o mod.'
exec "$X/f5-pengvin"
