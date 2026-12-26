# Viaro: concept

An Android navigation app for drivers. New code, no Organic Maps code, no server of our own.

## 1. The idea in one picture

    Geofabrik (raw OSM)      Copernicus (heights)     public traffic feeds
            |                        |                        |
            v                        v                        v
    +------------------- phone ----------------------------------------+
    |  Import service  ->  region file (map + roads + search)          |
    |                          |                                       |
    |        engine (C++): tiles | routing | search | guidance         |
    |                          |                                       |
    |        app (Kotlin, Compose)   +   MapLibre Native (GPU map)     |
    +------------------------------------------------------------------+

## 2. Where the data comes from

"Directly from OSM" has a practical limit. OpenStreetMap's own servers do not allow what an offline app needs:

| Source | Usable? | Why |
|---|---|---|
| OSM editing API | no | for editing only; "not for read-only purposes" |
| OSM tile servers | no | bulk or offline download is prohibited |
| planet.openstreetmap.org | no | only the whole world, 97 GB |
| **Geofabrik extracts** | **yes** | raw, unmodified OSM data per region, updated daily, free, no key |

Geofabrik asks for responsible use, so: resumable downloads, never the same file twice, updates only when the
user wants them, never whole continents. The address list is a setting, so a mirror can replace it.

Large countries are offered as Geofabrik's sub-regions (German states, French regions) so one import stays small.

## 3. Processing on the phone

One pass over the raw file writes one **region file** with three parts:
- **Map**: ready-made vector tiles, zoom 5 to 14 (closer zooms are drawn from 14).
- **Roads**: compact routing graph with turn restrictions, lanes, limits.
- **Search**: word index over places, streets, addresses, points of interest.

**Top rule: smooth in use beats fast to import.** Import may take its time in the background; anything that can
be calculated once is calculated there, so that drawing, search and routing only look things up.

An update works the same way: the new raw data is downloaded and processed in the background at low priority
(by default while charging and on Wi-Fi) and the finished file replaces the old map in one step. The old map is
fully usable until that moment, and an update never swaps the map during navigation.

Rules: memory use is bounded, independent of region size (large tables live in files, not in RAM). The import
runs as a foreground service. It writes to a temporary file that is renamed only when complete, so a kill,
crash or empty battery never leaves a damaged map; the old region stays usable until then.

## 4. The map

**MapLibre Native** (BSD licence, Vulkan with an OpenGL variant): 3D buildings, tilt, smooth rotation, styling by
a plain file. It asks for tiles through a function call inside the app; there is no local web server either.

3D terrain is being developed in MapLibre but not released yet. Until then: shaded relief computed on the phone from
Copernicus height data. When terrain is released it uses the same data.

Writing our own renderer was considered and rejected: text placement and GPU driver bugs cost years.

## 5. Routing and guidance

Own engine, because existing ones expect the road data to be prepared on a PC.
- Step one: direct search on the graph with turn costs and restrictions; enough for a country the size of Switzerland.
- Step two: divide the graph into cells with precomputed shortcuts. That makes long routes fast, joins regions at the
  border, and lets a closure change only its own cell.
- Every change is checked against OSRM and Valhalla on random trips.

Guidance (position on route, tunnel mode, announcements) is a pure state machine: GPS in, instructions out. It can be
replayed from recorded or simulated drives on the PC.

## 6. Stability by design

The previous app crashed on opening and on turning the phone. So:
1. One activity. Navigation lives in a foreground service, not in the screen. Turning the phone redraws, nothing more.
2. The engine never keeps screen state and never calls into the screen; the app asks, the engine answers.
3. Damaged region files are detected on opening and reported, never crashed on.
4. After two failed starts in a row the app opens in safe mode (OpenGL, no region loaded) instead of looping.
5. Crash reports are saved on the phone and can be shared by the user; nothing is sent by itself.
6. Every step below must pass: 50 cold starts, 50 rotations, kill during import, on the emulator, then on the phone.
7. Engine tests run with memory and thread checkers.

## 7. Steps

| # | Result | Proof |
|---|---|---|
| 1 | **done** Import engine: raw Switzerland -> map tiles | 27 s with 4 threads and a 700 MB memory limit; 381 MB file |
| 2 | **done** App shows the map, 3D buildings, imports on the device | 50 starts, 50 turns, killed import, damaged file: passed in the emulator; phone open |
| 3 | **partly** GPS, update button, update by itself over Wi-Fi; region list open | emulator |
| 4 | **done** Search: addresses, places, categories, local names, typos, own places | under 10 ms per search on a PC |
| 5 | **done** Routing with precomputed shortcuts | same cost as plain search on 80 routes; time within 2 % of OSRM and Valhalla (median) |
| 6 | **done** Guidance, lanes, signs, voice, tunnels, auto-start | 200 simulated drives, none off route; screen off, turned, process killed: trip goes on (emulator) |
| 7 | **partly** Own places with import and export, places on the way, speed tone; traffic open | emulator |
| 8 | Relief, borders (done), large countries (done) | cross-border routes |
| 9 | Public release replaces the old Viaro | update over the old version keeps bookmarks |

The app is worth driving with from step 6. Until step 9 it installs next to the old one under its own id.
