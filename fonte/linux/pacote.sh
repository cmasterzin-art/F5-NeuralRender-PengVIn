#!/usr/bin/env bash
# pacote.sh: rebuilds everything in ../f5 (network files, library, mod, data files, SHA256SUMS) from linux/, upstream/ and motor/.
set -e; L=$(dirname "$(realpath "$0")"); F=$(realpath "$L/.."); U=$F/upstream/f5; P=$F/f5; mkdir -p "$P"/{mod,neural,dados}
"$L/model/build.sh" "$P/neural"
# F5's own AMD network, built again when something it is made of changed (its kernels only when aplicar.py, which alone changes shaders, does)
K=$(sha256sum < "$L/amd/aplicar.py" | cut -c1-12); A=$(cat "$L"/amd/* "$L"/model/*.{comp,hpp} | sha256sum | cut -c1-16)
if [ "$(cat "$F/build/amd-feito" 2>/dev/null)" != "$A" ] || [ ! -e "$P/neural/amd/sets" ]; then "$L/amd/build.sh" "$F/motor/dlssnr-amd" "$P/neural/amd" "$F/build/amd-sets-$K"; echo "$A" > "$F/build/amd-feito"; fi
python3 "$L/idioma/tabela.py" "$L/idioma/pt.json" "$L/gen" # the menu in Portuguese
{ echo "static const uint32_t steady_spv[] = {"; glslc --target-env=vulkan1.2 -O -mfmt=num "$L/steady.comp" -o -; echo "};"; } > "$L/gen/steady_spv.h"
{ echo "static const uint32_t superior_final_spv[] = {"; glslc --target-env=vulkan1.2 -O -DSUPERIOR_DETAIL -mfmt=num "$L/steady.comp" -o -; echo "};"; } > "$L/gen/superior_final_spv.h"
{ echo "static const uint32_t superior_low_spv[] = {"; glslc --target-env=vulkan1.1 -O -mfmt=num "$L/superior_low.comp" -o -; echo "};"; } > "$L/gen/superior_low_spv.h"
{ for v in encode steady lift; do echo "static const uint32_t superior_${v}_spv[] = {"; glslc --target-env=vulkan1.1 -O "-D${v^^}" -mfmt=num "$L/superior_temporal.comp" -o -; echo "};"; done; } > "$L/gen/superior_temporal_spv.h"
{ for v in low shape; do echo "static const uint32_t superior_pass_${v}_spv[] = {"; glslc --target-env=vulkan1.1 -O "-D${v^^}" -mfmt=num "$L/superior_pass.comp" -o -; echo "};"; done; } > "$L/gen/superior_pass_spv.h"
{ for v in gather give; do echo "static const uint32_t superior_detail_${v}_spv[] = {"; glslc --target-env=vulkan1.1 -O "-D${v^^}" -mfmt=num "$L/superior_detail.comp" -o -; echo "};"; done; } > "$L/gen/superior_detail_spv.h"
python3 "$L/special.py" "$U/OptiScaler/shaders/dlssnr/precompile/DlssNr_Shader_Vk.spv" "$L/gen/dlssnr_special_spv.h"
export F5_OBJ=$L/obj-o2 OPT=-O2; "$L/build.sh" "$L/units.txt"; . "$L/flags.sh"
[ "$F5_OBJ/absent.o" -nt "$L/gen/absent.cpp" ] || clang++ "${F5FLAGS[@]}" -O2 -fno-access-control -c "$L/gen/absent.cpp" -o "$F5_OBJ/absent.o"
"$L/link.sh" "$F5_OBJ/libf5.so"
cp --reflink=auto -- "$F5_OBJ/libf5.so" "$P/.libf5.so" && mv -fT -- "$P/.libf5.so" "$P/libf5.so"
cc -O2 -fPIC -shared -I "$L" "$L/mod_shim.c" -ldl -o "$P/mod/libf5_mod.so"; cp -r --reflink=auto -- "$U"/{themes,translations,LUTs} "$P/dados/"; cp -- "$U/LICENSE" "$P/"
cd "$P"; find . -type f ! -name SHA256SUMS -print0 | sort -z | xargs -0 sha256sum > SHA256SUMS; echo "pacote: $(wc -l < SHA256SUMS) arquivos"
