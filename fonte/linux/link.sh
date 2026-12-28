#!/usr/bin/env bash
# Links the objects of linux/units.txt into the F5 mod. link.sh [out.so] ; undefined symbols are listed, not hidden.
. "$(dirname "$0")/flags.sh"; O=${F5_OBJ:-$R/linux/obj}; V=$R/linux/obj/vendor; out=${1:-$O/libf5.so}; objs=()
while read -r u; do u=${u#../../../}; objs+=("$O/${u//\//_}.o"); done < "$R/linux/units.txt"; [ -e "$O/absent.o" ] && objs+=("$O/absent.o")
clang++ -shared -o "$out" "${objs[@]}" -Wl,--gc-sections -Wl,-z,defs -Wl,--no-dependent-libraries -Wl,--error-limit=0 -Wl,--exclude-libs,ALL -fuse-ld=lld \
 "$V/rml2/librmlui.a" "$V/svg/libsvg.a" -lfreetype -lvulkan -lpthread -ldl 2>"$O/link.log"
