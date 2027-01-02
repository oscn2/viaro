# Viaro

Navigation for Android: car, bicycle, on foot. Offline, no account, no own server: the phone downloads raw OpenStreetMap
data (free extracts from [Geofabrik](https://download.geofabrik.de)) and prepares map, search and routing itself. Updates only load what changed: about 13 MB instead of 550 MB for two weeks of Switzerland.

| Map | Driving, with lanes | Bicycle | Route and climbing |
|---|---|---|---|
| ![Map with mountains](docs/pictures/map.jpg) | ![Driving on a motorway with lanes, limit and speed](docs/pictures/drive.jpg) | ![Guidance by bicycle](docs/pictures/bicycle.jpg) | ![Route by bicycle with climbing](docs/pictures/route.jpg) |
| **Search** | **Trains and buses** | **Flag a mistake in the map** | **Dark** |
| ![Search](docs/pictures/search.jpg) | ![Connections](docs/pictures/trains.jpg) | ![Flag](docs/pictures/flag.jpg) | ![Driving in the dark](docs/pictures/dark.jpg) |

## Why another navigation app?

What is different in Viaro:

- **Nobody between you and the OSM data.** Most offline apps load map files that the makers of the app prepare and host. Viaro
  makes its maps on the phone, from the public raw data. If this project stops, the app can still load fresh maps.
- **Words that fit one way only.** "Take the second street on the left", "Turn right onto the cycle path", "Take the cycle path
  between the two main roads": only where a plain "turn left" could be misunderstood. Made for riding with the phone in the pocket.
- **Flag now, look later.** One touch on the road keeps the place, and the way before and after it to play again at home. Then
  send it as a note to OpenStreetMap, or correct a speed limit yourself with your own OSM account.
- **Traffic messages without an account or key**: roadworks, closures and incidents in Switzerland, Germany (motorways), France,
  Spain, the Netherlands, Flanders and London.
- **One app for car, bicycle, walking, trains and buses**, free and open source, without ads and analytics.

What others do better today:

- Android Auto, and live speeds on every road: Viaro does not have them.
- OsmAnd has far more functions and settings; Organic Maps and CoMaps have been tested by many more people and need less time
  and memory for a new map, because their files are already prepared.

## Status

**Status: in active development.** This is a complete rewrite. Any region of the world can be loaded; most tested in Switzerland. Working: map, search, routing, spoken navigation with
lanes and signs, places on the way, own places, traffic messages without a key (Switzerland: roadworks and closures, Germany: motorways, France, Spain, the Netherlands, Flanders, London; sudden jams in Switzerland with your own free key), routes for bicycle and on foot with climbing, trains and buses (online: transport.opendata.ch, Transport for London, Transitous), flags for places to look at later (with the way driven, playable; can be sent as a note to OpenStreetMap), mountains by light and shadow, a log of driven trips on the phone (switch, off at first), warnings about fixed speed cameras (switch, off at first). A simple world map is built in. Routes run through all loaded regions, also across borders. If maps are missing for a route, the app offers exactly those.
Only there, and only when you ask for it, it uses public OpenStreetMap services: nominatim.openstreetmap.org for the search outside your maps, routing.openstreetmap.de (or router.project-osrm.org) to learn which maps lie on the way.

These services belong to others and run on donations. Viaro asks only when the user touches a button (trains: also while a chosen connection is shown or under way), names itself and this page in every request, and never searches while typing.
[services.json](services.json) says which services are asked; every app reads it once a day. So a service can be changed or switched off without a new version. Do you run one of them and something should be different? Write to oscn2@proton.me or open an issue.
Something wrong on the map? [Fix the map](https://www.openstreetmap.org/fixthemap): it is made by people like you.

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

Map data © OpenStreetMap contributors (ODbL), extracts by Geofabrik. Thank you to both. Geofabrik takes no donations for its downloads and asks to [support OpenStreetMap](https://supporting.openstreetmap.org/donate/) instead. World map: Natural Earth (public domain). Map drawing: MapLibre Native (BSD-2-Clause).
Fonts: Noto Sans (OFL).
Traffic: Data source: Federal Roads Office (FEDRO) Traffic Data Platform (TDP), via opentransportdata.swiss. The key and the messages stay on the phone. Without a key: truckinfo.ch (FEDRO), Autobahn GmbH, Bison Futé, DGT, NDW, Verkeerscentrum. London: Powered by TfL Open Data (contains OS data © Crown copyright and database rights).

British postcodes that are not in the map: postcodes.io (contains OS, Royal Mail and National Statistics data © Crown copyright and database rights); only the postcode is sent.
Contacts and photos on the map are off by default; when switched on, they are read on the phone only and never sent anywhere.
Heights: © [Mapterhorn](https://mapterhorn.com/attribution) and its sources, among them swisstopo and Copernicus GLO-30.
Voices are generated, not recorded: German with Chatterbox (MIT) from the Thorsten-Voice reference (CC0), English and Spanish with Kokoro (Apache-2.0)
and Chatterbox. All signs in the app are own drawings. Licence of this code: Apache-2.0. Written with the help of an AI coding assistant (Claude by Anthropic).
