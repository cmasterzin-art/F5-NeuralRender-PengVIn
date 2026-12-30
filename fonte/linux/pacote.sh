#!/usr/bin/env bash
# pacote.sh: rebuilds everything in ../f5 (network files, library, mod, data files, SHA256SUMS) from linux/, upstream/ and motor/.
set -e; L=$(dirname "$(realpath "$0")"); F=$(realpath "$L/.."); U=$F/upstream/f5; P=$F/f5; mkdir -p "$P"/{mod,neural,dados}
"$L/model/build.sh" "$P/neural"
{ echo "static const uint32_t steady_spv[] = {"; glslc --target-env=vulkan1.2 -O -mfmt=num "$L/steady.comp" -o -; echo "};"; } > "$L/gen/steady_spv.h"
{ for v in encode steady; do echo "static const uint32_t superior_${v}_spv[] = {"; glslc --target-env=vulkan1.1 -O "-D${v^^}" -mfmt=num "$L/superior_temporal.comp" -o -; echo "};"; done; } > "$L/gen/superior_temporal_spv.h"
export F5_OBJ=$L/obj-o2 OPT=-O2; "$L/build.sh" "$L/units.txt"; . "$L/flags.sh"
[ "$F5_OBJ/absent.o" -nt "$L/gen/absent.cpp" ] || clang++ "${F5FLAGS[@]}" -O2 -fno-access-control -c "$L/gen/absent.cpp" -o "$F5_OBJ/absent.o"
"$L/link.sh" "$F5_OBJ/libf5.so"
cp --reflink=auto -- "$F5_OBJ/libf5.so" "$P/.libf5.so" && mv -fT -- "$P/.libf5.so" "$P/libf5.so"
cc -O2 -fPIC -shared -I "$L" "$L/mod_shim.c" -ldl -o "$P/mod/libf5_mod.so"; cp -r --reflink=auto -- "$U"/{themes,translations,LUTs} "$P/dados/"; cp -- "$U/LICENSE" "$P/"
cd "$P"; find . -type f ! -name SHA256SUMS -print0 | sort -z | xargs -0 sha256sum > SHA256SUMS; echo "pacote: $(wc -l < SHA256SUMS) arquivos"
