#!/usr/bin/env python3
"""Compares bicycle and walking routes with Valhalla (public FOSSGIS server, few requests). path_check.py FILE [n]"""
import json, os, random, re, subprocess, sys, time, urllib.request
eng=os.path.dirname(os.path.dirname(os.path.abspath(__file__)))+"/engine/build/viaro"; f=sys.argv[1]; n=int(sys.argv[2]) if len(sys.argv)>2 else 10; random.seed(5)
towns=[(46.948,7.447),(47.377,8.541),(47.05,8.309),(46.204,6.143),(47.424,9.377),(46.85,9.53),(47.56,7.59),(46.23,7.36),(46.0,8.95),(47.17,8.52),(46.62,8.04),(46.52,6.63)]
for i in range(n):
    mode="foot" if i%2 else "bike"; a=random.choice(towns); r=.02 if mode=="foot" else .12; p=[a[0]+random.uniform(-r/4,r/4),a[1]+random.uniform(-r/4,r/4)]; q=[a[0]+random.uniform(-r,r),a[1]+random.uniform(-r,r)*1.4]
    s=lambda x:"%.5f,%.5f"%tuple(x)
    o=subprocess.run([eng,"path",mode,s(p),s(q),f],capture_output=True,text=True,env={**os.environ,"VIARO_QUIET":"1"}).stdout; m=re.search(r"([\d.]+) km (\d+) min",o); mine=(float(m[1]),int(m[2])) if m else None
    b=json.dumps({"locations":[{"lat":x[0],"lon":x[1]} for x in (p,q)],"costing":"pedestrian" if i%2 else "bicycle","directions_type":"none"}).encode()
    try: t=json.load(urllib.request.urlopen(urllib.request.Request("https://valhalla1.openstreetmap.de/route",b,{"Content-Type":"application/json","User-Agent":"route-comparison"}),timeout=20))["trip"]["summary"]; other=(round(t["length"],2),round(t["time"]/60))
    except Exception as e: other=str(e)
    print(mode,s(p),s(q),"viaro",mine,"valhalla",other,"ratio %.2f"%(mine[0]/other[0]) if mine and isinstance(other,tuple) and other[0] else ""); time.sleep(1.1)
