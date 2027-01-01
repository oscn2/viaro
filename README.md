# Viaro

Android navigation for drivers. Offline, no account, no server: the phone downloads raw OpenStreetMap data and
prepares map, search and routing itself.

**Status: in active development.** This is a complete rewrite. Any region of the world can be loaded; most tested in Switzerland. Working: map, search, routing, spoken navigation with
lanes and signs, places on the way, own places, traffic messages without a key (Switzerland: roadworks and closures, Germany: motorways, France, Spain, the Netherlands, Flanders, London; sudden jams in Switzerland with your own free key), routes for bicycle and on foot with climbing, trains and buses (online: transport.opendata.ch, Transport for London, Transitous), flags for places to look at later (with the way driven, playable; can be sent as a note to OpenStreetMap), mountains by light and shadow, a log of driven trips on the phone (switch, off at first), warnings about fixed speed cameras (switch, off at first). A simple world map is built in. Routes run through all loaded regions, also across borders. If maps are missing for a route, the app offers exactly those.
Only there, and only when you ask for it, it uses public OpenStreetMap services: nominatim.openstreetmap.org for the search outside your maps, routing.openstreetmap.de (or router.project-osrm.org) to learn which maps lie on the way.

Install: [latest release](https://github.com/oscn2/viaro/releases/latest) (64-bit ARM phones, Android 8 or newer), or
[add it to Obtainium](https://apps.obtainium.imranr.dev/redirect?r=obtainium://add/https://github.com/oscn2/viaro) once to get all updates.
It replaces the previous app and takes its saved places over.

The previous Viaro (2026.12.15-5) is based on Organic Maps; its source code is in
[viaro-legacy](https://github.com/oscn2/viaro-legacy).

Plan and design: [docs/CONCEPT.md](docs/CONCEPT.md) and
[docs/REQUIREMENTS.md](docs/REQUIREMENTS.md).

- `engine/` C++20 engine without Android code. Build: `cmake -S engine -B engine/build -G Ninja && ninja -C engine/build`,
  test: `engine/build/viaro_test some-small.osm.pbf /tmp/dir`
- `android/` the app (Kotlin, Compose, MapLibre Native). Build: `cd android && ./gradlew assembleRelease`
- `tools/` map style generator, emulator helpers, stress test, simulated drives (`drive.py`), world map (`make_world.py`), all signs on one page (`show_icons.py`), route comparison (`route_check.py`),
  stand-in for the traffic service (`fake_traffic.py`)
- `voice/` everything a person has to speak for a complete voice (`make_script.py` writes the list and a recording page)

Map data © OpenStreetMap contributors (ODbL), extracts by Geofabrik. World map: Natural Earth (public domain). Map drawing: MapLibre Native (BSD-2-Clause).
Fonts: Noto Sans (OFL).
Traffic: Data source: Federal Roads Office (FEDRO) Traffic Data Platform (TDP), via opentransportdata.swiss. The key and the messages stay on the phone. Without a key: truckinfo.ch (FEDRO), Autobahn GmbH, Bison Futé, DGT, NDW, Verkeerscentrum. London: Powered by TfL Open Data (contains OS data © Crown copyright and database rights).

British postcodes that are not in the map: postcodes.io (contains OS, Royal Mail and National Statistics data © Crown copyright and database rights); only the postcode is sent.
Contacts and photos on the map are off by default; when switched on, they are read on the phone only and never sent anywhere.
Heights: © [Mapterhorn](https://mapterhorn.com/attribution) and its sources, among them swisstopo and Copernicus GLO-30.
Voices are generated, not recorded: German with Chatterbox (MIT) from the Thorsten-Voice reference (CC0), English and Spanish with Kokoro (Apache-2.0)
and Chatterbox. All signs in the app are own drawings. Licence of this code: Apache-2.0. Written with the help of an AI coding assistant (Claude by Anthropic).
