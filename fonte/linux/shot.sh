#!/usr/bin/env bash
# Rebuilds what changed, relinks and plays a script against the menu offscreen: shot.sh <out dir> <script words…>
. "$(dirname "$0")/flags.sh"; O=$R/linux/obj; d=$1; shift; mkdir -p "$d"; export F5_HOME=${F5_HOME:-$d/home}; mkdir -p "$F5_HOME"; cp -rn "$U/themes" "$F5_HOME/"
"$R/linux/build.sh" "$R/linux/units.txt"; "$R/linux/link.sh" || { grep -m5 error "$O/link.log"; exit 1; }
cd "$d"; timeout 60 "$O/menu_shot" "$O/libf5.so" "$d/" "$@" > "$d/run.log" 2>&1; r=$?; grep -v "\] \[info\]\|\] \[debug\]" "$d/run.log" | tail -${LINES_OUT:-15}; echo "rc $r"; [ $r -lt 128 ] || coredumpctl debug --no-pager -A "-batch -ex bt" menu_shot 2>/dev/null | grep "^#" | head -14 | cut -c1-220
