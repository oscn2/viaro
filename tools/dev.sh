# source tools/dev.sh : helpers for driving the app in the emulator
[ -f "${BASH_SOURCE%/*}/local.sh" ] && . "${BASH_SOURCE%/*}/local.sh"  # your machine: export ANDROID_HOME=...
: "${ANDROID_HOME:?set ANDROID_HOME}"

A="$ANDROID_HOME/platform-tools/adb -s ${VIARO_DEVICE:-emulator-5554}"
PKG=app.viaro
SHOTS=${SHOTS:-$PWD/engine/build/shots}; mkdir -p "$SHOTS"
shot() { $A exec-out screencap -p > "$SHOTS/$1.png"; }
tap() { # tap by visible text
  $A shell uiautomator dump /data/local/tmp/u.xml >/dev/null 2>&1
  local b; b=$($A shell cat /data/local/tmp/u.xml | tr '>' '\n' | grep -F "text=\"$1\"" | head -1 | grep -oE 'bounds="[^"]+' | grep -oE '[0-9]+' | tr '\n' ' ')
  [ -z "$b" ] && { echo "no button: $1"; return 1; }
  set -- $b; $A shell input tap $((($1+$3)/2)) $((($2+$4)/2))
}
status() { $A shell su 0 cat /data/data/$PKG/files/import.status 2>/dev/null | tr '\n' ' '; echo; }
start() { $A shell am start -W -n $PKG/app.viaro.MainActivity | grep -E "TotalTime|Error"; }
emu() { # software rendering: the emulator's GPU mode crashes on this PC when an app dies
  nohup systemd-run --user --scope -q -p MemoryHigh=11G -p MemoryMax=12G -p MemorySwapMax=0 "$ANDROID_HOME/emulator/emulator" -avd viaro -no-window -no-audio -no-boot-anim -no-snapshot -gpu ${1:-swiftshader_indirect} > engine/build/emulator.log 2>&1 &
  timeout 60 $A wait-for-device; for i in $(seq 40); do [ "$($A shell getprop sys.boot_completed 2>/dev/null | tr -d '\r')" = 1 ] && break; sleep 1; done; $A root >/dev/null; sleep 1; timeout 20 $A wait-for-device
}
view() { # view lat lon zoom tilt bearing : restart at this camera
  $A shell am force-stop $PKG; local u; u=$($A shell stat -c %u /data/data/$PKG)
  printf '<?xml version="1.0" encoding="utf-8" standalone="yes" ?>\n<map><float name="lat" value="%s"/><float name="lon" value="%s"/><float name="zoom" value="%s"/><float name="tilt" value="%s"/><float name="bearing" value="%s"/></map>' "$1" "$2" "$3" "$4" "$5" > engine/build/camera.xml
  $A push engine/build/camera.xml /data/data/$PKG/shared_prefs/camera.xml >/dev/null; $A shell "chown $u:$u /data/data/$PKG/shared_prefs/camera.xml; chmod 660 /data/data/$PKG/shared_prefs/camera.xml"; start >/dev/null
}
type() { $A shell input text "$(echo "$1" | sed 's/ /%s/g')"; }
texts() { $A shell uiautomator dump /data/local/tmp/u.xml >/dev/null; $A shell cat /data/local/tmp/u.xml | grep -oE 'text="[^"]+"' | cut -c7- | tr '\n' ' '; echo; }
side() { (cd "$SHOTS"; python3 -c "
import sys; from PIL import Image
i=[Image.open(f'{n}.png').convert('RGB') for n in sys.argv[1:]]; w,h=i[0].size; o=Image.new('RGB',(w*len(i),h)); [o.paste(x,(w*k,0)) for k,x in enumerate(i)]; o.resize((w*len(i)//2,h//2)).save('all.png')" "$@"); }  # pictures beside each other: all.png
