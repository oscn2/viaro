package app.viaro

import org.json.JSONArray
import org.json.JSONObject
import java.util.Locale
import kotlin.math.asin
import kotlin.math.cos
import kotlin.math.sin
import kotlin.math.sqrt

/** Something one can drive to. [cls] picks the icon and colour; [metres] is only filled for search results. */
data class Place(val name: String, val lat: Double, val lon: Double, val city: String = "", val cls: String = "", val extra: List<String> = emptyList(), val metres: Double = -1.0, val ahead: Double = -1.0, val score: Double = 0.0,
                 /** As a stop: metres around it that are enough to come through; 0: exactly there. */ val area: Int = 0) {
    fun near(o: Place) = metresBetween(lat, lon, o.lat, o.lon)
    /** As a stop: a town or a pass is an area to come through, anything else a place to reach. */
    fun asStop() = copy(area = when (cls) { "city", "lake" -> 3000; "town", "village" -> 1000; "suburb", "hamlet", "pass" -> 500; else -> 0 }, metres = -1.0)
    val hours get() = extra.getOrElse(0) { "" }
    val phone get() = extra.getOrElse(1) { "" }
    val website get() = extra.getOrElse(2) { "" }

    companion object {
        /** From the engine's answer. */
        fun of(o: JSONObject): Place {
            val nr = o.optString("nr"); val name = o.optString("name")
            return Place(if (nr.isEmpty()) name else "$name $nr", o.getDouble("lat"), o.getDouble("lon"), o.optString("city"), o.optString("cls"), o.optString("extra").split('\u001f').filterIndexed { i, _ -> i < 5 }, o.optDouble("m", -1.0), o.optDouble("at", -1.0), o.optDouble("score", 0.0), o.optInt("area"))
        }
        fun answers(b: ByteArray?): List<Place> { if (b == null) return emptyList(); val a = JSONArray(String(b)); return List(a.length()) { of(a.getJSONObject(it)) } }
        fun json(l: List<Place>) = JSONArray().apply { l.forEach { put(JSONObject().put("name", it.name).put("lat", it.lat).put("lon", it.lon).put("city", it.city).put("cls", it.cls).put("area", it.area)) } }.toString()
        fun list(s: String): List<Place> { val a = JSONArray(s); return List(a.length()) { of(a.getJSONObject(it)) } }
    }
}

fun metresBetween(a: Double, b: Double, c: Double, d: Double): Double {
    val r = Math.PI / 180; val u = sin((c - a) * r / 2); val v = sin((d - b) * r / 2)
    return 12742016.0 * asin(sqrt((u * u + cos(a * r) * cos(c * r) * v * v).coerceIn(0.0, 1.0)))
}

/** Distances the way road signs show them. */
fun showMetres(m: Double): String = when {
    m < 0 -> "0 m"
    m < 300 -> "${(m / 10).toInt() * 10} m"
    m < 1000 -> "${(m / 50).toInt() * 50} m"
    m < 10_000 -> String.format(Locale.getDefault(), "%.1f km", m / 1000)
    else -> "${(m / 1000).toInt()} km"
}
fun showTime(s: Double): String { val m = ((s + 30) / 60).toInt(); return if (m < 60) "$m min" else "${m / 60} h ${"%02d".format(m % 60)}" }
