# Viaro

Offline navigation for Android: car, bicycle, on foot, trains and buses. Free and open source, without account, ads or analytics.

Viaro loads raw OpenStreetMap data and makes map, search and routing out of it on the phone. Any region of the world can be loaded.

| Map | Driving, with lanes | Bicycle | Route and climbing |
|---|---|---|---|
| ![Map with mountains](docs/pictures/map.jpg) | ![Driving on a motorway with lanes, limit and speed](docs/pictures/drive.jpg) | ![Guidance by bicycle](docs/pictures/bicycle.jpg) | ![Route by bicycle with climbing](docs/pictures/route.jpg) |
| **Search** | **Trains and buses** | **Flag a mistake in the map** | **Dark** |
| ![Search](docs/pictures/search.jpg) | ![Connections](docs/pictures/trains.jpg) | ![Flag](docs/pictures/flag.jpg) | ![Driving in the dark](docs/pictures/dark.jpg) |

## Install

- [Latest release](https://github.com/oscn2/viaro/releases/latest), for Android 8 or newer on 64-bit ARM phones
- or [add it to Obtainium](https://apps.obtainium.imranr.dev/redirect?r=obtainium://add/https://github.com/oscn2/viaro) to get updates

Then load your region in the app. Viaro is in active development and most tested in Switzerland.

## Features

**Navigation**
- Spoken guidance with lanes, signs, exit numbers and speed limits
- Precise words where a plain "turn left" could be misunderstood: "Take the second street on the left", "Turn right onto the cycle path"
- Several routes to choose from, stops on the way, avoiding motorways and tolls
- Small window above other apps, light and dark by itself
- Remembers where you parked; shares your arrival time
- Warnings about fixed speed cameras (off by default)

**Bicycle and on foot**
- Own routes on paths and cycle ways, with climbing
- Follow a GPX file
- Round trips of the length you choose

**Trains and buses** (online)
- Connections with platforms, departure boards, and a hint when to get off

**Traffic** (online)
- Roadworks, closures and incidents in Switzerland, Germany (motorways), France, Spain, the Netherlands, Flanders and London
- Sudden jams in Switzerland with your own free key

**Map**
- Works offline, also across borders; if a map is missing for a route, the app offers exactly that one
- Updates load only what changed, which relieves the servers
- Mountains by light and shadow, a simple world map built in

**Your places and trips**
- Own places in topics, with import and export
- Log of your trips as GPX (off by default)
- Backup of everything personal in one file

**Improving OpenStreetMap**
- Flag a place with one touch on the road and look at it later, with the way you drove
- Send it as a note, or correct a speed limit with your own OSM account

## Privacy

Maps, search and routing work on the phone. Trips, flags and places stay there. Contacts and photos can be shown on the map (off by default) and never leave the phone; a contact only changes when you edit it.

The app goes online for map downloads, traffic messages, and when you ask for something the phone does not have:

| For | Service |
|---|---|
| Map data | [Geofabrik](https://download.geofabrik.de) |
| Heights | [Mapterhorn](https://mapterhorn.com) |
| Search outside your maps | nominatim.openstreetmap.org |
| British postcodes | postcodes.io |
| Which maps a route needs | routing.openstreetmap.de, router.project-osrm.org |
| Trains and buses | transport.opendata.ch, Transport for London, [Transitous](https://transitous.org) |
| Notes and corrections | openstreetmap.org |

The services for search, routes and connections are listed in [services.json](services.json), which the app reads once a day.

## Build

- `engine/`: C++20 engine without Android code. `cmake -S engine -B engine/build -G Ninja && ninja -C engine/build`, test with `engine/build/viaro_test some-small.osm.pbf /tmp/dir`
- `android/`: the app (Kotlin, Compose, MapLibre Native). `cd android && ./gradlew assembleRelease`
- `tools/`: map style, emulator helpers, simulated drives, stress test
- `voice/`: everything a person has to speak for a complete voice

Design: [docs/CONCEPT.md](docs/CONCEPT.md), [docs/REQUIREMENTS.md](docs/REQUIREMENTS.md).
The earlier Viaro, based on Organic Maps, is in [viaro-legacy](https://github.com/oscn2/viaro-legacy).

## Contact

Open an issue or write to oscn2@proton.me. Something wrong on the map? [Fix the map](https://www.openstreetmap.org/fixthemap).

## Credits and licence

Code: Apache-2.0. Written with the help of an AI coding assistant (Claude by Anthropic).

- Map data © OpenStreetMap contributors (ODbL), extracts by Geofabrik. World map: Natural Earth (public domain). You can [support OpenStreetMap](https://supporting.openstreetmap.org/donate/).
- Heights: © [Mapterhorn](https://mapterhorn.com/attribution) and its sources, among them swisstopo and Copernicus GLO-30
- Traffic: Data source: Federal Roads Office (FEDRO) Traffic Data Platform (TDP), via opentransportdata.swiss; truckinfo.ch (FEDRO), Autobahn GmbH, Bison Futé, DGT, NDW, Verkeerscentrum
- London: Powered by TfL Open Data (contains OS data © Crown copyright and database rights)
- Postcodes: postcodes.io (contains OS, Royal Mail and National Statistics data © Crown copyright and database rights)
- Map drawing: MapLibre Native (BSD-2-Clause). Fonts: Noto Sans (OFL)
- Voices are generated: German with Chatterbox (MIT) from the Thorsten-Voice reference (CC0), English and Spanish with Kokoro (Apache-2.0) and Chatterbox
