# Viaro

Android navigation for drivers. Offline, no account, no server: the phone downloads raw OpenStreetMap data and
prepares map, search and routing itself.

**Status: test versions.** This is a complete rewrite. Working for Switzerland: map, search, routing, spoken navigation with
lanes and signs, places on the way, own places. Not yet: other countries, routes across borders, traffic. Test versions are
marked "pre-release" under [Releases](https://github.com/oscn2/viaro/releases) and install next to the previous app.
To get them through Obtainium, open [this link](https://apps.obtainium.imranr.dev/redirect?r=obtainium%3A%2F%2Fapp%2F%257B%2522id%2522%253A%2522app.viaro.next%2522%252C%2522url%2522%253A%2522https%253A%252F%252Fgithub.com%252Foscn2%252Fviaro%2522%252C%2522author%2522%253A%2522oscn2%2522%252C%2522name%2522%253A%2522Viaro%25202%2520%2528test%2529%2522%252C%2522additionalSettings%2522%253A%2522%257B%255C%2522includePrereleases%255C%2522%253Atrue%252C%255C%2522fallbackToOlderReleases%255C%2522%253Atrue%252C%255C%2522filterReleaseTitlesByRegEx%255C%2522%253A%255C%2522test%2520version%255C%2522%252C%255C%2522sortMethodChoice%255C%2522%253A%255C%2522date%255C%2522%257D%2522%257D) on the phone; it adds a separate entry.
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
