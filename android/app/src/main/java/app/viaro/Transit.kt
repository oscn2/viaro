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
data class Halt(val name: String, val lat: Double, val lon: Double, val planned: Long, val real: Long, val track: String = "", /** international number of the station, 0 unknown */ val uic: Int = 0, /** [track] is the letter on a bus stop, not a platform */ val pole: Boolean = false) {
    val where get() = if (pole) R.string.ride_pole else R.string.ride_track
    val late get() = ((real - planned) / 60_000).toInt()
}
/** One ride or one walk. [kind]: walk, train, metro, tram, bus, ferry, cable, airport. [color]: of the line on its map, 0 unknown. [alert]: what the operator says about it. */
data class Leg(val kind: String, val line: String, val to: String, val from: Halt, val end: Halt, val via: List<Halt>, val shape: List<DoubleArray>, val cancelled: Boolean, val color: Int = 0, val alert: String = "") {
    val walk get() = kind == "walk"
}
/** A ride (its place in the list of legs) that cannot be taken: it has left, one will be too late for it, it is cancelled, or the ride before arrives too late. */
data class Snag(val kind: Kind, val leg: Int) { enum class Kind { LEFT, LATE, CANCELLED, CHANGE } }
/** Something that leaves from a stop. [at]: the stop, where one place has several. */
data class Departure(val kind: String, val line: String, val to: String, val at: Halt, val color: Int = 0, val cancelled: Boolean = false)
data class Connection(val legs: List<Leg>, /** ch or world: who gave the answer */ val source: String, /** where later parts begin that were looked up on their own */ val cuts: List<Int> = emptyList(), /** as text with its currency, or empty */ val fare: String = "") {
    val rides = legs.filter { !it.walk }
    val start get() = legs.first().from.real; val end get() = legs.last().end.real
    /** The same rides by the timetable, whatever the delays. */
    val key get() = rides.joinToString("|") { "${it.line}@${it.from.planned}" }
    /** The same with a walk from its last stop to a place that the timetable does not know how to reach. */
    fun onFoot(lat: Double, lon: Double): Connection { val a = rides.lastOrNull()?.end ?: return this; val ms = (metresBetween(a.lat, a.lon, lat, lon) * 1.3 / 1.25 * 1000).toLong()
        return copy(legs = legs.dropLastWhile { it.walk } + Leg("walk", "", "", a, Halt("", lat, lon, a.planned + ms, a.real + ms), emptyList(), listOf(doubleArrayOf(a.lat, a.lon), doubleArrayOf(lat, lon)), false)) }
    val cancelled get() = rides.any { it.cancelled }
    /** The number of the ride that leaves before one can be there, or -1. */
    val missed: Int get() { for (i in 1 until rides.size) if (rides[i].from.real < rides[i - 1].end.real) return i; return -1 }
    val afoot get() = legs.filter { it.walk }.sumOf { it.end.real - it.from.real } / 1000.0
    val line get() = legs.flatMap { it.shape }
    /** The parts that were looked up together. */
    val parts get() = (listOf(0) + cuts + legs.size).zipWithNext().map { (a, b) -> Connection(legs.subList(a, b), source) }
    /**
     * The ride (its place in the list of legs) one has to leave at the next stop, or -1. [sure]: the position is fresh and good; under the
     * ground only the clock is left. Not while standing at the stop before: there "the next one" would be misunderstood.
     */
    fun due(now: Long, lat: Double, lon: Double, speed: Double, sure: Boolean, told: Set<Int>): Int {
        for ((i, l) in legs.withIndex()) { if (l.walk || i in told || l.cancelled || now < l.from.real + 15_000 || now > l.end.real + 20 * 60_000) continue
            if (!sure) { if (now >= l.end.real - 100_000) return i; continue }
            val before = l.via.lastOrNull() ?: l.from; val d = metresBetween(lat, lon, l.end.lat, l.end.lon)
            if (before.lat != 0.0 && (metresBetween(lat, lon, before.lat, before.lon) < 60 || d > metresBetween(before.lat, before.lon, l.end.lat, l.end.lon) - 30)) continue
            if (d * 1.25 / speed.coerceAtLeast(7.0) < 130) return i }
        return -1
    }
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

    fun json(): JSONObject { fun halt(h: Halt) = JSONObject().put("n", h.name).put("a", h.lat).put("o", h.lon).put("p", h.planned).put("r", h.real).put("t", h.track).put("u", h.uic).put("b", h.pole)
        return JSONObject().put("source", source).put("fare", fare).put("cuts", JSONArray(cuts)).put("legs", JSONArray().apply { legs.forEach { l -> put(JSONObject().put("kind", l.kind).put("line", l.line).put("to", l.to).put("from", halt(l.from)).put("end", halt(l.end)).put("off", l.cancelled).put("color", l.color).put("alert", l.alert)
            .put("via", JSONArray().apply { l.via.forEach { put(halt(it)) } }).put("shape", JSONArray().apply { l.shape.forEach { put(it[0]); put(it[1]) } })) } }) }
    companion object {
        fun of(o: JSONObject): Connection { fun halt(h: JSONObject) = Halt(h.getString("n"), h.getDouble("a"), h.getDouble("o"), h.getLong("p"), h.getLong("r"), h.getString("t"), h.optInt("u"), h.optBoolean("b"))
            val a = o.getJSONArray("legs")
            return Connection(List(a.length()) { i -> val l = a.getJSONObject(i); val v = l.getJSONArray("via"); val s = l.getJSONArray("shape")
                Leg(l.getString("kind"), l.getString("line"), l.getString("to"), halt(l.getJSONObject("from")), halt(l.getJSONObject("end")), List(v.length()) { halt(v.getJSONObject(it)) }, List(s.length() / 2) { doubleArrayOf(s.getDouble(it * 2), s.getDouble(it * 2 + 1)) }, l.getBoolean("off"), l.optInt("color"), l.optString("alert")) }, o.getString("source"), o.optJSONArray("cuts")?.let { c -> List(c.length()) { c.getInt(it) } }.orEmpty(), o.optString("fare")) }
    }
}

/**
 * Trains, trams, buses and ships. Switzerland: transport.opendata.ch. London: Transport for London. Elsewhere: Transitous, a
 * service of volunteers, so it is asked rarely. All need no key; they get the start, the destination and the time, nothing else.
 */
object Transit {
    /** Only for tests with a server of my own. */
    @Volatile var test: String? = null

    private fun get(u: HttpUrl) = JSONObject(text(u))
    private fun text(u: HttpUrl): String { val url = test?.let { it.toHttpUrl().newBuilder().encodedPath(u.encodedPath).encodedQuery(u.encodedQuery).build() } ?: u
        return Catalogue.http.newCall(Request.Builder().url(url).header("User-Agent", Services.AGENT).build()).execute().use { if (!it.isSuccessful) throw IOException("timetable answered ${it.code}"); it.body!!.string() } }
    /** Roughly Switzerland; a place just outside is no harm, then the other service is asked when nothing comes. */
    private fun swiss(lat: Double, lon: Double) = lat in 45.8..47.85 && lon in 5.9..10.55
    /** Greater London: only there its own planner is good, further out it takes city buses for long ways. */
    private fun london(lat: Double, lon: Double) = lat in 51.28..51.70 && lon in -0.52..0.34
    private fun at(lat: Double, lon: Double) = "%.5f,%.5f".format(Locale.ROOT, lat, lon)

    /** The next connections from [time] on, the earliest first. */
    fun find(aLat: Double, aLon: Double, bLat: Double, bLon: Double, time: Long): List<Connection> {
        var l = emptyList<Connection>()
        if (swiss(aLat, aLon) && swiss(bLat, bLon)) l = try { ch(aLat, aLon, bLat, bLon, time) } catch (e: Exception) { Log.w("viaro", "timetable ch: ${e.message}"); emptyList() }
        else if (london(aLat, aLon) && london(bLat, bLon)) l = try { tfl(aLat, aLon, bLat, bLon, time) } catch (e: Exception) { Log.w("viaro", "timetable London: ${e.message}"); emptyList() }
        if (l.isEmpty()) l = world(aLat, aLon, bLat, bLon, time)
        // Sometimes a place cannot be reached from the next stop, and the answer leads round half of Europe.
        val far = metresBetween(aLat, aLon, bLat, bLon); return l.filter { it.rides.isNotEmpty() && it.end - it.start < 3 * 3_600_000L + (far / 1000 * 180_000).toLong() }.distinctBy { it.key }.sortedWith(ORDER)
    }
    // ---- departures ----
    /** What leaves next from the stop [p], and who says so (ch, tfl, world). */
    fun board(p: Place, time: Long = System.currentTimeMillis()): Pair<List<Departure>, String> {
        fun tried(who: String, f: () -> List<Departure>) = try { f().sortedBy { it.at.real } } catch (e: Exception) { Log.w("viaro", "departures $who: ${e.message}"); emptyList() }
        if (swiss(p.lat, p.lon)) tried("ch") { chBoard(p) }.let { if (it.isNotEmpty()) return it to "ch" }
        else if (london(p.lat, p.lon)) tried("London") { tflBoard(p) }.let { if (it.isNotEmpty()) return it to "tfl" }
        return worldBoard(p, time).sortedBy { it.at.real } to "world" }
    private fun chBoard(p: Place): List<Departure> {
        val a = get("https://transport.opendata.ch/v1/locations".toHttpUrl().newBuilder().addQueryParameter("x", "%.5f".format(Locale.ROOT, p.lat)).addQueryParameter("y", "%.5f".format(Locale.ROOT, p.lon)).addQueryParameter("type", "station").build()).getJSONArray("stations")
        val l = List(a.length()) { a.getJSONObject(it) }.filter { it.text("id").isNotEmpty() && it.optDouble("distance", 1e9) < 500 }; val rail = p.cls == "station"
        val s = l.firstOrNull { it.text("name") == p.name } ?: l.firstOrNull { (it.text("icon") == "train") == rail } ?: l.firstOrNull() ?: return emptyList()
        val b = get("https://transport.opendata.ch/v1/stationboard".toHttpUrl().newBuilder().addQueryParameter("id", s.text("id")).addQueryParameter("limit", "30").build()).getJSONArray("stationboard")
        return List(b.length()) { b.getJSONObject(it) }.map { j -> val (kind, line) = swissLine(j); Departure(kind, line, j.text("to"), swissHalt(j.getJSONObject("stop"), true)) } }
    private fun tflBoard(p: Place): List<Departure> { val rail = p.cls == "station" || p.cls == "tram"; val clock = iso()
        val a = get("https://api.tfl.gov.uk/StopPoint".toHttpUrl().newBuilder().addQueryParameter("lat", "%.5f".format(Locale.ROOT, p.lat)).addQueryParameter("lon", "%.5f".format(Locale.ROOT, p.lon)).addQueryParameter("radius", if (rail) "300" else "120").addQueryParameter("stopTypes", if (rail) "NaptanMetroStation,NaptanRailStation" else if (p.cls == "ferry") "NaptanFerryPort" else "NaptanPublicBusCoachTram").build()).getJSONArray("stopPoints")
        val ids = List(a.length()) { a.getJSONObject(it) }.sortedBy { it.optDouble("distance", 1e9) }.take(if (rail) 2 else 3).map { it.getString("id") }
        return ids.flatMap { id -> val b = JSONArray(text("https://api.tfl.gov.uk/StopPoint/".toHttpUrl().newBuilder().addPathSegment(id).addPathSegment("Arrivals").build())); List(b.length()) { b.getJSONObject(it) } }.distinctBy { it.text("id") }.map { x -> val mode = x.text("modeName"); val t = clock.parse(x.getString("expectedArrival").take(19) + "Z")!!.time
            val kind = when (mode) { "tube" -> "metro"; "bus", "replacement-bus", "coach" -> "bus"; "tram" -> "tram"; "river-bus", "river-tour" -> "ferry"; "cable-car" -> "cable"; else -> "train" }
            Departure(kind, x.text("lineName"), STATION.replace(x.text("destinationName").ifEmpty { x.text("towards") }, ""), Halt(STATION.replace(x.text("stationName"), ""), 0.0, 0.0, t, t, x.text("platformName").substringAfterLast("Platform ").let { n -> if (n.length > 3 || n == "null") "" else n }, pole = kind == "bus"), LINES[x.text("lineId")] ?: if (mode == "bus") 0xFFDC241F.toInt() else 0) } }
    private fun worldBoard(p: Place, time: Long): List<Departure> { val iso = iso()
        val a = get((Services.of("transit").first() + "/api/v5/stoptimes").toHttpUrl().newBuilder().addQueryParameter("center", at(p.lat, p.lon)).addQueryParameter("radius", if (p.cls == "station") "250" else "100").addQueryParameter("n", "30").addQueryParameter("time", iso.format(Date(time))).build()).optJSONArray("stopTimes") ?: return emptyList()
        return List(a.length()) { a.getJSONObject(it) }.mapNotNull { x -> val h = x.getJSONObject("place"); val s = h.text("scheduledDeparture"); if (s.isEmpty()) return@mapNotNull null; val plan = iso.parse(s)!!.time; val real = h.text("departure").let { if (it.isEmpty()) plan else iso.parse(it)!!.time }
            Departure(worldKind(x.getString("mode")), worldLine(x), x.text("headsign"), Halt(h.text("name"), h.getDouble("lat"), h.getDouble("lon"), plan, real, h.text("track").ifEmpty { h.text("scheduledTrack") }), color(x.text("routeColor")), x.optBoolean("cancelled") || x.optBoolean("tripCancelled") || h.optBoolean("cancelled")) }.distinctBy { listOf(it.line, it.to, it.at.planned) } }
    val ORDER = compareBy<Connection>({ it.rides.first().from.planned }, { it.end })
    private fun JSONObject.text(k: String) = if (isNull(k)) "" else optString(k)

    // ---- Switzerland ----
    private fun ch(aLat: Double, aLon: Double, bLat: Double, bLon: Double, time: Long): List<Connection> {
        val zone = TimeZone.getTimeZone("Europe/Zurich"); fun f(p: String) = SimpleDateFormat(p, Locale.ROOT).apply { timeZone = zone }.format(Date(time))
        val a = get("https://transport.opendata.ch/v1/connections".toHttpUrl().newBuilder().addQueryParameter("from", at(aLat, aLon)).addQueryParameter("to", at(bLat, bLon)).addQueryParameter("date", f("yyyy-MM-dd")).addQueryParameter("time", f("HH:mm")).addQueryParameter("limit", "5").build()).getJSONArray("connections")
        return List(a.length()) { a.getJSONObject(it) }.mapNotNull { try { swissOne(it) } catch (e: org.json.JSONException) { Log.w("viaro", "timetable ch: ${e.message}"); null } }
    }
    private fun swissLine(j: JSONObject): Pair<String, String> { val cat = j.text("category"); val nr = j.text("number").trimStart('0'); val kind = when (cat) { "B", "BUS", "BN", "EV", "NFB", "KB", "CAR", "RUF" -> "bus"; "T", "TRAM", "NFT" -> "tram"; "BAT", "FAE", "KAT" -> "ferry"; "FUN", "GB", "PB", "SL", "LB", "CC", "ASC" -> "cable"; else -> "train" }
        return kind to when { kind == "bus" || kind == "tram" -> nr.ifEmpty { cat }; cat == "S" || cat == "M" || cat == "SN" -> cat + nr; else -> "$cat $nr".trim() } }
    private fun swissHalt(o: JSONObject, leaving: Boolean): Halt { val st = o.getJSONObject("station"); val p = st.getJSONObject("coordinate"); var t = o.optLong(if (leaving) "departureTimestamp" else "arrivalTimestamp"); if (t == 0L) t = o.optLong(if (leaving) "arrivalTimestamp" else "departureTimestamp")
            val late = if (o.isNull("delay")) 0 else o.optInt("delay"); val new = o.optJSONObject("prognosis")?.text("platform").orEmpty(); return Halt(st.text("name"), p.optDouble("x", 0.0), p.optDouble("y", 0.0), t * 1000, (t + late * 60) * 1000, new.ifEmpty { o.text("platform") }.trimEnd('!'), st.text("id").trimStart('0').takeIf { it.length == 7 }?.toIntOrNull() ?: 0) }
    private fun swissOne(c: JSONObject): Connection? { val s = c.getJSONArray("sections"); val legs = ArrayList<Leg>(); fun halt(o: JSONObject, leaving: Boolean) = swissHalt(o, leaving)
        for (i in 0 until s.length()) { val x = s.getJSONObject(i); val a = halt(x.getJSONObject("departure"), true); val b = halt(x.getJSONObject("arrival"), false); val j = x.optJSONObject("journey")
            if (j == null) { legs.add(Leg("walk", "", "", a, b, emptyList(), listOf(doubleArrayOf(a.lat, a.lon), doubleArrayOf(b.lat, b.lon)), false)); continue }
            val (kind, line) = swissLine(j)
            val pass = j.optJSONArray("passList") ?: JSONArray(); val all = List(pass.length()) { halt(pass.getJSONObject(it), false) }.filter { it.lat != 0.0 }
            legs.add(Leg(kind, line, j.text("to"), a, b, all.drop(1).dropLast(1), listOf(doubleArrayOf(a.lat, a.lon)) + all.map { doubleArrayOf(it.lat, it.lon) } + listOf(doubleArrayOf(b.lat, b.lon)), false)) }
        // A walk after a late train begins later too.
        for (i in 1 until legs.size) { val late = legs[i - 1].end.real - legs[i - 1].end.planned; val w = legs[i]; if (w.walk && late > 0) legs[i] = w.copy(from = w.from.copy(real = w.from.planned + late), end = w.end.copy(real = w.end.planned + late)) }
        return if (legs.isEmpty()) null else Connection(legs, "ch") }

    // ---- London ----
    private fun tfl(aLat: Double, aLon: Double, bLat: Double, bLon: Double, time: Long): List<Connection> {
        val zone = TimeZone.getTimeZone("Europe/London"); fun f(p: String) = SimpleDateFormat(p, Locale.ROOT).apply { timeZone = zone }.format(Date(time))
        val a = get("https://api.tfl.gov.uk/Journey/JourneyResults/".toHttpUrl().newBuilder().addPathSegment(at(aLat, aLon)).addPathSegment("to").addPathSegment(at(bLat, bLon)).addQueryParameter("date", f("yyyyMMdd")).addQueryParameter("time", f("HHmm")).addQueryParameter("timeIs", "Departing").build()).getJSONArray("journeys")
        val clock = SimpleDateFormat("yyyy-MM-dd'T'HH:mm:ss", Locale.ROOT).apply { timeZone = zone }
        return List(a.length()) { a.getJSONObject(it) }.mapNotNull { try { tflOne(it, clock) } catch (e: Exception) { Log.w("viaro", "timetable London: ${e.message}"); null } }
    }
    private fun tflOne(c: JSONObject, clock: SimpleDateFormat): Connection? { val a = c.getJSONArray("legs")
        fun time(o: JSONObject, k: String) = o.text(k).let { if (it.isEmpty()) 0L else clock.parse(it.take(19))!!.time }
        fun name(s: String) = STATION.replace(s.replace(Regex("\\s+"), " "), "")
        val legs = List(a.length()) { a.getJSONObject(it) }.map { l -> val mode = l.getJSONObject("mode").getString("id"); val o = l.optJSONArray("routeOptions")?.optJSONObject(0)
            val kind = when (mode) { "walking", "interchange-keep-sitting", "interchange-secure" -> "walk"; "tube" -> "metro"; "bus", "replacement-bus", "coach" -> "bus"; "tram" -> "tram"; "river-bus", "river-tour" -> "ferry"; "cable-car" -> "cable"; else -> "train" }
            val line = o?.text("name").orEmpty().ifEmpty { l.getJSONObject("mode").text("name") }; val id = o?.optJSONObject("lineIdentifier")?.text("id").orEmpty()
            fun halt(k: String, real: Long, planned: Long) = l.getJSONObject(k).let { p -> Halt(if (kind == "walk") "" else name(p.text("commonName")), p.getDouble("lat"), p.getDouble("lon"), planned, real, if (kind == "bus") p.text("stopLetter").takeIf { it.length < 3 }.orEmpty() else p.text("platformName").removePrefix("Platform "), pole = kind == "bus") }
            val go = time(l, "departureTime"); val done = time(l, "arrivalTime"); val path = l.optJSONObject("path"); val stops = path?.optJSONArray("stopPoints") ?: JSONArray(); val shape = try { JSONArray(path?.text("lineString").orEmpty()).let { s -> List(s.length()) { i -> s.getJSONArray(i).let { doubleArrayOf(it.getDouble(0), it.getDouble(1)) } } } } catch (_: org.json.JSONException) { emptyList() }
            // Only what concerns the ride itself; lifts and car parks of stations would hide it.
            val told = l.optJSONArray("disruptions") ?: JSONArray(); val alert = if (kind == "walk") "" else List(told.length()) { told.getJSONObject(it) }.filter { it.text("type") != "stopInfo" }.map { it.text("description").trim() }.distinct().joinToString("\n").take(700)
            Leg(kind, line, o?.optJSONArray("directions")?.optString(0).orEmpty().let(::name), halt("departurePoint", go, time(l, "scheduledDepartureTime").takeIf { it > 0 } ?: go), halt("arrivalPoint", done, time(l, "scheduledArrivalTime").takeIf { it > 0 } ?: done),
                List((stops.length() - 1).coerceAtLeast(0)) { Halt(name(stops.getJSONObject(it).text("name")), 0.0, 0.0, 0, 0) }, shape, false, LINES[id] ?: if (mode == "bus") 0xFFDC241F.toInt() else 0, alert) }
            .filter { !(it.walk && it.end.real - it.from.real < 60_000) }
        val pence = c.optJSONObject("fare")?.optInt("totalCost") ?: 0
        return if (legs.isEmpty()) null else Connection(legs, "tfl", fare = if (pence > 0) "£%d.%02d".format(Locale.ROOT, pence / 100, pence % 100) else "") }
    private val STATION = Regex(" (Underground|Rail|DLR|Tram)? ?(Station|Stop)$| \\((London|Elizabeth line)\\)$")
    /** "S3 10550/1", "RB27 (10867)": the line is enough. */
    internal fun short(n: String) = NOTE.replace(n, "").let { TRAIN.find(it)?.groupValues?.get(1) ?: it }
    private val NOTE = Regex(" \\((\\d{4,}|P\\d+)\\)$")
    private val TRAIN = Regex("^([A-Z]{1,3}\\d{1,3}(?= \\d{3})|[A-Z]{1,3}(?= \\d{4,}$)) \\d{3,}(/\\d+)?$")
    /** Numbers of single British trains instead of a name. */
    private val NUMBER = Regex("[A-Z]{2}\\d{5,6}|\\d{6,}")
    /** The colours of the lines on London's maps. */
    private val LINES = mapOf("bakerloo" to 0xFFB26300, "central" to 0xFFDC241F, "circle" to 0xFFFFC80A, "district" to 0xFF007D32, "hammersmith-city" to 0xFFF589A6, "jubilee" to 0xFF838D93, "metropolitan" to 0xFF9B0058, "northern" to 0xFF000000, "piccadilly" to 0xFF0019A8, "victoria" to 0xFF039BE5, "waterloo-city" to 0xFF76D0BD,
        "dlr" to 0xFF00AFAD, "elizabeth" to 0xFF60399E, "tram" to 0xFF5FB526, "liberty" to 0xFF5D6061, "lioness" to 0xFFFAA61A, "mildmay" to 0xFF0077AD, "suffragette" to 0xFF5BBD72, "weaver" to 0xFF823A62, "windrush" to 0xFFED1B00).mapValues { it.value.toInt() }

    // ---- other countries ----
    private fun color(hex: String) = if (hex.length == 6) try { (0xFF000000 or hex.toLong(16)).toInt() } catch (_: NumberFormatException) { 0 } else 0
    private fun world(aLat: Double, aLon: Double, bLat: Double, bLon: Double, time: Long): List<Connection> {
        val a = get((Services.of("transit").first() + "/api/v5/plan").toHttpUrl().newBuilder().addQueryParameter("fromPlace", at(aLat, aLon)).addQueryParameter("toPlace", at(bLat, bLon)).addQueryParameter("time", iso().format(Date(time))).addQueryParameter("numItineraries", "5").build()).getJSONArray("itineraries")
        return List(a.length()) { a.getJSONObject(it) }.mapNotNull { try { worldOne(it) } catch (e: Exception) { Log.w("viaro", "timetable: ${e.message}"); null } }
    }
    private fun iso() = SimpleDateFormat("yyyy-MM-dd'T'HH:mm:ss'Z'", Locale.ROOT).apply { timeZone = TimeZone.getTimeZone("UTC") }
    private fun worldKind(mode: String) = when (mode) { "WALK" -> "walk"; "BUS", "COACH" -> "bus"; "SUBWAY" -> "metro"; "TRAM" -> "tram"; "FERRY" -> "ferry"; "FUNICULAR", "AERIAL_LIFT", "AREAL_LIFT", "CABLE_CAR" -> "cable"; "AIRPLANE" -> "airport"; else -> "train" }
    private fun worldLine(l: JSONObject) = l.text("displayName").ifEmpty { l.text("routeShortName") }.ifEmpty { l.text("routeLongName") }.let { n -> if (NUMBER.matches(n)) l.text("agencyName").ifEmpty { n } else short(n) }
    private fun worldOne(c: JSONObject): Connection? { val a = c.getJSONArray("legs"); val iso = iso()
        fun time(o: JSONObject, k: String) = o.text(k).let { if (it.isEmpty()) 0L else iso.parse(it)!!.time }
        fun halt(o: JSONObject, real: Long, planned: Long) = Halt(o.text("name").takeIf { it != "START" && it != "END" }.orEmpty(), o.getDouble("lat"), o.getDouble("lon"), planned, real, o.text("track").ifEmpty { o.text("scheduledTrack") })
        val legs = List(a.length()) { a.getJSONObject(it) }.map { l -> val mode = l.getString("mode"); val real = time(l, "startTime"); val done = time(l, "endTime")
            val from = l.getJSONObject("from"); val to = l.getJSONObject("to"); val kind = worldKind(mode)
            val v = l.optJSONArray("intermediateStops") ?: JSONArray(); val g = l.optJSONObject("legGeometry")
            Leg(kind, worldLine(l), l.text("headsign"), halt(from, real, time(l, "scheduledStartTime").takeIf { it > 0 } ?: real), halt(to, done, time(l, "scheduledEndTime").takeIf { it > 0 } ?: done),
                List(v.length()) { v.getJSONObject(it) }.map { val r = time(it, "arrival"); halt(it, r, time(it, "scheduledArrival").takeIf { t -> t > 0 } ?: r) }, if (g == null) emptyList() else points(g.text("points"), g.optInt("precision", 6)), l.optBoolean("cancelled") || from.optBoolean("cancelled") || to.optBoolean("cancelled"), color(l.text("routeColor"))) }
            .filter { !(it.walk && it.end.real - it.from.real < 60_000 && metresBetween(it.from.lat, it.from.lon, it.end.lat, it.end.lon) < 30) }
        return if (legs.isEmpty()) null else Connection(legs, "world") }
    /** Google's packed lines. */
    fun points(s: String, precision: Int): List<DoubleArray> { val out = ArrayList<DoubleArray>(); var i = 0; var a = 0L; var b = 0L; val f = Math.pow(10.0, precision.toDouble())
        fun next(): Long { var r = 0L; var shift = 0; while (i < s.length) { val c = s[i++].code - 63; r = r or ((c and 31).toLong() shl shift); shift += 5; if (c < 32) break }; return if (r and 1L != 0L) (r shr 1).inv() else r shr 1 }
        while (i < s.length) { a += next(); b += next(); out.add(doubleArrayOf(a / f, b / f)) }; return out }
}
