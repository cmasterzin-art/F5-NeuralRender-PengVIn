#!/usr/bin/env bash
# Builds original F5 units to objects with a shared precompiled header, skipping up-to-date ones.
# build.sh <file listing units relative to OptiScaler/>   (OPT=-O2 for the release build)
. "$(dirname "$0")/flags.sh"; export O=${F5_OBJ:-$R/linux/obj}; export OPT=${OPT:--O0}; mkdir -p "$O"; cd "$U/OptiScaler"
printf '%s\n' "${F5FLAGS[@]}" $OPT > "$O/flags.rsp"
if [ -z "$(find "$O/pch.h.pch" -newer "$R/linux/flags.sh" 2>/dev/null)" ] || [ -n "$(find "$R/linux/win" pch.h Config.h -newer "$O/pch.h.pch" | head -1)" ]; then
 clang++ @"$O/flags.rsp" -x c++-header pch.h -o "$O/pch.h.pch" || exit 1; fi
# An object is current while it is newer than its source, the precompiled header and every file its last compilation read ($o.d).
one(){ n=${1#../../../}; o=$O/${n//\//_}.o
 if [ -s "$o" ] && [ -s "$o.d" ] && [ "$o" -nt "$1" ] && [ "$o" -nt "$O/pch.h.pch" ] && ! sed -e '1s/^[^:]*://' -e 's/\\$//' "$o.d" | xargs -r sh -c 'for f; do [ "$f" -nt "$0" ] && echo x; done; :' "$o" | grep -q x; then exit 0; fi
 nice timeout 200 clang++ @"$O/flags.rsp" -include-pch "$O/pch.h.pch" -MMD -MF "$o.d" -c -ferror-limit=0 "$1" -o "$o" >"$o.log" 2>&1 || { rm -f "$o.d"; echo "$(grep -c 'error:' "$o.log") $1"; }; }
export -f one; xargs -P "${JOBS:-10}" -I{} bash -c 'one "$1"' _ {} < "$1"
