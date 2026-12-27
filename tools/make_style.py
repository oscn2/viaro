#!/usr/bin/env python3
"""Writes the map style. Colours are @tokens; the app fills in the day or night palette (MapStyle.kt)."""
import json, pathlib
def zoom(*stops, base=1.4): return ["interpolate", ["exponential", base], ["zoom"], *stops]
def cls(*pairs): return ["match", ["get", "class"], *pairs]
def eq(k, v): return ["==", ["get", k], v]
def isin(*v): return ["in", ["get", "class"], ["literal", list(v)]]
L = []
def add(id, type, layer=None, paint=None, layout=None, filter=None, minzoom=None, maxzoom=None, source="map"):
    d = {"id": id, "type": type}
    if layer: d |= {"source": source, "source-layer": layer}
    if minzoom is not None: d["minzoom"] = minzoom
    if maxzoom is not None: d["maxzoom"] = maxzoom
    if filter: d["filter"] = filter
    if layout: d["layout"] = layout
    if paint: d["paint"] = paint
    L.append(d)
R, M, I = ["Noto Sans Regular"], ["Noto Sans Medium"], ["Noto Sans Italic"]

add("background", "background", paint={"background-color": "@land"})
# Below: the built-in world map. Regions draw their own land and sea near the shore over it.
add("world_ocean", "fill", "ocean", {"fill-color": "@water"}, source="world")
add("land", "fill", "land", {"fill-color": "@land", "fill-antialias": False}, filter=isin("shore", "open"))
add("ocean", "fill", "ocean", {"fill-color": "@water"})
add("island", "fill", "land", {"fill-color": "@land"}, filter=isin("shore_island"))
add("world_ice", "fill", "landcover", {"fill-color": "@ice"}, source="world")
add("world_urban", "fill", "landuse", {"fill-color": "@residential"}, source="world")
add("world_water", "fill", "water", {"fill-color": "@water"}, source="world")
add("world_river", "line", "waterway", {"line-color": "@water", "line-width": zoom(3, .5, 8, 1.6, 14, 4)}, {"line-join": "round"}, source="world")
add("world_road", "line", "road", {"line-color": cls("motorway", "@motorway", "@primary_case"), "line-width": zoom(4, .4, 7, 1.2, 14, 5)}, {"line-join": "round", "line-cap": "round"}, source="world")
add("world_boundary", "line", "boundary", {"line-color": "@boundary", "line-width": zoom(2, ["match", ["get", "level"], 2, .8, .3], 8, ["match", ["get", "level"], 2, 2, .8])}, {"line-join": "round"}, source="world")
add("landuse", "fill", "landuse", {"fill-color": cls("residential", "@residential", "commercial", "@commercial", "industrial", "@industrial", "park", "@park", "pitch", "@pitch", "school", "@school", "hospital", "@hospital", "parking", "@parking", "@residential")})
add("landcover", "fill", "landcover", {"fill-color": cls("wood", "@wood", "grass", "@grass", "farm", "@farm", "ice", "@ice", "rock", "@rock", "sand", "@sand", "wetland", "@wetland", "scrub", "@scrub", "@grass"), "fill-antialias": False})
L.append({"id": "relief", "type": "hillshade", "source": "relief", "minzoom": 6, "maxzoom": 18, "layout": {"visibility": "@relief_shown"}, "paint": {"hillshade-shadow-color": "@shade", "hillshade-highlight-color": "@light", "hillshade-accent-color": "@slope",
    "hillshade-illumination-anchor": "map", "hillshade-illumination-direction": 315, "hillshade-exaggeration": ["interpolate", ["linear"], ["zoom"], 6, .18, 9, .27, 11, .38, 14, .3, 17, .12, 18, 0]}})
add("water", "fill", "water", {"fill-color": "@water"})
add("waterway", "line", "waterway", {"line-color": "@water", "line-width": zoom(8, ["match", ["get", "class"], "river", 0.6, 0.2], 14, ["match", ["get", "class"], "river", 4, "canal", 3, 1.2], 18, ["match", ["get", "class"], "river", 20, "canal", 12, 5])}, {"line-cap": "round"}, ["!", ["has", "tunnel"]])
add("aeroway", "line", "aeroway", {"line-color": "@aeroway", "line-width": zoom(10, ["match", ["get", "class"], "runway", 1.5, 0.3], 15, ["match", ["get", "class"], "runway", 25, 6])}, filter=isin("runway", "taxiway"))

ORDER = ["motorway", "trunk", "primary", "secondary", "tertiary", "minor", "service", "track", "pedestrian"]
W = {5: [1, .7, .5, .3, .2, .2, .2, .2, .2], 9: [2.6, 2, 1.5, .9, .6, .3, .2, .2, .2], 12: [4.5, 3.8, 3.2, 2.6, 2, 1, .5, .4, .5],
     14: [7, 6, 5.5, 5, 4.2, 2.8, 1.5, 1.1, 2.4], 16: [14, 13, 12, 11, 10, 7.5, 4, 2.5, 6], 19: [60, 56, 52, 48, 44, 38, 20, 9, 28]}
def width(extra=0.0, ramp=0.62):
    out = []
    for z, ws in W.items():
        w = cls(*[x for k, v in zip(ORDER, ws) for x in (k, round(v + extra * (0 if z < 9 else 1 if z < 14 else 1.6), 2))], 1)
        out += [z, ["case", ["has", "ramp"], ["*", ramp, w], w]]
    return zoom(*out)
fill = cls("motorway", "@motorway", "trunk", "@trunk", "primary", "@primary", "secondary", "@secondary", "track", "@track", "pedestrian", "@pedestrian", "@minor")
case = cls("motorway", "@motorway_case", "trunk", "@trunk_case", "primary", "@primary_case", "secondary", "@secondary_case", "@minor_case")
sort = {"line-sort-key": ["-", 0, ["match", ["get", "class"], *[x for i, k in enumerate(ORDER) for x in (k, i)], 9]]}
road = ["!", isin("path")]
SMALL = {"line-cap": "round", "line-join": "round"}
for part, flt in (("tunnel", ["has", "tunnel"]), ("road", ["all", ["!", ["has", "tunnel"]], ["!", ["has", "bridge"]]]), ("bridge", ["all", ["has", "bridge"], ["!", ["has", "tunnel"]]])):
    cap = {"line-cap": "butt" if part != "road" else "round", "line-join": "round"}
    if part == "road":
        add("path", "line", "road", {"line-color": "@path", "line-width": zoom(14, .6, 16, 1.2, 19, 4), "line-opacity": .7, "line-dasharray": [2, 1.4]}, {"line-join": "round"}, ["all", isin("path"), ["!", ["has", "tunnel"]]], minzoom=14.5)
    p = {"line-color": case, "line-width": width(1.0), "line-opacity": ["interpolate", ["linear"], ["zoom"], 8, 0, 10, 1]}
    if part == "tunnel": p["line-dasharray"] = [1.2, .8]
    add(part + "_case", "line", "road", p, cap | sort, ["all", flt, road])
    p = {"line-color": fill, "line-width": width()}
    if part == "tunnel": p["line-opacity"] = .45
    add(part, "line", "road", p, cap | sort, ["all", flt, road])
    if part != "tunnel":
        rl = flt
        add(part + "_rail", "line", "rail", {"line-color": "@rail", "line-opacity": cls("rail", 1, .55), "line-width": zoom(9, .6, 14, cls("rail", 1.3, .9), 18, cls("rail", 4.5, 3))}, filter=["all", rl, isin("rail", "tram", "light_rail", "subway", "funicular", "monorail")])
        add(part + "_rail_ties", "line", "rail", {"line-color": "@rail", "line-width": zoom(13, 3, 18, 13), "line-dasharray": [.15, 1.6]}, filter=["all", rl, isin("rail")], minzoom=14)
add("aerial", "line", "rail", {"line-color": "@rail", "line-width": zoom(9, .5, 14, 1.1), "line-opacity": cls("ferry", .45, .8), "line-dasharray": [6, 3]}, filter=isin("aerialway", "ferry"), minzoom=10)
add("boundary", "line", "boundary", {"line-color": "@boundary", "line-width": zoom(5, ["match", ["get", "level"], 2, 1.4, .5], 12, ["match", ["get", "level"], 2, 3.5, 1.6]), "line-dasharray": [4, 2]}, {"line-join": "round"})
add("building_flat", "fill", "building", {"fill-color": "@building", "fill-outline-color": "@building_line"}, minzoom=13)  # the app switches between the two: the second one, in 3D, only while the map is tilted
add("building", "fill-extrusion", "building", {"fill-extrusion-color": "@building", "fill-extrusion-height": ["interpolate", ["linear"], ["zoom"], 15, 0, 15.6, ["coalesce", ["get", "h"], 6]], "fill-extrusion-base": ["interpolate", ["linear"], ["zoom"], 15, 0, 15.6, ["coalesce", ["get", "mh"], 0]], "fill-extrusion-opacity": 1}, {"visibility": "none"}, minzoom=15)

halo = {"text-halo-color": "@halo", "text-halo-width": 1.6}
add("waterway_name", "symbol", "waterway", {"text-color": "@water_text"} | halo, {"symbol-placement": "line", "text-field": ["get", "name"], "text-font": I, "text-size": 12, "symbol-spacing": 400}, minzoom=12)
add("water_name", "symbol", "water", {"text-color": "@water_text"} | halo, {"text-field": ["get", "name"], "text-font": I, "text-size": zoom(9, 11, 14, 15), "text-max-width": 6}, ["has", "name"], minzoom=10)
add("housenumber", "symbol", "housenumber", {"text-color": "@number"} | halo, {"text-field": ["get", "nr"], "text-font": R, "text-size": 11.5, "text-padding": 3}, minzoom=16.5)
add("road_name", "symbol", "road", {"text-color": "@text"} | halo, {"symbol-placement": "line", "text-field": ["get", "name"], "text-font": R, "text-size": zoom(12, 10.5, 16, 14, 19, 17), "symbol-spacing": 350, "text-padding": 4, "text-max-angle": 32}, ["has", "name"], minzoom=13)
add("road_ref", "symbol", "road", {"text-color": "@ref_text", "text-halo-color": cls("motorway", "@motorway_case", "trunk", "@trunk_case", "@ref_halo"), "text-halo-width": 2.6}, {"symbol-placement": "line", "text-field": ["get", "ref"], "text-font": M, "text-size": 11, "symbol-spacing": 500, "text-rotation-alignment": "viewport", "text-pitch-alignment": "viewport", "text-padding": 12}, ["all", ["has", "ref"], ["!", ["has", "ramp"]], isin("motorway", "trunk", "primary")], minzoom=9)
poi_color = cls("fuel", "@poi_drive", "charging", "@poi_drive", "parking", "@poi_drive", "services", "@poi_drive", "rest_area", "@poi_drive", "station", "@poi_transit", "tram", "@poi_transit", "bus", "@poi_transit", "ferry", "@poi_transit", "airport", "@poi_transit", "hospital", "@poi_health", "pharmacy", "@poi_health", "doctor", "@poi_health", "restaurant", "@poi_food", "fast_food", "@poi_food", "cafe", "@poi_food", "bar", "@poi_food", "bakery", "@poi_food", "supermarket", "@poi_shop", "shop", "@poi_shop", "@poi_other")
icon = ["coalesce", ["image", ["concat", "p_", ["get", "class"]]], ["image", "p_place"]]
for name, lo, rng in (("poi_minor", 17, ["all", [">", ["get", "rank"], 19], ["<=", ["get", "rank"], 48]]), ("poi_mid", 15, ["any", isin("charging"), ["all", [">", ["get", "rank"], 9], ["<=", ["get", "rank"], 19]]]), ("poi_major", 11, ["all", ["!", isin("charging")], ["<=", ["get", "rank"], 9]])):
    add(name, "symbol", "poi", {"text-color": poi_color} | halo, {"icon-image": icon, "icon-size": zoom(11, .72, 15, .85, 18, 1.1), "text-field": ["coalesce", ["get", "name"], ""], "text-anchor": "top", "text-offset": [0, .95], "text-optional": True, "text-font": M, "text-size": 11.5, "text-max-width": 8, "text-padding": 5, "icon-padding": 3, "symbol-sort-key": ["get", "rank"]}, rng, minzoom=lo)
add("peak", "symbol", "peak", {"text-color": "@peak", "icon-color": "@peak"} | halo, {"icon-image": "triangle", "text-anchor": "top", "text-offset": [0, .55], "text-field": ["concat", ["get", "name"], ["case", ["has", "ele"], ["concat", "\n", ["to-string", ["get", "ele"]], " m"], ""]], "text-font": R, "text-size": 11, "symbol-sort-key": ["-", 0, ["coalesce", ["get", "ele"], 0]], "text-padding": 10}, minzoom=10)
sortpop = {"symbol-sort-key": ["-", 0, ["get", "pop"]]}
add("place_small", "symbol", "place", {"text-color": "@text_soft"} | halo, {"text-field": ["get", "name"], "text-font": R, "text-size": zoom(11, 11, 15, 15), "text-max-width": 7} | sortpop, isin("hamlet", "quarter", "neighbourhood", "isolated_dwelling", "suburb", "locality"), minzoom=11, maxzoom=17)
add("world_place", "symbol", "place", {"text-color": "@text"} | halo, {"text-field": ["coalesce", ["get", "@wname"], ["get", "name"]], "text-font": M, "text-max-width": 8, "text-size": zoom(3, 10, 7, cls("city", 14, 11.5), 12, 18), "text-padding": 6} | sortpop, isin("city", "town"), minzoom=3, source="world")
add("place", "symbol", "place", {"text-color": "@text"} | halo, {"text-field": ["get", "name"], "text-font": M, "text-max-width": 8, "text-size": zoom(5, cls("city", 13, 10), 10, cls("city", 20, "town", 15, 11.5), 14, cls("city", 26, "town", 21, 17)), "text-padding": 4} | sortpop, isin("city", "town", "village"), maxzoom=16)
add("world_country", "symbol", "place", {"text-color": "@text_soft"} | halo, {"text-field": ["coalesce", ["get", "@wname"], ["get", "name"]], "text-font": M, "text-max-width": 7, "text-size": zoom(2, 11, 6, 17), "text-transform": "uppercase", "text-letter-spacing": .06} | sortpop, isin("country"), maxzoom=7, source="world")

style = {"version": 8, "name": "Viaro", "glyphs": "https://map.viaro.invalid/font/{fontstack}/{range}.pbf",
  "light": {"anchor": "map", "intensity": .25, "position": [1.3, 210, 35]},
  "sources": {"relief": {"type": "raster-dem", "encoding": "terrarium", "volatile": True, "tileSize": 512, "minzoom": 6, "maxzoom": 11, "tiles": ["https://map.viaro.invalid/relief/@relief/{z}/{x}/{y}"], "attribution": "<a href=\"https://mapterhorn.com/attribution\">© Mapterhorn</a>"}, "world": {"type": "vector", "volatile": True, "tiles": ["https://map.viaro.invalid/world/@stamp/{z}/{x}/{y}"], "minzoom": 0, "maxzoom": 7, "attribution": "Natural Earth"}, "map": {"type": "vector", "volatile": True, "tiles": ["https://map.viaro.invalid/tile/@stamp/{z}/{x}/{y}"], "minzoom": 5, "maxzoom": 14, "attribution": "<a href=\"https://www.openstreetmap.org/copyright\">© OpenStreetMap contributors</a>"}}, "layers": L}
out = pathlib.Path(__file__).resolve().parent.parent / "android/app/src/main/assets/style.json"
out.write_text(json.dumps(style, ensure_ascii=False, separators=(",", ":")))
import re; print(sorted(set(re.findall(r"@[a-z_]+", out.read_text()))))
