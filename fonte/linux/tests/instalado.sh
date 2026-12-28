#!/usr/bin/env bash
# instalado.sh <name>: the frozen scene with the INSTALLED profile, its own config and mods, and no environment help except test input.
F=$(realpath "$(dirname "$(realpath "$0")")/../.."); D=$F/build/teste/medidas; : > "$D/$1.input"; export F5_TEST_INPUT=$D/$1.input
timeout 280 "$F/porte/pengvin" run --config "$F/perfil/config.toml" --scene "$F/build/teste/cena.txt" --json > "$D/$1.log" 2>&1; echo "rc $?" >> "$D/$1.log"
