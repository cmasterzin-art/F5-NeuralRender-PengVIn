#!/usr/bin/env bash
# Regenerates the "absent on Linux" answers from what is really undefined, then links with nothing left undefined.
. "$(dirname "$0")/flags.sh"; O=${F5_OBJ:-$R/linux/obj}; [ -e "$O/absent.o" ] && mv "$O/absent.o" "$O/absent.old"
"$R/linux/link.sh"; grep -oP "undefined symbol: \K.*" "$O/link.log" | sort -u > "$O/undefined.txt"; echo "indefinidos: $(wc -l < "$O/undefined.txt")"
python3 "$R/linux/absent.py" "$O" "$U/OptiScaler" "$R/linux/gen/absent.cpp" "$O/undefined.txt"
clang++ "${F5FLAGS[@]}" ${OPT:-} -fno-access-control -c "$R/linux/gen/absent.cpp" -o "$O/absent.o" 2>&1 | grep error: | cut -c1-260 | sort -u
"$R/linux/link.sh"; grep "undefined symbol\|error:" "$O/link.log" | sort -u | head -${1:-20}
