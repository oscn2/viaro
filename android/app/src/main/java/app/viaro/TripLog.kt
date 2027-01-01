package app.viaro

import android.content.Context
import android.net.Uri
import android.util.Log
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.launch
import org.json.JSONObject
import java.io.File
import java.io.IOException
import java.time.Instant

/** A driven trip. Times in milliseconds, [standing] too; [top] in km/h. */
data class Logged(val id: Long, val name: String, val start: Long, val end: Long, val metres: Double, val standing: Long, val top: Int) {
    val took get() = end - start
}
/** One moment of a trip. [tunnel]: the ground above says nothing about the road. */
class Moment(val time: Long, val lat: Double, val lon: Double, val kmh: Double, val tunnel: Boolean)

/**
 * Driven trips, on this phone only and only when the user wants it. While driving, moments are added to a text file, so that little is lost
 * when Android removes the app; at the end a second, small file says what the list shows.
 */
class TripLog(private val c: Context, private val settings: Settings) {
    private val dir = File(c.filesDir, "trips"); private val scope = CoroutineScope(SupervisorJob() + Dispatchers.IO.limitedParallelism(1))
    private val _all = MutableStateFlow<List<Logged>>(emptyList()); /** Newest first. */ val all: StateFlow<List<Logged>> = _all
    private var id = 0L; private val waiting = StringBuilder(); private var lines = 0; private var last = 0L; private var written = 0L; private var lat = 0.0; private var lon = 0.0  // main thread only

    init { scope.launch { load() } }
    private fun log(id: Long) = File(dir, "$id.log"); private fun sum(id: Long) = File(dir, "$id.json")

    fun begin(name: String) {
        if (id != 0L || !settings.logTrips) return
        // The same trip as before the app was removed goes on in the same file.
        val old = dir.listFiles { f -> f.name.endsWith(".log") && !sum(f.nameWithoutExtension.toLongOrNull() ?: 0).exists() && System.currentTimeMillis() - f.lastModified() < GAP }?.maxByOrNull { it.lastModified() }
        id = old?.nameWithoutExtension?.toLongOrNull() ?: System.currentTimeMillis(); last = 0; lines = 0; waiting.clear(); if (old == null) call(name)
    }
    /** The destination, also when it changes on the way. */
    fun call(name: String) { if (id != 0L) waiting.append("n ").append(name.replace('\n', ' ')).append('\n') }
    /** What was spoken and where, to understand later why somebody went wrong. */
    fun said(s: NavState, t: Trip, y: Say) {
        fun what(i: Int, way: String?): String? { val m = t.turns.getOrNull(i) ?: return null; val w = way ?: m.way; return (w.substringBeforeLast('+', "").let { if (it.isEmpty()) "" else "$it: " } + w.substringAfterLast('+').ifEmpty { m.type }).replace('_', ' ') + (if (m.exit > 0) " ${m.exit}" else "") }
        if (y.turn < 0) return said(s, "straight on"); val m = what(y.turn, y.way) ?: return; val then = what(y.then, null); said(s, (if (y.metres > 0) "${y.metres} m: " else "") + m + (if (then != null) ", then $then" else ""))
    }
    fun said(s: NavState, text: String) { if (id != 0L && (s.lat != 0.0 || s.lon != 0.0)) waiting.append(String.format(java.util.Locale.ROOT, "s %d %.6f %.6f %s\n", System.currentTimeMillis(), s.lat, s.lon, text.replace('\n', ' '))) }
    fun at(s: NavState, speed: Double) {
        if (id == 0L || s.lat == 0.0 && s.lon == 0.0) return; val now = System.currentTimeMillis()
        if (now - last < 900 || now - last < 5000 && metresBetween(lat, lon, s.lat, s.lon) < 8) return
        last = now; lat = s.lat; lon = s.lon
        waiting.append(String.format(java.util.Locale.ROOT, "%d %.6f %.6f %.1f %d\n", now, s.lat, s.lon, speed.coerceAtLeast(0.0) * 3.6, if (s.tunnel) 1 else 0)); if (++lines >= 10 || now - written > 15_000) write()
    }
    private fun write() { if (waiting.isEmpty()) return; val t = waiting.toString(); val f = log(id); written = System.currentTimeMillis(); waiting.clear(); lines = 0; scope.launch { try { dir.mkdirs(); f.appendText(t) } catch (e: IOException) { Log.w("viaro", "trip log: ${e.message}") } } }
    fun end() { if (id == 0L) return; write(); val i = id; id = 0; scope.launch { finish(i); load() } }

    private fun read(id: Long): Pair<String, List<Moment>> { var name = ""; val l = ArrayList<Moment>()
        try { log(id).forEachLine { t -> if (t.startsWith("n ")) name = t.substring(2) else { val p = t.split(' '); if (p.size == 5) { val a = p[1].toDoubleOrNull(); val o = p[2].toDoubleOrNull(); val w = p[0].toLongOrNull(); if (a != null && o != null && w != null && w >= (l.lastOrNull()?.time ?: 0)) l += Moment(w, a, o, p[3].toDoubleOrNull() ?: 0.0, p[4] == "1") } } } } catch (_: IOException) {}
        return name to l }
    private fun finish(id: Long) {
        val (name, l) = read(id); val x = measure(id, name, l); if (x.metres < 200) { log(id).delete(); return }
        val t = File(dir, "$id.new"); try { t.writeText(JSONObject().put("name", x.name).put("start", x.start).put("end", x.end).put("m", x.metres).put("standing", x.standing).put("top", x.top).toString()); t.renameTo(sum(id)) } catch (e: IOException) { Log.w("viaro", "trip log: ${e.message}") }
    }
    private fun load() {
        val now = System.currentTimeMillis()
        for (f in dir.listFiles { f -> f.name.endsWith(".log") }.orEmpty()) { val i = f.nameWithoutExtension.toLongOrNull() ?: continue; if (i != id && !sum(i).exists() && now - f.lastModified() > GAP) finish(i) }  // the app was removed and nobody went on
        _all.value = dir.listFiles { f -> f.name.endsWith(".json") }.orEmpty().mapNotNull { f -> try { val o = JSONObject(f.readText()); Logged(f.nameWithoutExtension.toLong(), o.getString("name"), o.getLong("start"), o.getLong("end"), o.getDouble("m"), o.getLong("standing"), o.getInt("top")) } catch (e: Exception) { null } }.sortedByDescending { it.start }
    }
    /** Not for the main thread. */
    fun moments(x: Logged) = read(x.id).second
    fun delete(x: Logged) { _all.value = _all.value.filter { it.id != x.id }; scope.launch { log(x.id).delete(); sum(x.id).delete() } }
    fun gpx(x: Logged, to: Uri, height: (Moment) -> Double?) {
        fun e(s: String) = s.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;")
        (c.contentResolver.openOutputStream(to, "wt") ?: throw IOException("cannot write the file")).bufferedWriter().use { o ->
            o.write("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<gpx version=\"1.1\" creator=\"Viaro\" xmlns=\"http://www.topografix.com/GPX/1/1\">\n")
            try { log(x.id).forEachLine { t -> val p = t.split(' ', limit = 5); if (p.size == 5 && p[0] == "s") { val w = p[1].toLongOrNull(); val a = p[2].toDoubleOrNull(); val b = p[3].toDoubleOrNull(); if (w != null && a != null && b != null) o.write("<wpt lat=\"$a\" lon=\"$b\"><time>${Instant.ofEpochMilli(w)}</time><name>${e(p[4])}</name></wpt>\n") } } } catch (_: IOException) {}
            o.write("<trk><name>${e(x.name)}</name><trkseg>\n")
            for (p in moments(x)) { o.write("<trkpt lat=\"${p.lat}\" lon=\"${p.lon}\">"); if (!p.tunnel) height(p)?.let { o.write("<ele>${it.toInt()}</ele>") }; o.write("<time>${Instant.ofEpochMilli(p.time)}</time></trkpt>\n") }
            o.write("</trkseg></trk></gpx>\n") }
    }

    companion object {
        private const val GAP = 20 * 60_000L
        fun measure(id: Long, name: String, l: List<Moment>): Logged {
            var m = 0.0; var still = 0L; for ((a, b) in l.zipWithNext()) { val d = metresBetween(a.lat, a.lon, b.lat, b.lon); if (d > 3) m += d; if (a.kmh < 4 && b.kmh < 4 && d < 12) still += b.time - a.time }
            return Logged(id, name, l.firstOrNull()?.time ?: id, l.lastOrNull()?.time ?: id, m, still, (l.zipWithNext { a, b -> minOf(a.kmh, b.kmh) }.maxOrNull() ?: 0.0).toInt())
        }
        /** Metres from the start and heights; in tunnels straight from one end to the other. Empty when the heights are not there. */
        fun profile(l: List<Moment>, height: (Moment) -> Double?): Pair<DoubleArray, DoubleArray> {
            val at = DoubleArray(l.size); for (i in 1 until l.size) at[i] = at[i - 1] + metresBetween(l[i - 1].lat, l[i - 1].lon, l[i].lat, l[i].lon)
            val h = DoubleArray(l.size) { if (l[it].tunnel) Double.NaN else height(l[it]) ?: Double.NaN }; val known = h.indices.filter { !h[it].isNaN() }; if (l.size < 2 || known.size < 2 || known.size < l.count { !it.tunnel } * .8) return DoubleArray(0) to DoubleArray(0)
            for (i in 0 until known.first()) h[i] = h[known.first()]; for (i in known.last() + 1 until h.size) h[i] = h[known.last()]
            for ((a, b) in known.zipWithNext()) for (i in a + 1 until b) h[i] = h[a] + (h[b] - h[a]) * (if (at[b] > at[a]) (at[i] - at[a]) / (at[b] - at[a]) else 0.0)
            return at to h
        }
        /** Metres up and down; small ups and downs, like bridges, do not count. */
        fun climb(h: DoubleArray): Pair<Int, Int> { if (h.isEmpty()) return 0 to 0; var up = 0.0; var down = 0.0; var from = h[0]; for (x in h) if (x - from >= 10) { up += x - from; from = x } else if (from - x >= 10) { down += from - x; from = x }; return up.toInt() to down.toInt() }
    }
}
