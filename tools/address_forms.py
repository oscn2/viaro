#!/usr/bin/env python3
"""Addresses as people write them: address_forms.py PLACE... [--n 40] [--show 10]
Every real address of the map is asked in many local spellings; then again as if its house number were missing (estimate); then corners of two streets."""
import argparse, json, math, os, random, re, subprocess, sys, unicodedata
from collections import defaultdict
from pathlib import Path
R = Path(__file__).resolve().parent.parent; V = Path(os.environ.get("VIARO", R / "engine/build/viaro")); D = R / "engine/build/city"
# style, centre, city as people write it, country
P = {"Bogota": ("co", 4.6486, -74.0800, "Bogotá", "Colombia"), "Medellin": ("co", 6.2476, -75.5658, "Medellín", "Colombia", "Colombia"), "Cali": ("co", 3.4372, -76.5225, "Cali", "Colombia", "Colombia"), "Barranquilla": ("co", 10.9878, -74.7889, "Barranquilla", "Colombia", "Colombia"),
 "Lima": ("pe", -12.0464, -77.0300, "Lima", "Perú"), "Cusco": ("pe", -13.5170, -71.9785, "Cusco", "Perú"), "Arequipa": ("pe", -16.3989, -71.5350, "Arequipa", "Perú", "Peru"),
 "BuenosAires": ("ar", -34.6037, -58.3816, "Buenos Aires", "Argentina"), "LaPlata": ("ar", -34.9205, -57.9536, "La Plata", "Argentina"), "Montevideo": ("ar", -34.9011, -56.1645, "Montevideo", "Uruguay"), "Asuncion": ("ar", -25.2822, -57.6351, "Asunción", "Paraguay", "Paraguay"),
 "Santiago": ("cl", -33.4372, -70.6506, "Santiago", "Chile"), "MexicoCity": ("mx", 19.4326, -99.1332, "Ciudad de México", "México"), "Guatemala": ("gt", 14.6349, -90.5069, "Guatemala", "Guatemala"), "SanSalvador": ("gt", 13.6989, -89.1914, "San Salvador", "El Salvador", "ElSalvador"), "Tegucigalpa": ("gt", 14.0900, -87.2060, "Tegucigalpa", "Honduras", "Honduras"),
 "RiodeJaneiro": ("br", -22.9068, -43.1729, "Rio de Janeiro", "Brasil"), "Curitiba": ("br", -25.4296, -49.2713, "Curitiba", "Brasil"), "PortoAlegre": ("br", -30.0331, -51.2300, "Porto Alegre", "Brasil"),
 "Quito": ("ec", -0.2202, -78.5123, "Quito", "Ecuador", "Ecuador"), "Guayaquil": ("ec", -2.1900, -79.8875, "Guayaquil", "Ecuador", "Ecuador"), "LaPaz": ("ar", -16.4955, -68.1336, "La Paz", "Bolivia"), "SantaCruz": ("ar", -17.7834, -63.1821, "Santa Cruz", "Bolivia", "Bolivia"), "Sucre": ("ar", -19.0476, -65.2595, "Sucre", "Bolivia"),
 "SanJose": ("gt", 9.9333, -84.0833, "San José", "Costa Rica", "CostaRica"), "Managua": ("gt", 12.1500, -86.2700, "Managua", "Nicaragua", "Nicaragua"), "PanamaCity": ("gt", 8.9824, -79.5199, "Panamá", "Panamá", "Panama"), "Havana": ("ar", 23.1330, -82.3830, "La Habana", "Cuba", "Cuba"), "Caracas": ("ar", 10.5000, -66.9000, "Caracas", "Venezuela", "Venezuela"), "SantoDomingo": ("ar", 18.4800, -69.9200, "Santo Domingo", "República Dominicana", "DomRep"),
 "Concepcion": ("cl", -36.8270, -73.0503, "Concepción", "Chile", "Chile")}
plain = lambda s: "".join(c for c in unicodedata.normalize("NFD", s) if not unicodedata.combining(c))
def far(a, b, c, d): return math.hypot(a - c, (b - d) * math.cos(math.radians(a))) * 111195
SHORT = {"co": [("Avenida Carrera", "AK"), ("Avenida Calle", "AC"), ("Carrera", "Cra."), ("Calle", "Cl."), ("Transversal", "Tv."), ("Diagonal", "Dg."), ("Avenida", "Av.")],
 "br": [("Rua", "R."), ("Avenida", "Av."), ("Travessa", "Tv."), ("Alameda", "Al."), ("Praça", "Pça."), ("Estrada", "Estr."), ("Rodovia", "Rod."), ("Doutor", "Dr."), ("Professor", "Prof."), ("General", "Gal."), ("Coronel", "Cel."), ("Marechal", "Mal."), ("Santo", "Sto."), ("Santa", "Sta.")],
 "": [("Avenida", "Av."), ("Jirón", "Jr."), ("Pasaje", "Psje."), ("Calle", "C."), ("Boulevard", "Blvd."), ("Bulevar", "Blvr."), ("Calzada", "Calz."), ("Prolongación", "Prol."), ("General", "Gral."), ("Doctor", "Dr."), ("Coronel", "Cnel."), ("Presidente", "Pdte."), ("Ingeniero", "Ing."), ("Almirante", "Alte."), ("Mariscal", "Mcal."), ("Santa", "Sta."), ("Santo", "Sto."), ("Teniente", "Tte."), ("Capitán", "Cap.")]}
def short(style, s):
    for a, b in SHORT.get(style, SHORT[""]): s = re.sub(rf"\b{a}\b", b, s)
    return s
def loose(s, h, city):  # only the numbers, in any order; the street kind often left out
    m = re.match(r"^(?:Avenida )?(Calle|Carrera) (\d+ ?[A-Z]?)$", s); k = re.match(r"^#?\s*(\d+\s?[A-Za-z]?)\s*-\s*(\d+)$", h)
    if not m or not k or int(k[2]) > 199: return []
    n = m[2].replace(" ", ""); a, b = k[1].replace(" ", ""), k[2]; me, ot = ("c", "cra") if m[1] == "Calle" else ("cra", "c"); city = plain(city).lower()
    return [f"{ot.upper()}{a}/{b} {me} {n} {city}", f"{city} {a}-{b},{n}", f"{a}-{b} {me} {n} {city}", f"{n} {a}-{b} {city}", f"{n} / {a} / {b} {city}", f"{me}{n} {ot}{a} {b} {city}", f"{ot} {a}-{b}, {me} {n}, {city}", f"{a}/{b} {me}{n} {city}"]
def bare(s): return re.sub(r"^(Avenida|Calle|Jirón|Rua|Pasaje|Boulevard|Bulevar|Calzada|Av\.) (de la |de los |de las |de el |del |de |da |do |dos |das )?", "", s)
def forms(st, s, h, city, land):
    k = short(st, s); m = re.match(r"^#?\s*(\d+\s?[A-Za-z]?(?:\s?[Bb]is)?)\s*-\s*(\d+)", h)
    if st in ("co", "gt") and m:
        a, b = m.groups(); return [f"{s} # {a}-{b}", f"{k} # {a}-{b}", f"{k.replace('.', '')} #{a}-{b} {city}", f"{s} No. {a} - {b}, {city}, {land}", plain(f"{s} {a} {b}").lower(), plain(f"{k.replace('.', '')} {a}-{b} apto 301").lower(), f"{k} Nº {a}-{b}, Oficina 402, {city}", plain(f"{s} numero {a}-{b} {city}").lower()]
    n = h if st != "br" or not h.isdigit() or int(h) < 1000 else f"{int(h):,}".replace(",", ".")
    base = [f"{s} {h}", f"{k} {h}", f"{s} N° {h}, {city}, {land}", plain(f"{s} {h} {city}").lower(), f"{k} #{h}, {city}", plain(f"{k} nro {h}").lower(), f"{h} {s}"]
    if len(bare(s)) > 5: base.append(plain(bare(s)).lower() + f" {h}")
    if st == "br": base += [f"{s}, {n}", f"{k}, {n} - Centro, {city} - XX", plain(f"{s} {h} apto 201 {city}").lower()]
    elif st == "mx": base += [f"{k} No. {h} Int. 4, {city}", plain(f"{s} numero {h}, {city}, cp 06000").lower()]
    else: base += [f"{k} {h}, piso 3 dpto B, {city}", plain(f"{s} {h}, {land}").lower()]
    return base
def corners(st, a, b, city, land):
    w = "com" if st == "br" else "con"; e = "e" if st == "br" else "y"
    return [f"{a} {e} {b}", f"{short(st, a)} {e} {short(st, b)}", f"{a} esquina {w} {b}, {city}", plain(f"{a} esq {b} {city}").lower(), f"{b} & {a}", f"{short(st, b)} {w} {short(st, a)}, {city}, {land}", plain(f"{bare(a)} {e} {bare(b)}").lower() if len(bare(a)) > 3 and len(bare(b)) > 3 else f"{a} / {b}"]
def ask(pack, la, lo, words, hide=False):
    o = []
    for i in range(0, len(words), 200): o += json.loads(subprocess.run([str(V), "found", str(pack), f"{la},{lo}", *words[i:i + 200]], capture_output=True, text=True, env={**os.environ, **({"VIARO_HIDE": "1"} if hide else {})}).stdout)
    return o
def run(name, n, show):
    st, la, lo, city, land, *f = P[name]; f = f[0] if f else name; pack = D / f"{f}.viaro"; raw = D / f"{f}.osm.pbf"
    if not pack.exists(): t = D / f"tmp-{name}"; t.mkdir(exist_ok=True); subprocess.run([str(V), "import", str(raw), str(pack), str(t), "6", "paths"], capture_output=True)
    env = {**os.environ, "VIARO_NEAR": f"{la},{lo}"}
    a = [l.split("\t")[1:] for l in subprocess.run([str(V), "survey", str(raw), str(n * 3)], capture_output=True, text=True, env=env).stdout.splitlines() if l.startswith("A\t")]
    a = [x for x in a if len(x) > 3 and re.match(r"^#?\s*[NSEO]*\d", x[3]) and not re.search(r"[;,]", x[3])][:n]; c = [l.split("\t") for l in subprocess.run([str(V), "corners", str(pack), f"{la},{lo}", str(n)], capture_output=True, text=True).stdout.splitlines()]
    out = [f"{name:12}"]; bad = []
    def judge(title, q, w, limit, hide=False):
        r = ask(pack, la, lo, q, hide); good = top = 0; ds = []; ms = max((x["ms"] for x in r), default=0)
        for i, x in enumerate(r):
            l = x["l"]; d = far(*w[i], l[0]["la"], l[0]["lo"]) if l else 9e9; t = min((far(*w[i], y["la"], y["lo"]) for y in l[:5]), default=9e9); good += d < limit; top += t < limit; ds.append(d)
            if d >= limit: bad.append((title, q[i], f"{l[0]['n']}, {l[0]['c']}" if l else "-", d, t))
        out.append(f"{title} {100 * good // max(1, len(q)):3}% (in 5: {100 * top // max(1, len(q)):3}%)" + (f" median {sorted(ds)[len(ds) // 2]:.0f} m" if hide and ds else "") + f" {ms:.0f} ms")
    q, w = [], []
    for x in a:
        for k in forms(st, x[2], x[3], x[5] if len(x) > 5 and x[5] else city, land): q.append(k); w.append((float(x[0]), float(x[1])))
    if st == "co":
        q2, w2 = [], []
        for x in a:
            for k in loose(x[2], x[3], city): q2.append(k); w2.append((float(x[0]), float(x[1])))
        judge("loose", q2, w2, 200)
    judge("addresses", q, w, 150); judge("hidden", q, w, 250, True); q, w = [], []
    for x in c:
        if len(x) == 4:
            for k in corners(st, x[2], x[3], city, land): q.append(k); w.append((float(x[0]), float(x[1])))
    judge("corners", q, w, 150); print(" | ".join(out), flush=True); random.Random(3).shuffle(bad); seen = defaultdict(int)
    for t, q, l, d, k in bad:
        if seen[t] < show: seen[t] += 1; print(f"   {t[:7]} {q!r} -> {l} {d / 1000:.1f} km, best {k / 1000:.1f}")
p = argparse.ArgumentParser(); p.add_argument("place", nargs="+"); p.add_argument("--n", type=int, default=40); p.add_argument("--show", type=int, default=0); o = p.parse_args()
for x in o.place:
    try: run(x, o.n, o.show)
    except Exception as e: print(x, "ERROR", repr(e)[:200], flush=True)
