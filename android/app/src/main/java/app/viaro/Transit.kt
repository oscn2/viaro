package app.viaro

import android.util.Log
import okhttp3.HttpUrl
import okhttp3.HttpUrl.Companion.toHttpUrl
import okhttp3.Request
import org.json.JSONArray
import org.json.JSONObject
import java.io.IOException
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale
import java.util.TimeZone

/** A stop with its time by the timetable and, when known, the real one. Times in milliseconds. */
data class Halt(val name: String, val lat: Double, val lon: Double, val planned: Long, val real: Long, val track: String = "", /** international number of the station, 0 unknown */ val uic: Int = 0) {
    val late get() = ((real - planned) / 60_000).toInt()
}
/** One ride or one walk. [kind]: walk, train, tram, bus, ferry, cable, airport. */
data class Leg(val kind: String, val line: String, val to: String, val from: Halt, val end: Halt, val via: List<Halt>, val shape: List<DoubleArray>, val cancelled: Boolean) {
    val walk get() = kind == "walk"
}
/** A ride (its place in the list of legs) that cannot be taken: it has left, one will be too late for it, it is cancelled, or the ride before arrives too late. */
data class Snag(val kind: Kind, val leg: Int) { enum class Kind { LEFT, LATE, CANCELLED, CHANGE } }
data class Connection(val legs: List<Leg>, /** ch or world: who gave the answer */ val source: String, /** where later parts begin that were looked up on their own */ val cuts: List<Int> = emptyList()) {
    val rides = legs.filter { !it.walk }
    val start get() = legs.first().from.real; val end get() = legs.last().end.real
    /** The same rides by the timetable, whatever the delays. */
    val key get() = rides.joinToString("|") { "${it.line}@${it.from.planned}" }
    val cancelled get() = rides.any { it.cancelled }
    /** The number of the ride that leaves before one can be there, or -1. */
    val missed: Int get() { for (i in 1 until rides.size) if (rides[i].from.real < rides[i - 1].end.real) return i; return -1 }
    val afoot get() = legs.filter { it.walk }.sumOf { it.end.real - it.from.real } / 1000.0
    val line get() = legs.flatMap { it.shape }
    /** The parts that were looked up together. */
    val parts get() = (listOf(0) + cuts + legs.size).zipWithNext().map { (a, b) -> Connection(legs.subList(a, b), source) }
    /** The same until the ride [leg] (its walk included), then [new]. */
    fun join(leg: Int, new: Connection): Connection { val at = if (leg > 0 && legs[leg - 1].walk) leg - 1 else leg; return if (at == 0) new else Connection(legs.subList(0, at) + new.legs, source, cuts.filter { it < at } + at + new.cuts.map { it + at }) }

    /** What stands in the way now, or null. [lat], [lon], [speed]: the user; [to]: the ride they walk to, or -1, and [there]: when they will be at it. */
    fun snag(now: Long, lat: Double, lon: Double, speed: Double, to: Int, there: Long): Snag? {
        var before: Leg? = null
        for ((i, l) in legs.withIndex()) { if (l.walk) continue
            val gone = now > l.from.real + 45_000
            if (gone && now < l.end.real + 30 * 60_000) { val m = metresBetween(lat, lon, l.from.lat, l.from.lon); if (to == i || m < 300 && speed < 3 && metresBetween(lat, lon, l.end.lat, l.end.lon) > m + 200) return Snag(Snag.Kind.LEFT, i) }
            if (!gone) { if (l.cancelled) return Snag(Snag.Kind.CANCELLED, i); if (to == i && there > l.from.real + 30_000) return Snag(Snag.Kind.LATE, i); before?.let { if (l.from.real < it.end.real) return Snag(Snag.Kind.CHANGE, i) } }
            before = l }
        return null
    }

    fun json(): JSONObject { fun halt(h: Halt) = JSONObject().put("n", h.name).put("a", h.lat).put("o", h.lon).put("p", h.planned).put("r", h.real).put("t", h.track).put("u", h.uic)
        return JSONObject().put("source", source).put("cuts", JSONArray(cuts)).put("legs", JSONArray().apply { legs.forEach { l -> put(JSONObject().put("kind", l.kind).put("line", l.line).put("to", l.to).put("from", halt(l.from)).put("end", halt(l.end)).put("off", l.cancelled)
            .put("via", JSONArray().apply { l.via.forEach { put(halt(it)) } }).put("shape", JSONArray().apply { l.shape.forEach { put(it[0]); put(it[1]) } })) } }) }
    companion object {
        fun of(o: JSONObject): Connection { fun halt(h: JSONObject) = Halt(h.getString("n"), h.getDouble("a"), h.getDouble("o"), h.getLong("p"), h.getLong("r"), h.getString("t"), h.optInt("u"))
            val a = o.getJSONArray("legs")
            return Connection(List(a.length()) { i -> val l = a.getJSONObject(i); val v = l.getJSONArray("via"); val s = l.getJSONArray("shape")
                Leg(l.getString("kind"), l.getString("line"), l.getString("to"), halt(l.getJSONObject("from")), halt(l.getJSONObject("end")), List(v.length()) { halt(v.getJSONObject(it)) }, List(s.length() / 2) { doubleArrayOf(s.getDouble(it * 2), s.getDouble(it * 2 + 1)) }, l.getBoolean("off")) }, o.getString("source"), o.optJSONArray("cuts")?.let { c -> List(c.length()) { c.getInt(it) } }.orEmpty()) }
    }
}

/**
 * Trains, trams, buses and ships. Switzerland: transport.opendata.ch. Elsewhere: Transitous, a service of volunteers,
 * so it is asked rarely. Both need no key; they get the start, the destination and the time, nothing else.
 */
object Transit {
    private const val AGENT = "Viaro/${BuildConfig.VERSION_NAME} (+https://github.com/oscn2/viaro)"
    /** Only for tests with a server of my own. */
    @Volatile var test: String? = null

    private fun get(u: HttpUrl): JSONObject { val url = test?.let { it.toHttpUrl().newBuilder().encodedPath(u.encodedPath).encodedQuery(u.encodedQuery).build() } ?: u
        return Catalogue.http.newCall(Request.Builder().url(url).header("User-Agent", AGENT).build()).execute().use { if (!it.isSuccessful) throw IOException("timetable answered ${it.code}"); JSONObject(it.body!!.string()) } }
    /** Roughly Switzerland; a place just outside is no harm, then the other service is asked when nothing comes. */
    private fun swiss(lat: Double, lon: Double) = lat in 45.8..47.85 && lon in 5.9..10.55
    private fun at(lat: Double, lon: Double) = "%.5f,%.5f".format(Locale.ROOT, lat, lon)

    /** The next connections from [time] on, the earliest first. */
    fun find(aLat: Double, aLon: Double, bLat: Double, bLon: Double, time: Long): List<Connection> {
        var l = emptyList<Connection>()
        if (swiss(aLat, aLon) && swiss(bLat, bLon)) l = try { ch(aLat, aLon, bLat, bLon, time) } catch (e: Exception) { Log.w("viaro", "timetable ch: ${e.message}"); emptyList() }
        if (l.isEmpty()) l = world(aLat, aLon, bLat, bLon, time)
        return l.filter { it.rides.isNotEmpty() }.distinctBy { it.key }.sortedWith(ORDER)
    }
    val ORDER = compareBy<Connection>({ it.rides.first().from.planned }, { it.end })
    private fun JSONObject.text(k: String) = if (isNull(k)) "" else optString(k)

    // ---- Switzerland ----
    private fun ch(aLat: Double, aLon: Double, bLat: Double, bLon: Double, time: Long): List<Connection> {
        val zone = TimeZone.getTimeZone("Europe/Zurich"); fun f(p: String) = SimpleDateFormat(p, Locale.ROOT).apply { timeZone = zone }.format(Date(time))
        val a = get("https://transport.opendata.ch/v1/connections".toHttpUrl().newBuilder().addQueryParameter("from", at(aLat, aLon)).addQueryParameter("to", at(bLat, bLon)).addQueryParameter("date", f("yyyy-MM-dd")).addQueryParameter("time", f("HH:mm")).addQueryParameter("limit", "5").build()).getJSONArray("connections")
        return List(a.length()) { a.getJSONObject(it) }.mapNotNull { try { swissOne(it) } catch (e: org.json.JSONException) { Log.w("viaro", "timetable ch: ${e.message}"); null } }
    }
    private fun swissOne(c: JSONObject): Connection? { val s = c.getJSONArray("sections"); val legs = ArrayList<Leg>()
        fun halt(o: JSONObject, leaving: Boolean): Halt { val st = o.getJSONObject("station"); val p = st.getJSONObject("coordinate"); var t = o.optLong(if (leaving) "departureTimestamp" else "arrivalTimestamp"); if (t == 0L) t = o.optLong(if (leaving) "arrivalTimestamp" else "departureTimestamp")
            val late = if (o.isNull("delay")) 0 else o.optInt("delay"); val new = o.optJSONObject("prognosis")?.text("platform").orEmpty(); return Halt(st.text("name"), p.optDouble("x", 0.0), p.optDouble("y", 0.0), t * 1000, (t + late * 60) * 1000, new.ifEmpty { o.text("platform") }.trimEnd('!'), st.text("id").trimStart('0').takeIf { it.length == 7 }?.toIntOrNull() ?: 0) }
        for (i in 0 until s.length()) { val x = s.getJSONObject(i); val a = halt(x.getJSONObject("departure"), true); val b = halt(x.getJSONObject("arrival"), false); val j = x.optJSONObject("journey")
            if (j == null) { legs.add(Leg("walk", "", "", a, b, emptyList(), listOf(doubleArrayOf(a.lat, a.lon), doubleArrayOf(b.lat, b.lon)), false)); continue }
            val cat = j.text("category"); val nr = j.text("number").trimStart('0'); val kind = when (cat) { "B", "BUS", "BN", "EV", "NFB", "KB", "CAR", "RUF" -> "bus"; "T", "TRAM", "NFT" -> "tram"; "BAT", "FAE", "KAT" -> "ferry"; "FUN", "GB", "PB", "SL", "LB", "CC", "ASC" -> "cable"; else -> "train" }
            val line = when { kind == "bus" || kind == "tram" -> nr.ifEmpty { cat }; cat == "S" || cat == "M" || cat == "SN" -> cat + nr; else -> "$cat $nr".trim() }
            val pass = j.optJSONArray("passList") ?: JSONArray(); val all = List(pass.length()) { halt(pass.getJSONObject(it), false) }.filter { it.lat != 0.0 }
            legs.add(Leg(kind, line, j.text("to"), a, b, all.drop(1).dropLast(1), listOf(doubleArrayOf(a.lat, a.lon)) + all.map { doubleArrayOf(it.lat, it.lon) } + listOf(doubleArrayOf(b.lat, b.lon)), false)) }
        // A walk after a late train begins later too.
        for (i in 1 until legs.size) { val late = legs[i - 1].end.real - legs[i - 1].end.planned; val w = legs[i]; if (w.walk && late > 0) legs[i] = w.copy(from = w.from.copy(real = w.from.planned + late), end = w.end.copy(real = w.end.planned + late)) }
        return if (legs.isEmpty()) null else Connection(legs, "ch") }

    // ---- other countries ----
    private fun world(aLat: Double, aLon: Double, bLat: Double, bLon: Double, time: Long): List<Connection> {
        val a = get("https://api.transitous.org/api/v5/plan".toHttpUrl().newBuilder().addQueryParameter("fromPlace", at(aLat, aLon)).addQueryParameter("toPlace", at(bLat, bLon)).addQueryParameter("time", iso().format(Date(time))).addQueryParameter("numItineraries", "5").build()).getJSONArray("itineraries")
        return List(a.length()) { a.getJSONObject(it) }.mapNotNull { try { worldOne(it) } catch (e: Exception) { Log.w("viaro", "timetable: ${e.message}"); null } }
    }
    private fun iso() = SimpleDateFormat("yyyy-MM-dd'T'HH:mm:ss'Z'", Locale.ROOT).apply { timeZone = TimeZone.getTimeZone("UTC") }
    private fun worldOne(c: JSONObject): Connection? { val a = c.getJSONArray("legs"); val iso = iso()
        fun time(o: JSONObject, k: String) = o.text(k).let { if (it.isEmpty()) 0L else iso.parse(it)!!.time }
        fun halt(o: JSONObject, real: Long, planned: Long) = Halt(o.text("name").takeIf { it != "START" && it != "END" }.orEmpty(), o.getDouble("lat"), o.getDouble("lon"), planned, real, o.text("track").ifEmpty { o.text("scheduledTrack") })
        val legs = List(a.length()) { a.getJSONObject(it) }.map { l -> val mode = l.getString("mode"); val real = time(l, "startTime"); val done = time(l, "endTime")
            val from = l.getJSONObject("from"); val to = l.getJSONObject("to"); val kind = when (mode) { "WALK" -> "walk"; "BUS", "COACH" -> "bus"; "TRAM" -> "tram"; "FERRY" -> "ferry"; "FUNICULAR", "AERIAL_LIFT", "AREAL_LIFT", "CABLE_CAR" -> "cable"; "AIRPLANE" -> "airport"; else -> "train" }
            val v = l.optJSONArray("intermediateStops") ?: JSONArray(); val g = l.optJSONObject("legGeometry")
            Leg(kind, l.text("displayName").ifEmpty { l.text("routeShortName") }.ifEmpty { l.text("routeLongName") }, l.text("headsign"), halt(from, real, time(l, "scheduledStartTime").takeIf { it > 0 } ?: real), halt(to, done, time(l, "scheduledEndTime").takeIf { it > 0 } ?: done),
                List(v.length()) { v.getJSONObject(it) }.map { val r = time(it, "arrival"); halt(it, r, time(it, "scheduledArrival").takeIf { t -> t > 0 } ?: r) }, if (g == null) emptyList() else points(g.text("points"), g.optInt("precision", 6)), l.optBoolean("cancelled") || from.optBoolean("cancelled") || to.optBoolean("cancelled")) }
            .filter { !(it.walk && it.end.real - it.from.real < 60_000 && metresBetween(it.from.lat, it.from.lon, it.end.lat, it.end.lon) < 30) }
        return if (legs.isEmpty()) null else Connection(legs, "world") }
    /** Google's packed lines. */
    fun points(s: String, precision: Int): List<DoubleArray> { val out = ArrayList<DoubleArray>(); var i = 0; var a = 0L; var b = 0L; val f = Math.pow(10.0, precision.toDouble())
        fun next(): Long { var r = 0L; var shift = 0; while (i < s.length) { val c = s[i++].code - 63; r = r or ((c and 31).toLong() shl shift); shift += 5; if (c < 32) break }; return if (r and 1L != 0L) (r shr 1).inv() else r shr 1 }
        while (i < s.length) { a += next(); b += next(); out.add(doubleArrayOf(a / f, b / f)) }; return out }
}
