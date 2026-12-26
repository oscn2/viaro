# Requirements

What Viaro must do. Taken from daily use of the previous app; no code is carried over.

## Must never happen
- R1 Crash on opening the app: cold start, warm start, start after a crash, start with damaged or missing data.
- R2 Crash or lost state when the phone is turned, or when the app comes back from the background.
- R3 Navigation stops because the screen was turned, locked, or another app was opened.

## Data
- D1 No server of our own, no account, no key needed.
- D2 Map data comes directly from public OpenStreetMap downloads and is processed on the phone.
- D3 After a region is processed everything works offline: map, search, routing, guidance.
- D4 Switzerland first; the design must work for every country, including routes across borders.

## Driving
- N1 Route ready -> navigation starts by itself after a short countdown; a touch cancels it.
- N2 Menus close and the map follows again after 15 s without a touch.
- N3 In tunnels and without GPS the position keeps moving along the route.
- N4 Exit distances count to the start of the exit lane, like the road signs.
- N5 Natural voice from recorded-style clips (de, en, es); system voice only for names and numbers.
- N6 Speed limit shown; tone when speeding (+3 km/h); every warning can be switched off.
- N7 Fuel, parking, rest area, food, charging along the route ahead; one tap adds a stop.
- N8 Traffic incidents and closures from public feeds; closures are routed around.
- N9 On the lock screen the map stays visible; a touch asks to unlock.
- N10 Warnings about fixed speed cameras: one switch, the same in every country, off at first, with a note that some countries forbid them.

## Search
- S1 Plain addresses work: street, number, town in any order.
- S2 Nearest first ("Bahnhof" lists the closest station; nearby Buchs before the far one).
- S3 Local names with any phone language (Genf, Geneva, Genève).
- S4 Bookmarks are in the results, first; "home"/"zuhause" finds home.

## Bookmarks
- B1 Import KML/KMZ/GPX into a new or existing list; export too.
- B2 Clearly visible on the map, adjustable size.
- B3 Bookmarks of the previous Viaro are taken over on update.
