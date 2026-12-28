#!/usr/bin/env bash
# Plays the menu in the running scene: opens it, NR off after shot a, on again after shot d, saves after shot f, closes.
D=$1; I=$D/menu2.input; say(){ echo "$*" >> "$I"; }
until R=$(grep -o '/home[^"]*\.log' "$D/menu2.log" 2>/dev/null | head -1) && [ -n "$R" ]; do sleep .5; done; S=${R%.log}.shots
wait_for(){ until [ -e "$S/$1.png" ] || grep -q "^rc" "$D/menu2.log"; do sleep .2; done; }
wait_for a; say key 45; sleep 1; say click 776 423; sleep .7; say click 946 361
wait_for d; say click 946 361
wait_for f; say click 969 1122; sleep .7; say key 45
