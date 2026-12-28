#!/bin/bash
# Trains and buses in the emulator: ride_check.sh LAT,LON LAT,LON NAME : stands at the first place, asks for the second, pictures NAME1..3
cd "$(dirname "$0")/.."; . tools/dev.sh; A1=$1; B1=$2; N=$3
$A shell "appops set com.android.shell android:mock_location allow; cmd location providers add-test-provider gps --supportsSpeed --supportsBearing 2>/dev/null; cmd location providers set-test-provider-enabled gps true"
( for i in $(seq 45); do $A shell cmd location providers set-test-provider-location gps --location $A1 --accuracy 5 >/dev/null 2>&1; sleep 1; done ) & P=$!
chip() { $A shell uiautomator dump /data/local/tmp/u.xml >/dev/null; $A shell cat /data/local/tmp/u.xml | python3 -c "
import re,sys; m=re.search(r'content-desc=\"(?:$1)\"[^>]*bounds=\"\[(\d+),(\d+)\]\[(\d+),(\d+)\]\"',sys.stdin.read()); print((int(m[1])+int(m[3]))//2,(int(m[2])+int(m[4]))//2) if m else print('')"; }
$A shell am force-stop $PKG; $A logcat -c; $A shell "am start -W -a android.intent.action.VIEW -d 'geo:$B1?q=$B1(Ziel)' $PKG" >/dev/null; sleep 3
c=$(chip "Train and bus"); [ -z "$c" ] && { echo "no train chip"; kill $P; exit 1; }; $A shell input tap $c; sleep 1; shot ${N}1; tap Connections; sleep ${WAIT:-6}; shot ${N}2
$A shell input tap 400 ${ROW:-1500}; sleep 2; shot ${N}3; kill $P 2>/dev/null
$A logcat -d | grep -E "viaro +:|I/viaro|W/viaro|AndroidRuntime" | grep -v "map complete" | tail -5
python3 -c "
from PIL import Image
i=[Image.open(f'engine/build/shots/${N}{k}.png').convert('RGB') for k in (1,2,3)]; w,h=i[0].size; o=Image.new('RGB',(w*3,h)); [o.paste(x,(w*k,0)) for k,x in enumerate(i)]; o.resize((w*3//2,h//2)).save('engine/build/shots/r.png')"
