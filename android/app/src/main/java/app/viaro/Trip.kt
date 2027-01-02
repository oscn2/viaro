package app.viaro

import org.json.JSONArray
import org.json.JSONObject

data class Sign(val to: List<String>, val ref: String, val motorway: Boolean, val trunk: Boolean = false)
/** One instruction. [at] and [lane] are metres from the start; lane < at means the exit lane begins earlier. */
data class Maneuver(val type: String, val at: Double, val lane: Double, val exit: Int, val angle: Int, val name: String, val ref: String, val nr: String, val junction: String, val lanes: IntArray, val sign: Sign?, val other: Sign?,
    /** The sentence that says which way to take, see phraseKey in scene.cpp; empty: the plain one is enough. */ val way: String = "")
data class Hint(val at: Double, val nr: String, val junction: String, val lanes: IntArray, val sign: Sign?, val other: Sign?)
/** A fixed speed camera on the route; [limit] 0: unknown. */
data class Cam(val at: Double, val limit: Int, val id: Int)
/** What to know about a route before driving. [kind] 0: road with a toll, 1: driving into a zone costs, 2: only for clean cars, 3: only with a permit. */
data class Fee(val name: String, val kind: Int)
data class Say(/** -1: just go straight on */ val turn: Int, val metres: Int, val then: Int, /** like Maneuver.way, chosen for the place where it is said */ val way: String = "")
data class NavState(val lat: Double, val lon: Double, val bearing: Double, val at: Double, val off: Boolean, val estimated: Boolean, val done: Boolean, val stops: Int, val next: Int, val toNext: Double, val inLane: Boolean,
                    val hint: Int, val toHint: Double, val left: Double, val seconds: Double, val limit: Int, val cls: Int, val tunnel: Boolean, /** in a longer tunnel */ val covered: Boolean, val name: String, val ref: String, val say: List<Say>) {
    companion object {
        fun of(b: ByteArray?): NavState? { val o = JSONObject(String(b ?: return null)); val s = o.getJSONArray("say")
            return NavState(o.getDouble("lat"), o.getDouble("lon"), o.getDouble("brg"), o.getDouble("at"), o.getInt("off") == 1, o.getInt("est") == 1, o.getInt("done") == 1, o.getInt("stops"), o.getInt("next"), o.getDouble("to"), o.getInt("inlane") == 1,
                o.getInt("hint"), o.getDouble("tohint"), o.getDouble("left"), o.getDouble("sec"), o.getInt("limit"), o.getInt("cls"), o.getInt("tunnel") == 1, o.optInt("covered") == 1, o.getString("name"), o.getString("ref"),
                List(s.length()) { i -> s.getJSONArray(i).let { Say(it.getInt(0), it.getInt(1), it.getInt(2), it.optString(3)) } }) }
    }
}

/** A calculated route. Owns its engine handle; [close] once when it is replaced. */
class Trip(val handle: Long, val targets: List<Place>, /** 0 car, 1 bicycle, 2 foot */ val way: Int = 0) {
    /** Metres of climbing and going down; only for bicycle and foot. */
    val up: Int; val down: Int
    val metres: Double; val seconds: Double; val turns: List<Maneuver>; val hints: List<Hint>; val cams: List<Cam>; /** Like "A 1". */ val motorways: List<String>; val fees: List<Fee>
    /** The longest roads on it with their metres. */ val roads: List<Pair<String, Int>>
    /** Following a tour: metres of the trip before it begins, metres of the tour at that place, and its length; 0 when it is none. */ val join: Double; val base: Double; val tour: Double
    /** Seconds lost in traffic, when several ways are compared. */ var late = 0
    /** Where each target is reached, in metres from the start. */ val stops: List<Double>
    /** lat, lon, metres, ... */
    val line: DoubleArray = Engine.tripLine(handle) ?: throw java.io.IOException("route is gone")
    val points get() = line.size / 3
    init {
        val o = JSONObject(String(Engine.tripJson(handle)!!)); metres = o.getDouble("m"); seconds = o.getDouble("s"); up = o.optInt("up"); down = o.optInt("down"); join = o.optDouble("join", 0.0); base = o.optDouble("base", 0.0); tour = o.optDouble("tour", 0.0)
        fun lanes(x: JSONObject) = x.getJSONArray("lanes").let { a -> IntArray(a.length()) { a.getInt(it) } }
        fun sign(x: JSONObject, k: String) = x.optJSONObject(k)?.let { s -> Sign(s.getString("to").split(';').map { it.trim() }.filter { it.isNotEmpty() }, s.getString("ref").replace(';', ' '), s.getInt("mw") == 1, s.getInt("mw") == 2) }
        fun <T> JSONArray.each(f: (JSONObject) -> T) = List(length()) { f(getJSONObject(it)) }
        turns = o.getJSONArray("turns").each { Maneuver(it.getString("t"), it.getDouble("at"), it.getDouble("lane"), it.getInt("exit"), it.getInt("angle"), it.getString("name"), it.getString("ref"), it.getString("nr"), it.getString("junction"), lanes(it), sign(it, "sign"), sign(it, "other"), it.optString("way")) }
        cams = o.getJSONArray("cams").let { a -> List(a.length()) { i -> a.getJSONArray(i).let { Cam(it.getDouble(0), it.getInt(1), it.getInt(2)) } } }
        stops = o.getJSONArray("stops").let { a -> List(a.length()) { a.getDouble(it) } }
        roads = o.optJSONArray("roads")?.let { a -> List(a.length()) { i -> a.getJSONArray(i).let { it.getString(0) to it.getInt(1) } } }.orEmpty()
        motorways = o.optString("motorways").split(';').map { it.trim() }.filter { it.isNotEmpty() }
        fees = o.optJSONArray("fees")?.each { Fee(it.getString("name"), it.getInt("zone")) }.orEmpty()
        hints = o.getJSONArray("hints").each { Hint(it.getDouble("at"), it.getString("nr"), it.getString("junction"), lanes(it), sign(it, "sign"), sign(it, "other")) }
    }
    /** The place where one arrives at [m]. */
    fun targetAt(m: Double) = targets.indices.filter { targets[it].area == 0 }.minByOrNull { kotlin.math.abs((stops.getOrNull(it) ?: metres) - m) }?.let { targets[it] } ?: targets.last()
    /** Index of the last point at or before [m]. */
    fun indexAt(m: Double): Int { var a = 0; var b = points - 1; while (a < b) { val k = (a + b + 1) / 2; if (line[k * 3 + 2] <= m) a = k else b = k - 1 }; return a.coerceAtMost(points - 2).coerceAtLeast(0) }
    /** Fills lat, lon, bearing into [out]. */
    fun pointAt(m: Double, out: DoubleArray) {
        val i = indexAt(m) * 3; val l = line; val d = l[i + 5] - l[i + 2]; val k = if (d > 0) ((m - l[i + 2]) / d).coerceIn(0.0, 1.0) else 0.0
        out[0] = l[i] + (l[i + 3] - l[i]) * k; out[1] = l[i + 1] + (l[i + 4] - l[i + 1]) * k
        out[2] = Math.toDegrees(kotlin.math.atan2((l[i + 4] - l[i + 1]) * kotlin.math.cos(Math.toRadians(l[i])), l[i + 3] - l[i]))
    }
    /** The piece between two distances as lat, lon pairs. */
    fun piece(from: Double, to: Double): List<DoubleArray> {
        val a = from.coerceIn(0.0, metres); val b = to.coerceIn(a, metres); val r = ArrayList<DoubleArray>(); val t = DoubleArray(3); pointAt(a, t); r += doubleArrayOf(t[0], t[1])
        var i = indexAt(a) + 1; while (i < points && line[i * 3 + 2] < b) { if (line[i * 3 + 2] > a) r += doubleArrayOf(line[i * 3], line[i * 3 + 1]); i++ }
        pointAt(b, t); r += doubleArrayOf(t[0], t[1]); return r
    }
    /** The road that tells this way from the others. */
    fun mark(others: List<Trip>): String { val r = others.filter { it !== this }; fun parts(n: String) = n.split(';').map { it.trim() }
        fun len(t: Trip, n: String) = t.roads.filter { n in parts(it.first) }.sumOf { it.second }
        return roads.flatMap { parts(it.first) }.distinct().maxByOrNull { n -> len(this, n) - (r.maxOfOrNull { len(it, n) } ?: 0) }.orEmpty() }
    fun close() = Engine.closeTrip(handle)
}
