# Viaro

Android navigation for drivers. Offline, no account, no server: the phone downloads raw OpenStreetMap data and
prepares map, search and routing itself.

**Status: in development.** This is a complete rewrite. The map of Switzerland works; search, routing and navigation do
not exist yet. The app to drive with today is the previous Viaro (2026.12.15-5, see
[Releases](https://github.com/oscn2/viaro/releases)); it is based on Organic Maps and its source code is in
[viaro-legacy](https://github.com/oscn2/viaro-legacy).

Plan and design: [docs/CONCEPT.md](docs/CONCEPT.md) and
[docs/REQUIREMENTS.md](docs/REQUIREMENTS.md).

- `engine/` C++20 engine without Android code. Build: `cmake -S engine -B engine/build -G Ninja && ninja -C engine/build`,
  test: `engine/build/viaro_test some-small.osm.pbf /tmp/dir`
- `android/` the app (Kotlin, Compose, MapLibre Native). Build: `cd android && ./gradlew assembleRelease`
- `tools/` map style generator, emulator helpers, stress test

Map data © OpenStreetMap contributors (ODbL), extracts by Geofabrik. Map drawing: MapLibre Native (BSD-2-Clause).
Fonts: Noto Sans (OFL). Licence of this code: Apache-2.0. Written with the help of an AI coding assistant (Claude by Anthropic).
