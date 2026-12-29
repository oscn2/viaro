#!/bin/bash
# Repeats what crashed the old app. Usage: tools/stress.sh [starts] [turns]
cd "$(dirname "$0")/.."; . tools/dev.sh
N=${1:-50}; T=${2:-50}
$A logcat -b crash -c; $A shell settings put system accelerometer_rotation 0
bad=0; times=()
for i in $(seq $N); do
  $A shell am force-stop $PKG; t=$(start | grep -oE '[0-9]+'); [ -z "$t" ] && bad=$((bad+1)); times+=(${t:-0})
  [ $((i % 5)) = 0 ] && $A shell settings put system user_rotation $((RANDOM % 4))  # turn during the start
done
echo "cold starts: $N, failed: $bad, median $(printf '%s\n' "${times[@]}" | sort -n | sed -n "$((N/2+1))p") ms"
# such quick starts lead to safe mode, whose button the swipes would press: wait for a start that counts as good
$A shell settings put system user_rotation 0; $A shell input keyevent HOME; sleep 1; $A shell am force-stop $PKG; start >/dev/null; sleep 5
p0=$($A shell pidof $PKG)
for i in $(seq $T); do $A shell "settings put system user_rotation $((i % 4)); input swipe 300 900 700 500 120"; done
$A shell settings put system user_rotation 0
p1=$($A shell pidof $PKG); echo "turns while moving the map: $T, process before/after: $p0 / $p1"
# real re-creation: Android throws the screen away each time the app leaves the front
$A shell settings put global always_finish_activities 1
for i in $(seq 8); do $A shell input keyevent HOME; start >/dev/null; $A shell "cmd uimode night $([ $((i%2)) = 0 ] && echo no || echo yes)" >/dev/null; done
$A shell settings put global always_finish_activities 0
p2=$($A shell pidof $PKG); echo "screen re-created: 8, process before/after: $p1 / $p2"
sleep 1; c=$($A logcat -d -b crash | grep -cE "FATAL|signal|Process:"); a=$($A logcat -d | grep -c "ANR in $PKG"); echo "crashes: $c, freezes: $a"
[ -n "$p0" ] && [ "$bad$c$a" = 000 ] && [ "$p0" = "$p1" ] && [ "$p1" = "$p2" ] && echo PASSED || { echo FAILED; $A logcat -d -b crash | head -40; exit 1; }
