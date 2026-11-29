#!/bin/sh
# Host tests for q2-miami (x86-64 Linux, clang, python3 with Pillow):
#   1. the per-tile ground fields and the run-length cell map against the UEFI build's whole ones,
#      for every tile, layer and cell (FIELDCHECK)
#   2. the real game and platform layer on fbshim.so's fake /dev/fb0, driven through Q2 Pod's input
#      socket (test/drive.py): idle, gas and steer, the map, on foot; each must end on TERM with
#      status 0, the panel back on Q2 Pod's page and the socket gone
# Frames land in test/out/*.raw (test/view.py shows them).
set -e
cd "$(dirname "$0")/.."
mkdir -p test/out

echo "== fields and cell map against the UEFI build's"
HOSTDEFS=-DFIELDCHECK ./test/hostbuild.sh
CARD=$(mktemp -d)
mkdir -p "$CARD/.miami"
cp build/host/q2-miami "$CARD/.miami/"
# the checks run while it loads; TERM ends it after
( cd "$CARD/.miami" && LD_PRELOAD="$OLDPWD/build/host/fbshim.so" timeout -s TERM 20 ./q2-miami ) || true
grep FIELDCHECK "$CARD/.miami/miami.log"
for what in "values differing" "tile flags differing" "cells differing in runs"; do
    grep -q "FIELDCHECK $what: 0$" "$CARD/.miami/miami.log" || { echo "FAIL: FIELDCHECK $what"; exit 1; }
done
rm -rf "$CARD"

echo "== early culling: the same frame to the bit"
frame() { # $1: HOSTDEFS, $2: out file
    HOSTDEFS="$1" ./test/hostbuild.sh
    C=$(mktemp -d); mkdir -p "$C/.miami"; cp build/host/q2-miami "$C/.miami/"
    ( cd "$C/.miami" && Q2A_FRAMECHECK="$2" LD_PRELOAD="$OLDPWD/build/host/fbshim.so" ./q2-miami )
    grep -h "culled" "$C/.miami/miami.log" || true
    rm -rf "$C"
}
frame -DNO_EARLY_CULL "$PWD/test/out/frame-nocull.raw"
frame "" "$PWD/test/out/frame-cull.raw"
cmp test/out/frame-nocull.raw test/out/frame-cull.raw || { echo "FAIL: early culling changed the frame"; exit 1; }
frame -DFINISH_ON_MAIN "$PWD/test/out/frame-mainfinish.raw"
cmp test/out/frame-nocull.raw test/out/frame-mainfinish.raw || { echo "FAIL: the passes on the main core changed the frame"; exit 1; }
echo "frames identical"

echo "== the game on a fake Q2 screen"
./test/hostbuild.sh
for sc in idle gas release drag stick map foot pad; do
    python3 -I test/drive.py build/host test/out $sc > test/out/$sc.log
    grep -q "^exit status: 0" test/out/$sc.log || { echo "FAIL: $sc: exit status"; cat test/out/$sc.log; exit 1; }
    grep -q "^panel: yoffset 0 " test/out/$sc.log || { echo "FAIL: $sc: panel not handed back"; exit 1; }
    grep -q "^socket left: False" test/out/$sc.log || { echo "FAIL: $sc: socket left behind"; exit 1; }
    grep -q "MB allocated (5[0-9] MB at most)\|MB allocated ([1-4][0-9] MB at most)" test/out/$sc.log || { echo "FAIL: $sc: memory"; grep Loaded test/out/$sc.log; exit 1; }
    echo "$sc: ok ($(grep '^end: frames' test/out/$sc.log | sed 's/end: //'), $(grep -o 'Loaded in.*' test/out/$sc.log))"
done
val() { grep "^end: $2:" test/out/$1.log | sed 's/.*: //'; }
[ "$(val idle x)" = "$(val gas x)" ] && [ "$(val idle y)" = "$(val gas y)" ] && { echo "FAIL: gas: the car didn't move"; exit 1; }
turned() { d=$(( $(val $1 heading) - $(val idle heading) )); [ ${d#-} -gt 20 ]; }
turned gas || { echo "FAIL: gas: the wheel didn't steer ($(val idle heading) -> $(val gas heading))"; exit 1; }
turned drag || { echo "FAIL: drag: the wheel didn't steer"; exit 1; }
turned stick || { echo "FAIL: stick: the touchscreen didn't steer"; exit 1; }
moved() { [ "$(val $1 x)" != "$(val idle x)" ] || [ "$(val $1 y)" != "$(val idle y)" ]; }
moved release || { echo "FAIL: release: holding the screen didn't go"; exit 1; }
v=$(val release 'speed x1000'); [ ${v#-} -lt 10 ] || { echo "FAIL: release: still moving ($v) after letting go"; exit 1; }
moved pad && turned pad || { echo "FAIL: pad: RT and the stick didn't drive and steer"; exit 1; }
[ "$(val pad waypoint)" = 1 ] || { echo "FAIL: pad: A on the map set no waypoint"; exit 1; }
[ "$(val pad 'in a vehicle')" = 0 ] || { echo "FAIL: pad: Y didn't get out"; exit 1; }
[ "$(val pad weapon)" != 1 ] || { echo "FAIL: pad: RB didn't change the weapon"; exit 1; }
grep -q "^controller socket left: False" test/out/pad.log || { echo "FAIL: pad: the controller socket was left behind"; exit 1; }
[ "$(val map waypoint)" = 1 ] || { echo "FAIL: map: no waypoint"; exit 1; }
[ "$(val foot 'in a vehicle')" = 0 ] || { echo "FAIL: foot: still in the car"; exit 1; }
[ "$(val foot weapon)" = 0 ] || { echo "FAIL: foot: Next didn't change the weapon"; exit 1; }
echo "controls: ok (a controller drove, steered, set a waypoint, got out and changed weapon; a thumb down went and letting go stopped, gas moved the car, the wheel steered (and the stick with controls-stick), a waypoint set, out of the car, weapon changed)"
