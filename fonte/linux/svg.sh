#!/usr/bin/env bash
# lunasvg + plutovg with upstream's own hardening (rmlui_static.vcxproj): no file opens from a theme's SVG, bounded picture memory.
. "$(dirname "$0")/flags.sh"; S=$R/linux/obj/vendor/svg; mkdir -p "$S"; X=$U/external/lunasvg; M=$U/OptiScaler/menu/rml
D="-DLUNASVG_BUILD -DLUNASVG_BUILD_STATIC -DLUNASVG_DISABLE_LOAD_SYSTEM_FONTS -DPLUTOVG_BUILD -DPLUTOVG_BUILD_STATIC -DPLUTOVG_DISABLE_FONT_FACE_CACHE_LOAD -I$X/include -I$X/plutovg/include -I$X/plutovg/source -fPIC -O2 -w -ffunction-sections -fvisibility=hidden"
for f in "$X"/source/*.cpp; do echo "clang++ -std=c++17 $D -Dplutovg_surface_load_from_image_file=optiscaler_svg_no_files -c $f -o $S/l_$(basename "$f").o"; done > "$S/cmds"
for f in "$X"/plutovg/source/*.c "$M/svg_no_files.c"; do echo "clang $D -DSTBI_MALLOC=optiscaler_stb_malloc -DSTBI_REALLOC=optiscaler_stb_realloc -DSTBI_FREE=free -include $M/stb_limits.h -c $f -o $S/p_$(basename "$f").o"; done >> "$S/cmds"
xargs -P 8 -I{} sh -c '{}' < "$S/cmds" && ar rcs "$S/libsvg.a" "$S"/*.o
