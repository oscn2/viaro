#!/usr/bin/env python3
"""Compares our car routes with OSRM and Valhalla (public demo servers; random trips, one request at a time).
route_check.py REGION.viaro [--count 15] [--seed 1] [--near LAT,LON,KM]   Results of the others are cached in engine/build/routecache."""
import argparse, json, math, pathlib, random, subprocess, time, urllib.request, hashlib
R = pathlib.Path(__file__).resolve().parent.parent; C = R / "engine/build/routecache"; C.mkdir(parents=True, exist_ok=True)
# towns spread over Switzerland; the trips start and end a few km around them
T = [(47.39,8.05),(46.95,7.44),(46.20,6.14),(47.56,7.59),(47.05,8.31),(46.85,9.53),(46.01,8.96),(46.23,7.36),(47.42,9.37),(47.00,6.93),(46.52,6.63),(46.69,7.87),(47.14,7.25),(47.70,8.63),(46.50,9.84),(46.80,7.16),(47.50,8.72),(47.17,8.52),(46.19,9.02),(47.36,7.34),(46.90,8.63),(46.32,7.98)]
def get(url, data=None):
    k = C / (hashlib.sha1((url + str(data)).encode()).hexdigest() + ".json")
    if k.exists(): return json.loads(k.read_text())
    r = urllib.request.Request(url, data=data and json.dumps(data).encode(), headers={"User-Agent": "route-check/1.0", "Content-Type": "application/json"})
    d = json.loads(urllib.request.urlopen(r, timeout=25).read()); k.write_text(json.dumps(d)); time.sleep(.4); return d
def dec(s, p):
    o, i, a, b = [], 0, 0, 0
    while i < len(s):
        for w in (0, 1):
            sh = v = 0
            while True:
                c = ord(s[i]) - 63; i += 1; v |= (c & 31) << sh; sh += 5
                if c < 32: break
            v = ~(v >> 1) if v & 1 else v >> 1
            if w: b += v
            else: a += v
        o.append((a / p, b / p))
    return o
def cells(pts):
    s = set()
    for (a, b), (c, d) in zip(pts, pts[1:]):
        n = max(1, int(math.hypot(a - c, (b - d) * .68) / .0003))
        for i in range(n): s.add((round((a + (c - a) * i / n) / .0006), round((b + (d - b) * i / n) / .0009)))
    return s
def share(p, q):  # part of p that runs along q
    a, b = cells(p), cells(q); return sum(any((x + i, y + j) in b for i in (-1, 0, 1) for j in (-1, 0, 1)) for x, y in a) / max(1, len(a))
LONDON = [(51.51,-.13),(51.47,-.45),(51.50,-.02),(51.55,.07),(51.37,-.10),(51.58,-.34),(51.65,-.08),(51.41,-.30),(51.46,-.01),(51.61,-.28),(51.44,.15),(51.53,-.20),(51.56,-.10),(51.40,.02),(51.60,.02),(51.46,-.19),(51.54,-.48),(51.49,.07)]
ap = argparse.ArgumentParser(); ap.add_argument("region"); ap.add_argument("--count", type=int, default=15); ap.add_argument("--seed", type=int, default=1); ap.add_argument("--london", action="store_true"); ap.add_argument("--near", default="", help="LAT,LON: trips within about 10 km of there"); a = ap.parse_args(); T = LONDON if a.london else T
if a.near: y, x = map(float, a.near.split(",")); f = 1 / math.cos(math.radians(y)); T = [(y + r * math.sin(w), x + r * f * math.cos(w)) for r in (.0, .04, .08) for w in (0, 1.05, 2.1, 3.14, 4.19, 5.24)]
rnd = random.Random(a.seed); trips = []
for _ in range(a.count):
    s, e = rnd.sample(T, 2); j = lambda t: (round(t[0] + rnd.uniform(-.03, .03), 5), round(t[1] + rnd.uniform(-.045, .045), 5)); trips.append((j(s), j(e)))
out = subprocess.run([R / "engine/build/viaro", "route", a.region, "-"], input="\n".join(f"{s[0]},{s[1]} {e[0]},{e[1]}" for s, e in trips), capture_output=True, text=True).stdout.splitlines()
print(" trip                              ours km  min | OSRM km  min same% | Valh km  min same% |  ms"); rt = []; rv = []
for (s, e), l in zip(trips, out):
    o = json.loads(l); row = f"{s[0]:.3f},{s[1]:.3f} {e[0]:.3f},{e[1]:.3f}  {o['m']/1000:6.1f} {o['s']/60:5.0f} |"
    try:
        r = get(f"https://router.project-osrm.org/route/v1/driving/{s[1]},{s[0]};{e[1]},{e[0]}?overview=full")["routes"][0]; row += f" {r['distance']/1000:6.1f} {r['duration']/60:5.0f} {100*share(o['pts'], dec(r['geometry'], 1e5)):4.0f}% |"; rt.append(o["s"] / r["duration"])
    except Exception as x: row += f" {type(x).__name__:>18} |"
    try:
        t = get("https://valhalla1.openstreetmap.de/route", {"locations": [{"lat": s[0], "lon": s[1]}, {"lat": e[0], "lon": e[1]}], "costing": "auto"})["trip"]; row += f" {t['summary']['length']:6.1f} {t['summary']['time']/60:5.0f} {100*share(o['pts'], sum((dec(g['shape'], 1e6) for g in t['legs']), [])):4.0f}% |"; rv.append(o["s"] / t["summary"]["time"])
    except Exception as x: row += f" {type(x).__name__:>18} |"
    print(row, f"{o['ms']:4.0f}")
m = lambda v: sorted(v)[len(v) // 2] if v else 0
print(f"median time ours/OSRM {m(rt):.2f}, ours/Valhalla {m(rv):.2f}")
