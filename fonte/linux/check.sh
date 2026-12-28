#!/usr/bin/env bash
# Syntax-checks original F5 units in parallel: check.sh <outdir> unit.cpp...
. "$(dirname "$0")/flags.sh"; out=$1; shift; cd "$U/OptiScaler"
for u; do (timeout 100 clang++ "${F5FLAGS[@]}" -fsyntax-only -ferror-limit=0 "$u" >"$out/$(basename "$u").err" 2>&1; echo "$(grep -c 'error:' "$out/$(basename "$u").err") $u") & done; wait
