#!/usr/bin/env bash
# Opens the menu in the scene "passes3" after shot a and presses Save Settings, looking for the button's row.
D=$1; I=$D/passes3.input; until R=$(grep -o '/home[^"]*\.log' "$D/passes3.log" 2>/dev/null | head -1) && [ -n "$R" ]; do sleep .5; done; S=${R%.log}.shots
until [ -e "$S/a.png" ] || grep -q "^rc" "$D/passes3.log"; do sleep .2; done
echo key 45 >> "$I"; sleep 1; for x in 1424; do echo click $x 1122 >> "$I"; sleep .8; done; echo key 45 >> "$I"
