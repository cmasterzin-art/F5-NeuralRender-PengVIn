#!/usr/bin/env bash
# unidade.sh: the parts that need neither card nor game. Each *_test.cpp is built and run, all at once; any failure fails the whole.
T=$(dirname "$(realpath "$0")"); D=$(mktemp -d); trap 'rm -rf -- "$D"' EXIT; all=(); rc=0
for t in "$T"/*_test.cpp; do n=$(basename "$t" .cpp); (timeout 50 clang++ -std=c++23 -O1 -Wall -Werror -UNDEBUG -I "$T/.." "$t" -o "$D/$n" && timeout 10 "$D/$n") > "$D/$n.txt" 2>&1 & all+=("$!:$n"); done
for p in "${all[@]}"; do if wait "${p%%:*}"; then echo "${p#*:} ok"; else echo "${p#*:} FAILED"; head -20 "$D/${p#*:}.txt"; rc=1; fi; done; exit $rc
