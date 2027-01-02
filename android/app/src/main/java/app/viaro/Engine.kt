package app.viaro

import java.io.IOException

/** The C++ engine. Every call is thread-safe and reports problems as [IOException]. */
object Engine {
    init { System.loadLibrary("viaro_jni") }
    @Throws(IOException::class) external fun open(path: String): Long
    external fun close(handle: Long)
    /** The tile of all [regions] together; with [world] the one of the world map, without what the regions show themselves. */
    @Throws(IOException::class) external fun tile(world: Long, regions: LongArray, z: Int, x: Int, y: Int): ByteArray?
    external fun covers(handle: Long, lat: Double, lon: Double): Boolean
    /** Reads the whole file once and compares checksums. Needed once per new region file, before anything else uses it. */
    @Throws(IOException::class) external fun verify(handle: Long)
    /** Joins the road networks of these regions, so the first route is quick. */
    @Throws(IOException::class) external fun warm(regions: LongArray)
    external fun hasRoads(handle: Long): Boolean
    /** Whether the region really shows something here; [covers] also says yes a few kilometres outside. */
    external fun detailed(handle: Long, lat: Double, lon: Double): Boolean
    /** False for regions made before the app knew speed cameras. */
    external fun hasCameras(handle: Long): Boolean
    /** Made with the network for bicycle and foot. */
    external fun hasPlatforms(handle: Long): Boolean
    /** lat, lon of a platform by the number on its sign near a stop; [uic]: number of the station or 0. Null when it is not known. */
    @Throws(IOException::class) external fun platform(handle: Long, lat: Double, lon: Double, number: ByteArray, uic: Int, rail: Boolean): DoubleArray?
    external fun hasPaths(handle: Long): Boolean
    /** Heights for bicycle and foot: 256 x 256 metres of a map tile of zoom level 11. Null: forget all. */
    external fun heights(x: Int, y: Int, metres: ShortArray?)
    external fun hasHeights(x: Int, y: Int): Boolean
    // Text is UTF-8 bytes, answers are JSON; null means nothing found.
    @Throws(IOException::class) external fun find(handle: Long, query: ByteArray, lat: Double, lon: Double, limit: Int): ByteArray?
    @Throws(IOException::class) external fun nearest(handle: Long, classes: ByteArray, lat: Double, lon: Double, limit: Int): ByteArray?
    /** The nearest house number; "extra" is its postcode. */
    @Throws(IOException::class) external fun address(handle: Long, lat: Double, lon: Double, metres: Double): ByteArray?
    @Throws(IOException::class) external fun describe(handle: Long, lat: Double, lon: Double, metres: Double): ByteArray?
    @Throws(IOException::class) external fun roadAt(handle: Long, lat: Double, lon: Double, heading: Double): ByteArray?
    /** Goes from region to region as needed; pass all of them. [points]: lat, lon, ... from start to destination. [avoid]: 1 motorway, 2 toll, 4 ferry, 8 unpaved; plus 16 for bicycle, 32 for foot. A trip keeps its region alive. [before]: the trip that was left, 0 for none; then the new one does not say the same again. */
    @Throws(IOException::class) external fun route(regions: LongArray, points: DoubleArray, areas: DoubleArray, heading: Double, avoid: Int, before: Long): Long
    /** Up to two other ways to the same place, to choose between; [points], [heading] and [avoid] as for [route]. Each has to be closed. */
    @Throws(IOException::class) external fun otherWays(best: Long, points: DoubleArray, heading: Double, avoid: Int): LongArray?
    /** A line (lat, lon, ...) laid onto the roads, to be followed; close it with [closeTour]. */
    @Throws(IOException::class) external fun tour(regions: LongArray, line: DoubleArray, avoid: Int): Long
    /** The roads of a trip as a tour. */
    @Throws(IOException::class) external fun tourOf(trip: Long): Long
    external fun closeTour(tour: Long)
    /** A trip along the tour. [points]: here, and places to go to first; [done]: metres of the tour that are behind; [before] as for [route]. */
    @Throws(IOException::class) external fun follow(tour: Long, points: DoubleArray, heading: Double, done: Double, before: Long): Long
    /** Up to three round trips of about this length; another [seed] gives others. */
    @Throws(IOException::class) external fun roundTrips(regions: LongArray, lat: Double, lon: Double, metres: Double, avoid: Int, flat: Boolean, seed: Int): LongArray?
    external fun closeTrip(trip: Long)
    /** Instructions at round yards and miles from now on. */
    external fun miles(yes: Boolean)
    /** Traffic messages are kept once for all regions; [route] uses what is known at that moment. */
    @Throws(IOException::class) external fun trafficTables(dir: String)
    @Throws(IOException::class) external fun trafficFeed(xml: ByteArray, full: Boolean): Int
    external fun trafficClear()
    /** Messages with coordinates. [form] 0: our own lines (see parseLines in traffic.h), 1: DATEX II, 2: the same with Belgian coordinates. Replaces all of [source]. */
    @Throws(java.io.IOException::class) external fun trafficPlaced(source: String, data: ByteArray, form: Int): Int
    /** Lines of equal height as a vector tile; see contours.h. */
    @Throws(java.io.IOException::class) external fun contours(heights: FloatArray, size: Int, step: Int): ByteArray?
    /** Column, row, column, row, ... of the pieces of the map a region has at this zoom level. */
    @Throws(java.io.IOException::class) external fun tilesAt(region: Long, zoom: Int): IntArray?
    external fun trafficDrop(source: String)
    @Throws(IOException::class) external fun tripTroubles(trip: Long, at: Double): ByteArray?
    @Throws(IOException::class) external fun tripJson(trip: Long): ByteArray?
    /** lat, lon, metres from the start, ... */
    @Throws(IOException::class) external fun tripLine(trip: Long): DoubleArray?
    @Throws(IOException::class) external fun tripUpdate(trip: Long, lat: Double, lon: Double, speed: Double, bearing: Double, accuracy: Double, time: Double): ByteArray?
    @Throws(IOException::class) external fun tripTick(trip: Long, time: Double): ByteArray?
    @Throws(IOException::class) external fun tripAlong(trip: Long, classes: ByteArray, from: Double, limit: Int): ByteArray?
    /** Blocks until done; false when cancelled. */
    @Throws(IOException::class) external fun importRegion(input: String, output: String, temp: String, threads: Int, paths: Boolean, /** files, one per line, oldest first */ changes: String): Boolean
    @Throws(IOException::class) external fun rawInfo(path: String): ByteArray?
    external fun importPercent(): Int
    external fun cancelImport()
}
