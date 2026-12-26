#!/usr/bin/env python3
"""Built-in world map: make_world.py DIR_WITH_NATURAL_EARTH_GEOJSON OUT.txt, then `viaro world OUT.txt world.viaro TEMPDIR`.
Source: Natural Earth (public domain), https://github.com/nvkelso/natural-earth-vector, folder geojson, 1:10m unless named otherwise."""
import json,sys
src,dst=sys.argv[1:3]; out=open(dst,"w")
def load(n): return [(({k.lower():v for k,v in f["properties"].items()}),f["geometry"]) for f in json.load(open(f"{src}/{n}.geojson"))["features"] if f["geometry"]]
def clean(s): return str(s or "").replace("|"," ").replace("\n"," ").strip()
def pts(l): return " ".join(f"{x:.5f} {max(-85.0,min(85.0,y)):.5f}" for x,y,*_ in l)
def write(kind,cls,z,name,de,rank,geoms):
    z=3 if z is None else z; out.write("|".join([kind,cls,str(max(0,int(z))),clean(name),clean(de) if clean(de)!=clean(name) else "",str(int(rank)),";".join(geoms)])+"\n")
def lines(g): return g["coordinates"] if g["type"]=="MultiLineString" else [g["coordinates"]]
def polys(g): return g["coordinates"] if g["type"]=="MultiPolygon" else [g["coordinates"]]
def split(l,n=12): return [l[i:i+n+1] for i in range(0,max(1,len(l)-1),n)]  # short pieces: they are left out one by one where a region is loaded
for p,g in load("ne_10m_ocean"):
    for q in polys(g): write("ocean","open",0,"","",0,map(pts,q))
for p,g in load("ne_10m_glaciated_areas"):
    for q in polys(g): write("landcover","ice",p["min_zoom"],"","",0,map(pts,q))
for p,g in load("ne_10m_urban_areas"):
    if p["min_zoom"]<=7.5:
        for q in polys(g): write("landuse","residential",max(5,p["min_zoom"]),"","",0,map(pts,q))
for p,g in load("ne_10m_lakes"):
    for q in polys(g): write("water","lake",min(7,p["min_zoom"]),p["name"],"",0,map(pts,q))
for p,g in load("ne_10m_rivers_lake_centerlines"):
    if p["min_zoom"]<=7 and "Lake" not in p["featurecla"]:
        for l in lines(g): 
            for s in split(l): write("waterway","river",max(3,p["min_zoom"]),"","",0,[pts(s)])
for p,g in load("ne_10m_admin_0_boundary_lines_land"):
    for l in lines(g):
        for s in split(l): write("boundary","border",p["min_zoom"],"","",2,[pts(s)])
for p,g in load("ne_10m_admin_1_states_provinces_lines"):
    if p["min_zoom"]<=7:
        for l in lines(g):
            for s in split(l): write("boundary","border",max(4,p["min_zoom"]),"","",4,[pts(s)])
for p,g in load("ne_10m_roads"):
    if p["min_zoom"]<=7 and p["type"] not in("Ferry Route","Ferry, seasonal"):
        for l in lines(g):
            for s in split(l): write("road","motorway" if p["expressway"] else "primary",max(4,p["min_zoom"]),"","",0,[pts(s)])
for p,g in load("ne_50m_admin_0_countries"):
    if p.get("label_x") is not None: write("place","country",max(1,p["min_label"]-1),p["name_en"] if p.get("name_en") else p["name"],p["name_de"],100-p["labelrank"],[f"{p['label_x']} {p['label_y']}"])
for p,g in load("ne_10m_populated_places"):
    big=p["pop_max"] or 0; write("place","city" if big>=100000 or p["adm0cap"] else "town",min(7,max(3,p["min_zoom"])),p["name"],p.get("name_de"),big,[pts([g["coordinates"]])])
