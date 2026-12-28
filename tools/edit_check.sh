#!/bin/bash
# Corrections in the emulator: edit_check.sh MODE LAT,LON : starts fake_osm.py and points the debug build to it. Then use tap and shot from dev.sh; stop with "kill $(cat engine/build/osm.pid)".
cd "$(dirname "$0")/.."; . tools/dev.sh; X=/data/data/$PKG/shared_prefs/settings.xml; [ -f engine/build/osm.pid ] && kill $(cat engine/build/osm.pid) 2>/dev/null; sleep .3
PYTHONUNBUFFERED=1 nohup python3 tools/fake_osm.py 8156 $1 $2 > engine/build/osm.log 2>&1 & echo $! > engine/build/osm.pid; sleep 2
$A shell am force-stop $PKG; $A shell "grep -q osmUrl $X || sed -i 's#</map>#<string name=\"osmUrl\">http://10.0.2.2:8156</string></map>#' $X"
$A logcat -c; $A shell "am start -W -a android.intent.action.VIEW -d 'geo:$2?q=$2(Ort)' $PKG" >/dev/null; sleep 3
