# Viaro

Android navigation for drivers. Offline, no account, no server: the phone downloads raw OpenStreetMap data and
prepares map, search and routing itself.

**Status: test versions.** This is a complete rewrite. Working for Switzerland: map, search, routing, spoken navigation with
lanes and signs, places on the way, own places. Not yet: other countries, routes across borders, traffic. Test versions are
marked "pre-release" under [Releases](https://github.com/oscn2/viaro/releases) and install next to the previous app.
The previous Viaro (2026.12.15-5) is based on Organic Maps; its source code is in
[viaro-legacy](https://github.com/oscn2/viaro-legacy).

Plan and design: [docs/CONCEPT.md](docs/CONCEPT.md) and
[docs/REQUIREMENTS.md](docs/REQUIREMENTS.md).

- `engine/` C++20 engine without Android code. Build: `cmake -S engine -B engine/build -G Ninja && ninja -C engine/build`,
  test: `engine/build/viaro_test some-small.osm.pbf /tmp/dir`
- `android/` the app (Kotlin, Compose, MapLibre Native). Build: `cd android && ./gradlew assembleRelease`
- `tools/` map style generator, emulator helpers, stress test, simulated drives (`drive.py`), route comparison (`route_check.py`)

Map data © OpenStreetMap contributors (ODbL), extracts by Geofabrik. Map drawing: MapLibre Native (BSD-2-Clause).
Fonts: Noto Sans (OFL).
Voices are generated, not recorded: German with Chatterbox (MIT) from the Thorsten-Voice reference (CC0), English and Spanish with Kokoro (Apache-2.0)
and Chatterbox. Symbols: Material Icons (Apache-2.0). Licence of this code: Apache-2.0. Written with the help of an AI coding assistant (Claude by Anthropic).
