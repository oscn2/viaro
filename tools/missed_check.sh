#!/bin/bash
# Missed trains in the emulator: missed_check.sh MODE FIRST LAT,LON NAME [go] : fake_transit.py MODE FIRST, the user stands at LAT,LON.
# Chooses the first connection; with "go" starts the walk. Pictures NAME1 (after 5 s) and NAME2 (after WAIT s) beside each other in r_NAME.png
cd "$(dirname "$0")/.."; . tools/dev.sh; MODE=$1; FIRST=$2; AT=$3; N=$4; GO=$5; PORT=8155
python3 tools/fake_transit.py $PORT $MODE $FIRST > engine/build/fake_$N.log 2>&1 & F=$!
$A shell "cmd location set-location-enabled true; appops set com.android.shell android:mock_location allow; cmd location providers add-test-provider gps --supportsSpeed --supportsBearing 2>/dev/null; cmd location providers set-test-provider-enabled gps true"
( while sleep 1; do $A shell cmd location providers set-test-provider-location gps --location $AT --accuracy 5 >/dev/null 2>&1; done ) & P=$!
trap 'kill $P $F 2>/dev/null' EXIT
$A shell am force-stop $PKG; X=/data/data/$PKG/shared_prefs/settings.xml
$A shell "grep -q transitUrl $X || sed -i 's#</map>#<string name=\"transitUrl\">http://10.0.2.2:$PORT</string></map>#' $X"
$A logcat -c; $A shell "am start -W -a android.intent.action.VIEW -d 'geo:47.0502,8.3093?q=47.0502,8.3093(Ziel)' $PKG" >/dev/null; sleep 3
$A shell uiautomator dump /data/local/tmp/u.xml >/dev/null; c=$($A shell cat /data/local/tmp/u.xml | python3 -c "
import re,sys; m=re.search(r'content-desc=\"Train and bus\"[^>]*bounds=\"\[(\d+),(\d+)\]\[(\d+),(\d+)\]\"',sys.stdin.read()); print((int(m[1])+int(m[3]))//2,(int(m[2])+int(m[4]))//2) if m else print('')"); [ -n "$c" ] && $A shell input tap $c; sleep 1
tap Connections; sleep 4; $A shell input tap 400 ${ROW:-1500}; sleep 2; [ -n "$GO" ] && tap Go; sleep 5; shot ${N}1; sleep ${WAIT:-30}; shot ${N}2
[ -n "$TAKE" ] && { $A shell input tap 400 $TAKE; sleep 5; shot ${N}3; }
cat engine/build/fake_$N.log; $A logcat -d | grep -E "I/viaro|W/viaro|E/viaro|viaro +:|AndroidRuntime" | grep -v "map complete" | cut -c1-200 | tail -12
python3 - $N <<'P'
import sys,os; from PIL import Image
i=[Image.open(f).convert("RGB") for k in (1,2,3) if os.path.exists(f:=f"engine/build/shots/{sys.argv[1]}{k}.png")]; w,h=i[0].size; o=Image.new("RGB",(w*len(i),h)); [o.paste(x,(w*k,0)) for k,x in enumerate(i)]; o.resize((w*len(i)//2,h//2)).save(f"engine/build/shots/r_{sys.argv[1]}.png")
P
