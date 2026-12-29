#!/bin/sh
# F-02 S, F-03 i N-02 S na komputerze (components/flora_mission/host/sim_mc.c).
#   sh tools/analysis/sim_mc.sh [ziarno] [-v]
set -eu
cd "$(dirname "$0")/../../components"
OUT=$(mktemp -d)
trap 'rm -rf "$OUT"' EXIT
${CC:-cc} -O2 -Wall -Iflora_mission/include -Iflora_seek/include -Iflora_pilot/include -Iflora_nav/include \
    -o "$OUT/sim_mc" flora_mission/host/sim_mc.c flora_mission/flora_mission.c flora_seek/flora_seek.c \
    flora_pilot/flora_pilot.c flora_pilot/flora_area.c flora_nav/flora_sun.c -lm
for t in f02 f03 n02; do "$OUT/sim_mc" $t "$@" >"$OUT/$t.txt" & done
wait
cat "$OUT/f02.txt" "$OUT/f03.txt" "$OUT/n02.txt"
