#!/usr/bin/env python3
"""A recorded trip as positions once per second for `viaro ride`: ride.py trip.gpx > fixes.txt [--noise METRES]
Keep recordings of real trips out of the repository."""
import argparse, math, random, sys
import xml.etree.ElementTree as ET
from datetime import datetime
ap = argparse.ArgumentParser(); ap.add_argument("gpx"); ap.add_argument("--noise", type=float, default=0); o = ap.parse_args(); random.seed(1)
p = []
for t in ET.parse(o.gpx).getroot().iter():
    if not t.tag.endswith("}trkpt"): continue
    w = next(c.text for c in t if c.tag.endswith("}time")); p.append((datetime.fromisoformat(w.replace("Z", "+00:00")).timestamp(), float(t.get("lat")), float(t.get("lon"))))
t0 = p[0][0]; K = 111195; cl = math.cos(math.radians(p[0][1])); i = 0; l = []
for s in range(int(p[-1][0] - t0) + 1):
    while i + 1 < len(p) - 1 and p[i + 1][0] - t0 <= s: i += 1
    a, b = p[i], p[i + 1]; k = min(1, max(0, (s + t0 - a[0]) / max(.1, b[0] - a[0]))); l.append((a[1] + (b[1] - a[1]) * k, a[2] + (b[2] - a[2]) * k))
nx = ny = 0; br = 0
for s, (la, lo) in enumerate(l):
    a, b = l[max(0, s - 2)], l[min(len(l) - 1, s + 1)]; dy, dx = (b[0] - a[0]) * K, (b[1] - a[1]) * K * cl; d = math.hypot(dx, dy); v = d / max(1, min(len(l) - 1, s + 1) - max(0, s - 2))
    if d > 2: br = math.degrees(math.atan2(dx, dy)) % 360
    nx = nx * .9 + random.gauss(0, o.noise) * .44; ny = ny * .9 + random.gauss(0, o.noise) * .44  # errors of a receiver drift slowly
    print(f"{s} {la + ny / K:.6f} {lo + nx / K / cl:.6f} {v:.1f} {br:.0f} {max(4, o.noise * 1.5):.0f}")
