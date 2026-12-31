#!/usr/bin/env python3
"""Drives in the emulator: drive.py LAT,LON LAT,LON [--from S] [--to S] [--fast N] [--shots S,S,...] [--nogo]
Positions come from the engine's own route, once per second (none in tunnels). The app is told the destination by a geo: link
and the route starts by its countdown. Pictures go to engine/build/shots. Needs `source tools/dev.sh; emu` before."""
import argparse, os, subprocess, sys, time
ap=argparse.ArgumentParser(); ap.add_argument("a"); ap.add_argument("b"); ap.add_argument("--from",dest="start",type=int,default=0); ap.add_argument("--to",type=int,default=10**9); ap.add_argument("--fast",type=float,default=1); ap.add_argument("--shots",default=""); ap.add_argument("--nogo",action="store_true"); ap.add_argument("--name",default="d"); ap.add_argument("--dest",help="destination other than the driven one: leaves the route"); ap.add_argument("--at",action="append",default=[],help="SECOND:adb shell command")
ap.add_argument("--way",default="",help="bike or foot"); ap.add_argument("--map",default="",help="another map than ch, like london"); ap.add_argument("--maps",default="",help="more maps besides ch, like freiburg,stuttgart"); o=ap.parse_args(); root=os.path.dirname(os.path.dirname(os.path.abspath(__file__))); eng=root+"/engine/build"
adb=[os.environ["ANDROID_HOME"]+"/platform-tools/adb","-s",os.environ.get("VIARO_DEVICE","emulator-5554")]
tr=[l.split() for l in subprocess.run([eng+"/viaro","track",eng+(f"/data/{o.map}.viaro" if o.map else "/data/ch6.viaro" if o.way else "/data/ch.viaro"),o.a,o.b]+[eng+f"/data/{m}.viaro" for m in o.maps.split(",") if m],capture_output=True,text=True,check=True,env={**os.environ,**({"VIARO_WAY":o.way} if o.way else {})}).stdout.splitlines()]
def sh(c): return subprocess.run(adb+["shell",c],capture_output=True,text=True).stdout
p=subprocess.Popen(adb+["shell"],stdin=subprocess.PIPE,text=True,stdout=subprocess.DEVNULL)
def cmd(c): p.stdin.write(c+"\n"); p.stdin.flush()
def pos(r): cmd(f"cmd location providers set-test-provider-location gps --location {r[1]},{r[2]} --accuracy 5")
cmd("appops set com.android.shell android:mock_location allow"); cmd("cmd location providers add-test-provider gps --supportsSpeed --supportsBearing 2>/dev/null"); cmd("cmd location providers set-test-provider-enabled gps true")
i=min(o.start,len(tr)-1); pos(tr[i]); time.sleep(1); shots=[int(x) for x in o.shots.split(",") if x]; subprocess.run(adb+["logcat","-c"])
if not o.nogo:
    sh('am force-stop app.viaro; su 0 rm -f /data/data/app.viaro/shared_prefs/trip.xml')
    la,lo=(o.dest or o.b).split(","); print(sh(f"am start -W -a android.intent.action.VIEW -d 'geo:{la},{lo}?q={la},{lo}(Testziel)' app.viaro").strip().splitlines()[-1]); 
    for k in range(3): pos(tr[i]); time.sleep(.7)
    sh("uiautomator dump /data/local/tmp/u.xml"); x=sh("cat /data/local/tmp/u.xml"); import re
    if o.way:
        c=re.search(r'content-desc="(?:%s)"[^>]*bounds="\[(\d+),(\d+)\]\[(\d+),(\d+)\]"'%("Bicycle|Velo" if o.way=="bike" else "On foot|Zu Fuss"),x); b=list(map(int,c.groups())); sh(f"input tap {(b[0]+b[2])//2} {(b[1]+b[3])//2}"); time.sleep(1); sh("uiautomator dump /data/local/tmp/u.xml"); x=sh("cat /data/local/tmp/u.xml")
    m=re.search(r'text="(?:Drive there|Hinfahren|Cycle there|Mit dem Velo hin|Walk there|Zu Fuss hin)"[^>]*bounds="\[(\d+),(\d+)\]\[(\d+),(\d+)\]"',x)
    if not m: print("no button"); sys.exit(1)
    a=list(map(int,m.groups())); sh(f"input tap {(a[0]+a[2])//2} {(a[1]+a[3])//2}")
    for k in range(11): pos(tr[i]); time.sleep(1)
t0=time.monotonic()
while i<min(len(tr),o.to):
    r=tr[i]
    if r[5]=="0": pos(r)
    if shots and i>=shots[0]: subprocess.Popen(f"{' '.join(adb)} exec-out screencap -p > {eng}/shots/{o.name}{shots.pop(0)}.png",shell=True)
    for x in o.at:
        if int(x.split(':',1)[0])==i: subprocess.Popen(adb+['shell',x.split(':',1)[1]],stdout=subprocess.DEVNULL)
    i+=1; d=t0+(i-o.start)/o.fast-time.monotonic(); time.sleep(max(0,d))
time.sleep(1); p.stdin.close(); print(subprocess.run(adb+["logcat","-d","-v","time","-s","viaro:*","AndroidRuntime:E","DEBUG:*"],capture_output=True,text=True).stdout[-6000:])
