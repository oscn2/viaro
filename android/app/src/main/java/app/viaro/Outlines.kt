package app.viaro

import android.content.Context
import android.util.JsonReader
import android.util.JsonToken
import okhttp3.Request
import java.io.DataInputStream
import java.io.DataOutputStream
import java.io.File
import java.io.IOException
import java.util.zip.GZIPInputStream
import java.util.zip.GZIPOutputStream

/** Where Geofabrik's regions are, to offer the right one for a place on the map. About 3.5 MB, fetched when first needed. */
object Outlines {
    private class Region(val id: String, val rings: List<FloatArray>) {  // lon, lat, ...
        val size = rings.sumOf { r -> var a = 0.0; for (i in 0 until r.size - 2 step 2) a += r[i].toDouble() * r[i + 3] - r[i + 2].toDouble() * r[i + 1]; kotlin.math.abs(a) / 2 * kotlin.math.cos(Math.toRadians(r[1].toDouble())) }
        private val west = rings.minOf { r -> (r.indices step 2).minOf { r[it] } }; private val east = rings.maxOf { r -> (r.indices step 2).maxOf { r[it] } }; private val south = rings.minOf { r -> (1 until r.size step 2).minOf { r[it] } }; private val north = rings.maxOf { r -> (1 until r.size step 2).maxOf { r[it] } }
        fun has(lat: Double, lon: Double): Boolean { var inside = false; if (lon < west || lon > east || lat < south || lat > north) return false
            for (r in rings) for (i in 0 until r.size - 2 step 2) { val ay = r[i + 1]; val by = r[i + 3]; if ((ay > lat) != (by > lat) && lon < r[i] + (lat - ay) * (r[i + 2] - r[i]) / (by - ay)) inside = !inside }
            return inside }
    }
    private var all: List<Region>? = null

    /** The regions around this place, the smallest first; whole continents are left out. Not for the main thread. */
    @Synchronized fun at(c: Context, lat: Double, lon: Double): List<RegionSource> {
        val l = all ?: load(c).also { all = it }; val names = Catalogue.load(c)
        return l.filter { it.has(lat, lon) }.sortedBy { it.size }.mapNotNull { names.item(it.id) }.filter { !(it.folder && it.parent.isEmpty()) }.map { it.source }
    }

    /** The regions that a way needs, in its order: small ones, and as few of them as possible. [line]: lat, lon, ... close together. [has]: a map is there already. */
    @Synchronized fun along(c: Context, line: DoubleArray, mine: Set<String>, has: (Double, Double) -> Boolean): List<RegionSource> {
        val l = all ?: load(c).also { all = it }; val names = Catalogue.load(c); val n = line.size / 2; val out = ArrayList<RegionSource>(); var i = 0
        val usable = l.filter { r -> names.item(r.id)?.let { !(it.folder && it.parent.isEmpty()) && !Catalogue.combined(r.id) } == true }; val parent = usable.associate { it.id to names.item(it.id)!!.parent }; val folders = parent.values.toHashSet()
        while (i < n) {
            val la = line[i * 2]; val lo = line[i * 2 + 1]; if (has(la, lo)) { i++; continue }
            val here = usable.filter { it.has(la, lo) }; if (here.isEmpty() || here.any { it.id in mine }) { i++; continue }  // open sea, or an empty corner of a loaded map
            val small = here.filter { it.id !in folders }; if (small.isEmpty()) { i++; continue }  // only the outline of a country that comes in parts: the sea before its coast
            // Neighbours overlap a little: take the one that leads furthest.
            val (best, end) = small.map { r -> var k = i + 1; while (k < n && r.has(line[k * 2], line[k * 2 + 1])) k++; r to k }.maxWith(compareBy({ it.second }, { -it.first.size }))
            names.item(best.id)?.source?.let { s -> if (out.none { it.id == s.id }) out.add(s) }; i = end
        }
        return out
    }

    private fun load(c: Context): List<Region> {
        val f = File(c.filesDir, "outlines.gz")
        if (System.currentTimeMillis() - f.lastModified() > 90 * 86_400_000L) try {
            val l = Catalogue.http.newCall(Request.Builder().url("https://download.geofabrik.de/index-v1.json").header("User-Agent", "Viaro/${BuildConfig.VERSION_NAME}").build()).execute().use { if (!it.isSuccessful) throw IOException("server answered ${it.code}"); parse(JsonReader(it.body!!.charStream())) }
            if (l.size < 100) throw IOException("list incomplete"); val t = File(f.path + ".new")
            DataOutputStream(GZIPOutputStream(t.outputStream()).buffered()).use { o -> o.writeInt(l.size); for (r in l) { o.writeUTF(r.id); o.writeInt(r.rings.size); for (g in r.rings) { o.writeInt(g.size); g.forEach(o::writeFloat) } } }
            t.renameTo(f); return l
        } catch (e: Exception) { if (!f.exists()) throw if (e is IOException) e else IOException(e) }
        return try { DataInputStream(GZIPInputStream(f.inputStream()).buffered()).use { i -> List(i.readInt()) { Region(i.readUTF(), List(i.readInt()) { FloatArray(i.readInt()) { i.readFloat() } }) } } } catch (e: Exception) { f.delete(); throw IOException(e) }
    }

    private fun parse(j: JsonReader): List<Region> { val out = ArrayList<Region>()
        j.use { j.beginObject(); while (j.hasNext()) if (j.nextName() != "features") j.skipValue() else { j.beginArray(); while (j.hasNext()) feature(j)?.let { out.add(it) }; j.endArray() }; j.endObject() }
        return out }
    private fun feature(j: JsonReader): Region? { var id = ""; val rings = ArrayList<FloatArray>(); j.beginObject()
        while (j.hasNext()) when (j.nextName()) {
            "properties" -> { j.beginObject(); while (j.hasNext()) if (j.nextName() == "id") id = j.nextString() else j.skipValue(); j.endObject() }
            "geometry" -> if (j.peek() == JsonToken.NULL) j.nextNull() else { j.beginObject(); while (j.hasNext()) if (j.nextName() == "coordinates") nested(j, rings) else j.skipValue(); j.endObject() }
            else -> j.skipValue()
        }
        j.endObject(); return if (id.isEmpty() || rings.isEmpty()) null else Region(id, rings) }
    /** Polygons and multipolygons: goes down until a list of points is found. */
    private fun nested(j: JsonReader, rings: MutableList<FloatArray>) { val p = ArrayList<Float>(); level(j, rings, p) }
    private fun level(j: JsonReader, rings: MutableList<FloatArray>, p: ArrayList<Float>): Boolean {  // true: this was one point
        j.beginArray(); var point = false; val mine = ArrayList<Float>()
        while (j.hasNext()) if (j.peek() == JsonToken.NUMBER) { point = true; p.add(j.nextDouble().toFloat()) } else { val q = ArrayList<Float>(2); if (level(j, rings, q)) { mine.add(q[0]); mine.add(q[1]) } }
        j.endArray(); if (mine.size >= 8) rings.add(mine.toFloatArray()); return point }
}
